#include "egl_video_nv12.h"
#include "egl_video_nv12_shader.h"

#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#ifndef EGL_LINUX_DMA_BUF_EXT
#define EGL_LINUX_DMA_BUF_EXT 0x3270
#define EGL_LINUX_DRM_FOURCC_EXT 0x3271
#define EGL_DMA_BUF_PLANE0_FD_EXT 0x3272
#define EGL_DMA_BUF_PLANE0_OFFSET_EXT 0x3273
#define EGL_DMA_BUF_PLANE0_PITCH_EXT 0x3274
#endif
#ifndef EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT
#define EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT 0x3443
#define EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT 0x3444
#endif

namespace {

constexpr EGLint fourccR8 = 0x20203852;
constexpr EGLint fourccGr88 = 0x38385247;

bool hasExtension(const char *extensions, const char *name)
{
    if (!extensions) return false;
    const size_t length = std::strlen(name);
    for (const char *p = extensions; (p = std::strstr(p, name)); p += length) {
        if ((p == extensions || p[-1] == ' ') && (p[length] == ' ' || p[length] == '\0'))
            return true;
    }
    return false;
}

GLuint compile(GLenum type, const char *source)
{
    GLuint shader = glCreateShader(type);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint good = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
    if (!good) {
        char log[256] = {};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::fprintf(stderr, "GPU video shader compile failed: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint createProgram()
{
    const GLuint vs = compile(GL_VERTEX_SHADER, auroraVideoNv12VertexShader);
    const GLuint fs = compile(GL_FRAGMENT_SHADER, auroraVideoNv12FragmentShader);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    const GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "pos");
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint good = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &good);
    if (!good) {
        char log[256] = {};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        std::fprintf(stderr, "GPU video shader link failed: %s\n", log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

bool supportsLinear(EGLDisplay display, EGLint format)
{
    auto query = reinterpret_cast<PFNEGLQUERYDMABUFMODIFIERSEXTPROC>(
        eglGetProcAddress("eglQueryDmaBufModifiersEXT"));
    EGLint count = 0;
    if (!query || !query(display, format, 0, nullptr, nullptr, &count) || count <= 0 || count > 4096)
        return false;
    std::vector<EGLuint64KHR> modifiers(static_cast<size_t>(count));
    std::vector<EGLBoolean> external(static_cast<size_t>(count));
    EGLint actual = 0;
    if (!query(display, format, count, modifiers.data(), external.data(), &actual) ||
        actual < 0 || actual > count) return false;
    for (EGLint i = 0; i < actual; ++i)
        if (modifiers[static_cast<size_t>(i)] == 0 && !external[static_cast<size_t>(i)]) return true;
    return false;
}

struct Context {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    GLuint program = 0;
    bool checked = false;
    bool supported = false;

    void clear()
    {
        if (display != EGL_NO_DISPLAY) {
            if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
            if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
        }
        display = EGL_NO_DISPLAY;
        context = EGL_NO_CONTEXT;
        surface = EGL_NO_SURFACE;
        program = 0;
        checked = supported = false;
    }
    ~Context() { clear(); }

    bool initialize(EGLDisplay d)
    {
        if (display == d && context != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE) return true;
        clear();
        if (d == EGL_NO_DISPLAY) return false;
        const EGLint configAttrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
        const EGLint surfaceAttrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        const EGLint contextAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        EGLConfig config = nullptr;
        EGLint count = 0;
        display = d;
        if (!eglChooseConfig(d, configAttrs, &config, 1, &count) || count != 1 ||
            (surface = eglCreatePbufferSurface(d, config, surfaceAttrs)) == EGL_NO_SURFACE ||
            (context = eglCreateContext(d, config, EGL_NO_CONTEXT, contextAttrs)) == EGL_NO_CONTEXT) {
            clear();
            return false;
        }
        return true;
    }

    bool check()
    {
        if (checked) return supported;
        checked = true;
        const char *extensions = eglQueryString(display, EGL_EXTENSIONS);
        const char *glExtensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
        GLint range[2] = {}, precision = 0;
        glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &precision);
        supported = hasExtension(extensions, "EGL_EXT_image_dma_buf_import") &&
            hasExtension(extensions, "EGL_EXT_image_dma_buf_import_modifiers") &&
            hasExtension(extensions, "EGL_KHR_image_base") &&
            hasExtension(extensions, "EGL_KHR_gl_texture_2D_image") &&
            hasExtension(extensions, "EGL_KHR_fence_sync") &&
            hasExtension(extensions, "EGL_KHR_wait_sync") &&
            hasExtension(glExtensions, "GL_OES_EGL_image") &&
            hasExtension(glExtensions, "GL_EXT_texture_rg") && precision >= 16 &&
            supportsLinear(display, fourccR8) && supportsLinear(display, fourccGr88);
        if (supported) supported = (program = createProgram()) != 0;
        return supported;
    }
};

thread_local Context context;

struct Current {
    EGLDisplay previousDisplay = eglGetCurrentDisplay();
    EGLContext previousContext = eglGetCurrentContext();
    EGLSurface previousDraw = eglGetCurrentSurface(EGL_DRAW);
    EGLSurface previousRead = eglGetCurrentSurface(EGL_READ);
    EGLenum previousApi = eglQueryAPI();
    EGLDisplay display;
    bool current = false;
    bool restored = true;
    bool active = true;

    explicit Current(EGLDisplay d) : display(d)
    {
        current = eglBindAPI(EGL_OPENGL_ES_API) && context.initialize(d) &&
                  eglMakeCurrent(d, context.surface, context.surface, context.context);
    }
    bool restore()
    {
        active = false;
        if (!current) {
            restored = eglBindAPI(previousApi);
            return restored;
        }
        restored = eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (eglBindAPI(previousApi) != EGL_TRUE) restored = false;
        if (previousContext != EGL_NO_CONTEXT &&
            !eglMakeCurrent(previousDisplay, previousDraw, previousRead, previousContext))
            restored = false;
        current = false;
        if (!restored) std::fprintf(stderr, "GPU video failed to restore the previous EGL context\n");
        return restored;
    }
    ~Current() { if (active) restore(); }
};

bool valid(const MppGpuBuffer &b)
{
    if (b.fd < 0 || b.width <= 0 || b.height <= 0 || b.stride <= 0 || b.storageHeight <= 0 ||
        b.width > 8192 || b.height > 8192 || b.stride > 16384 || b.storageHeight > 16384 ||
        (b.stride & 1) || (b.storageHeight & 1) || b.x < 0 || b.y < 0 ||
        (b.x & 1) || (b.y & 1) || b.x > b.stride - b.width ||
        b.y > b.storageHeight - b.height ||
        (b.matrix != MEGLER_CODEC_BT601 && b.matrix != MEGLER_CODEC_BT709))
        return false;
    const uint64_t yBytes = uint64_t(b.stride) * b.storageHeight;
    return yBytes <= std::numeric_limits<EGLint>::max() &&
           yBytes + yBytes / 2 <= b.size;
}

void setupTexture(GLuint texture)
{
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

}

bool auroraVideoNv12Capture(EGLDisplay display, const MppGpuBuffer &b, AuroraEglFrame *out, bool *unsafe)
{
    if (!out || !unsafe) return false;
    *unsafe = false;
    if (!valid(b)) return false;
    *out = {};
    Current scope(display);
    if (!scope.current || !context.check()) return false;
    auto createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    auto destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    auto imageTarget = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
        eglGetProcAddress("glEGLImageTargetTexture2DOES"));
    auto createSync = reinterpret_cast<PFNEGLCREATESYNCKHRPROC>(eglGetProcAddress("eglCreateSyncKHR"));
    if (!createImage || !destroyImage || !imageTarget || !createSync) return false;
    const EGLint offset = b.stride * b.storageHeight;
    const EGLint yAttrs[] = {EGL_WIDTH, b.stride, EGL_HEIGHT, b.storageHeight,
        EGL_LINUX_DRM_FOURCC_EXT, fourccR8, EGL_DMA_BUF_PLANE0_FD_EXT, b.fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0, EGL_DMA_BUF_PLANE0_PITCH_EXT, b.stride,
        EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, 0, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, 0, EGL_NONE};
    const EGLint uvAttrs[] = {EGL_WIDTH, b.stride / 2, EGL_HEIGHT, b.storageHeight / 2,
        EGL_LINUX_DRM_FOURCC_EXT, fourccGr88, EGL_DMA_BUF_PLANE0_FD_EXT, b.fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, offset, EGL_DMA_BUF_PLANE0_PITCH_EXT, b.stride,
        EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, 0, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, 0, EGL_NONE};
    const EGLint outputAttrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
    EGLImageKHR yImage = EGL_NO_IMAGE_KHR, uvImage = EGL_NO_IMAGE_KHR;
    GLuint textures[3] = {}, framebuffer = 0;
    bool ok = false, submitted = false;
    yImage = createImage(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, yAttrs);
    if (yImage != EGL_NO_IMAGE_KHR)
        uvImage = createImage(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, uvAttrs);
    if (uvImage != EGL_NO_IMAGE_KHR) {
        const GLenum previousError = glGetError();
        if (previousError != GL_NO_ERROR) {
            std::fprintf(stderr, "GPU video context has a pending GL error: 0x%04x\n", previousError);
            destroyImage(display, uvImage);
            destroyImage(display, yImage);
            return false;
        }
        glGenTextures(3, textures);
        glActiveTexture(GL_TEXTURE0);
        setupTexture(textures[0]);
        imageTarget(GL_TEXTURE_2D, yImage);
        glActiveTexture(GL_TEXTURE1);
        setupTexture(textures[1]);
        imageTarget(GL_TEXTURE_2D, uvImage);
        glActiveTexture(GL_TEXTURE2);
        setupTexture(textures[2]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, b.width, b.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[2], 0);
        if (glGetError() == GL_NO_ERROR && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            glViewport(0, 0, b.width, b.height);
            glDisable(GL_DITHER);
            glDisable(GL_BLEND);
            glDisable(GL_SCISSOR_TEST);
            glUseProgram(context.program);
            glUniform1i(glGetUniformLocation(context.program, "luma"), 0);
            glUniform1i(glGetUniformLocation(context.program, "chroma"), 1);
            glUniform2f(glGetUniformLocation(context.program, "ySize"), b.stride, b.storageHeight);
            glUniform2f(glGetUniformLocation(context.program, "uvSize"), b.stride / 2, b.storageHeight / 2);
            glUniform2f(glGetUniformLocation(context.program, "crop"), b.x, b.y);
            glUniform1f(glGetUniformLocation(context.program, "height"), b.height);
            glUniform1f(glGetUniformLocation(context.program, "yOffset"), b.fullRange ? 0 : 16);
            glUniform1f(glGetUniformLocation(context.program, "ky"), b.fullRange ? 256 : 298);
            const bool bt709 = b.matrix == MEGLER_CODEC_BT709;
            const int rv = b.fullRange ? (bt709 ? 403 : 359) : (bt709 ? 459 : 409);
            const int gu = b.fullRange ? (bt709 ? 48 : 88) : (bt709 ? 55 : 100);
            const int gv = b.fullRange ? (bt709 ? 120 : 183) : (bt709 ? 136 : 208);
            const int bu = b.fullRange ? (bt709 ? 475 : 454) : (bt709 ? 541 : 516);
            glUniform4f(glGetUniformLocation(context.program, "coeff"), rv, gu, gv, bu);
            const GLfloat vertices[] = {-1,-1, 1,-1, -1,1, 1,1};
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, vertices);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            submitted = true;
            const GLenum error = glGetError();
            if (error != GL_NO_ERROR) *unsafe = true;
            if (error == GL_NO_ERROR) {
                out->display = display;
                out->image = createImage(display, context.context, EGL_GL_TEXTURE_2D_KHR,
                    reinterpret_cast<EGLClientBuffer>(static_cast<uintptr_t>(textures[2])), outputAttrs);
                if (out->image != EGL_NO_IMAGE_KHR)
                    out->fence = createSync(display, EGL_SYNC_FENCE_KHR, nullptr);
                out->width = b.width;
                out->height = b.height;
                ok = out->image != EGL_NO_IMAGE_KHR && out->fence != EGL_NO_SYNC_KHR;
            }
        }
    }
    glFinish();
    if (glGetError() != GL_NO_ERROR) {
        ok = false;
        if (submitted) *unsafe = true;
    }
    if (*unsafe) {
        std::fprintf(stderr, "GPU video completion uncertain; retaining MPP buffer until process exit\n");
        ok = false;
    }
    if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(3, textures);
    if (yImage != EGL_NO_IMAGE_KHR) destroyImage(display, yImage);
    if (uvImage != EGL_NO_IMAGE_KHR) destroyImage(display, uvImage);
    if (!ok) aurora_egl_frame_release(out);
    if (!scope.restore()) {
        aurora_egl_frame_release(out);
        return false;
    }
    return ok;
}

bool auroraVideoNv12Read(const AuroraEglFrame &frame, void *bgra, size_t size)
{
    if (!bgra || frame.width <= 0 || frame.height <= 0 ||
        uint64_t(frame.width) * frame.height * 4 > size) return false;
    Current scope(frame.display);
    if (!scope.current) return false;
    GLuint texture = aurora_egl_frame_import(&frame), framebuffer = 0;
    bool ok = false;
    if (texture) {
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            std::vector<uint8_t> rgba(size_t(frame.width) * frame.height * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            const GLenum previousError = glGetError();
            if (previousError != GL_NO_ERROR)
                std::fprintf(stderr, "GPU video readback setup failed: GL error 0x%04x\n", previousError);
            else
                glReadPixels(0, 0, frame.width, frame.height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            if (previousError == GL_NO_ERROR && glGetError() == GL_NO_ERROR) {
                uint8_t *target = static_cast<uint8_t *>(bgra);
                for (int y = 0; y < frame.height; ++y)
                    for (int x = 0; x < frame.width; ++x) {
                        const uint8_t *src = &rgba[(size_t(frame.height - y - 1) * frame.width + x) * 4];
                        uint8_t *dst = target + (size_t(y) * frame.width + x) * 4;
                        dst[0] = src[2]; dst[1] = src[1]; dst[2] = src[0]; dst[3] = 255;
                    }
                ok = true;
            }
        }
    }
    if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
    if (texture) glDeleteTextures(1, &texture);
    return scope.restore() && ok;
}
