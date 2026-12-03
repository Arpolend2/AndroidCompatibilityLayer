#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../egl_video_nv12_shader.h"

#define GL_RED_EXT 0x1903
#define GL_RG_EXT 0x8227

static GLuint shader(GLenum type, const char *source)
{
    GLuint object = glCreateShader(type);
    GLint good = 0;
    glShaderSource(object, 1, &source, NULL);
    glCompileShader(object);
    glGetShaderiv(object, GL_COMPILE_STATUS, &good);
    if (!good) {
        char log[1024] = {0};
        glGetShaderInfoLog(object, sizeof(log), NULL, log);
        fprintf(stderr, "shader compile failed: %s\n", log);
        glDeleteShader(object);
        return 0;
    }
    return object;
}

static uint8_t clip(int value)
{
    return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

static int run_case(GLuint program, int width, int height, int hs, int vs, int x, int y,
                    int b709, int full, unsigned seed)
{
    const int uv_height = vs / 2;
    const size_t ybytes = (size_t)hs * vs;
    const size_t uvbytes = (size_t)hs * uv_height;
    uint8_t *yplane = malloc(ybytes), *uvplane = malloc(uvbytes);
    uint8_t *result = malloc((size_t)width * height * 4);
    GLuint textures[3] = {0}, framebuffer = 0;
    int ok = 0, differences = 0, maximum = 0;
    if (!yplane || !uvplane || !result) goto done;
    for (size_t i = 0; i < ybytes; ++i) {
        seed = seed * 1664525u + 1013904223u;
        yplane[i] = (uint8_t)(seed >> 24);
    }
    for (size_t i = 0; i < uvbytes; ++i) {
        seed = seed * 1664525u + 1013904223u;
        uvplane[i] = (uint8_t)(seed >> 24);
    }
    glGenTextures(3, textures);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED_EXT, hs, vs, 0, GL_RED_EXT, GL_UNSIGNED_BYTE, yplane);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG_EXT, hs / 2, uv_height, 0, GL_RG_EXT, GL_UNSIGNED_BYTE, uvplane);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, textures[2]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[2], 0);
    if (glGetError() != GL_NO_ERROR || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) goto done;
    glViewport(0, 0, width, height);
    glDisable(GL_DITHER);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "luma"), 0);
    glUniform1i(glGetUniformLocation(program, "chroma"), 1);
    glUniform2f(glGetUniformLocation(program, "ySize"), (float)hs, (float)vs);
    glUniform2f(glGetUniformLocation(program, "uvSize"), (float)(hs / 2), (float)uv_height);
    glUniform2f(glGetUniformLocation(program, "crop"), (float)x, (float)y);
    glUniform1f(glGetUniformLocation(program, "height"), (float)height);
    glUniform1f(glGetUniformLocation(program, "yOffset"), full ? 0.0f : 16.0f);
    glUniform1f(glGetUniformLocation(program, "ky"), full ? 256.0f : 298.0f);
    const int rv = full ? (b709 ? 403 : 359) : (b709 ? 459 : 409);
    const int gu = full ? (b709 ? 48 : 88) : (b709 ? 55 : 100);
    const int gv = full ? (b709 ? 120 : 183) : (b709 ? 136 : 208);
    const int bu = full ? (b709 ? 475 : 454) : (b709 ? 541 : 516);
    glUniform4f(glGetUniformLocation(program, "coeff"), (float)rv, (float)gu, (float)gv, (float)bu);
    static const GLfloat vertices[] = {-1,-1, 1,-1, -1,1, 1,1};
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, vertices);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, result);
    if (glGetError() != GL_NO_ERROR) goto done;
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            const int yy = yplane[(row + y) * hs + col + x];
            const int uvpos = ((row + y) / 2) * hs + ((col + x) / 2) * 2;
            const int u = uvplane[uvpos] - 128, v = uvplane[uvpos + 1] - 128;
            const int l = (full ? 256 : 298) * (yy - (full ? 0 : 16)) + 128;
            const uint8_t expected[] = {clip((l + rv*v) >> 8), clip((l - gu*u - gv*v) >> 8),
                                        clip((l + bu*u) >> 8), 255};
            const uint8_t *actual = result + ((height - row - 1) * width + col) * 4;
            for (int k = 0; k < 4; ++k) {
                int diff = abs((int)actual[k] - (int)expected[k]);
                if (diff) ++differences;
                if (diff > maximum) maximum = diff;
            }
        }
    }
    ok = maximum == 0;
    if (!ok) fprintf(stderr, "color mismatch: max=%d differing_components=%d matrix=%d full=%d\n",
                     maximum, differences, b709, full);
done:
    if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(3, textures);
    free(yplane); free(uvplane); free(result);
    return ok;
}

int main(void)
{
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor, count;
    const EGLint config_attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                                   EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    const EGLint surface_attrs[] = {EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE};
    const EGLint context_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLConfig config;
    if (!eglInitialize(display, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglChooseConfig(display, config_attrs, &config, 1, &count) || count != 1) {
        fprintf(stderr, "EGL setup failed\n");
        return 1;
    }
    EGLSurface surface = eglCreatePbufferSurface(display, config, surface_attrs);
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
    if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context)) return 1;
    const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
    if (!extensions || !strstr(extensions, "GL_EXT_texture_rg")) {
        fprintf(stderr, "GL_EXT_texture_rg unavailable\n");
        return 77;
    }
    GLint range[2], precision;
    glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &precision);
    if (precision < 16) {
        fprintf(stderr, "fragment highp precision inadequate\n");
        return 77;
    }
    GLuint vs = shader(GL_VERTEX_SHADER, auroraVideoNv12VertexShader), fs = shader(GL_FRAGMENT_SHADER, auroraVideoNv12FragmentShader);
    if (!vs || !fs) return 1;
    GLuint program = glCreateProgram();
    glAttachShader(program, vs); glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "pos");
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) return 1;
    for (int b709 = 0; b709 < 2; ++b709)
        for (int full = 0; full < 2; ++full)
            for (unsigned seed = 1; seed <= 32; ++seed)
                if (!run_case(program, 7, 5, 12, 8, 2, 2, b709, full, seed)) return 1;
    glDeleteProgram(program); glDeleteShader(vs); glDeleteShader(fs);
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context); eglDestroySurface(display, surface); eglTerminate(display);
    puts("NV12 shader matches CPU reference for BT.601/709, limited/full, odd crop and padded planes");
    return 0;
}
