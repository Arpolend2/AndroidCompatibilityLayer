#include "native_gpu_metrics.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
thread_local bool active = false;
thread_local AuroraGpuFrameMetrics frame;

auto realResolver() -> decltype(&eglGetProcAddress)
{
    static const auto resolver = reinterpret_cast<decltype(&eglGetProcAddress)>(
        dlsym(RTLD_NEXT, "eglGetProcAddress"));
    if (!resolver) {
        std::fprintf(stderr, "Native GPU metrics: system eglGetProcAddress is unavailable\n");
        std::abort();
    }
    return resolver;
}

template<typename Function> Function resolve(const char *name)
{
    const auto function = reinterpret_cast<Function>(realResolver()(name));
    if (!function) {
        std::fprintf(stderr, "Native GPU metrics: resolved GLES function %s became unavailable\n", name);
        std::abort();
    }
    return function;
}

void noteCall()
{
    if (active)
        ++frame.calls;
}

uint64_t pixelBytes(GLsizei width, GLsizei height, GLenum format, GLenum type)
{
    if (width <= 0 || height <= 0)
        return 0;
    unsigned bytes = 0;
    if (type == GL_UNSIGNED_SHORT_5_6_5 || type == GL_UNSIGNED_SHORT_4_4_4_4 ||
        type == GL_UNSIGNED_SHORT_5_5_5_1)
        bytes = 2;
    else if (type == GL_UNSIGNED_BYTE) {
        switch (format) {
        case GL_ALPHA: case GL_LUMINANCE: bytes = 1; break;
        case GL_LUMINANCE_ALPHA: bytes = 2; break;
        case GL_RGB: bytes = 3; break;
        case GL_RGBA: case 0x80E1: bytes = 4; break; // GL_BGRA_EXT
        default: break;
        }
    }
    return uint64_t(width) * uint64_t(height) * bytes;
}

void noteUpload(GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels)
{
    noteCall();
    if (active && pixels) {
        ++frame.uploads;
        const uint64_t bytes = pixelBytes(width, height, format, type);
        frame.uploadBytes += bytes;
        if (!bytes && width > 0 && height > 0)
            ++frame.unknownUploads;
    }
}

void GL_APIENTRY drawArrays(GLenum mode, GLint first, GLsizei count)
{
    noteCall();
    if (active) ++frame.draws;
    static const auto function = resolve<decltype(&glDrawArrays)>("glDrawArrays");
    function(mode, first, count);
}

void GL_APIENTRY drawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    noteCall();
    if (active) ++frame.draws;
    static const auto function = resolve<decltype(&glDrawElements)>("glDrawElements");
    function(mode, count, type, indices);
}

void GL_APIENTRY texImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width,
                            GLsizei height, GLint border, GLenum format, GLenum type,
                            const void *pixels)
{
    noteUpload(width, height, format, type, pixels);
    static const auto function = resolve<decltype(&glTexImage2D)>("glTexImage2D");
    function(
        target, level, internalformat, width, height, border, format, type, pixels);
}

void GL_APIENTRY texSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei width,
                               GLsizei height, GLenum format, GLenum type, const void *pixels)
{
    noteUpload(width, height, format, type, pixels);
    static const auto function = resolve<decltype(&glTexSubImage2D)>("glTexSubImage2D");
    function(
        target, level, x, y, width, height, format, type, pixels);
}

void GL_APIENTRY bindTexture(GLenum target, GLuint texture)
{
    noteCall();
    if (active) ++frame.stateCalls;
    static const auto function = resolve<decltype(&glBindTexture)>("glBindTexture");
    function(target, texture);
}

void GL_APIENTRY useProgram(GLuint program)
{
    noteCall();
    if (active) ++frame.stateCalls;
    static const auto function = resolve<decltype(&glUseProgram)>("glUseProgram");
    function(program);
}

void GL_APIENTRY scissor(GLint x, GLint y, GLsizei width, GLsizei height)
{
    noteCall();
    if (active) ++frame.stateCalls;
    static const auto function = resolve<decltype(&glScissor)>("glScissor");
    function(x, y, width, height);
}
}

__attribute__((visibility("default"))) void auroraGpuFrameBegin()
{
    frame = AuroraGpuFrameMetrics();
    active = true;
}

__attribute__((visibility("default"))) AuroraGpuFrameMetrics auroraGpuFrameEnd()
{
    active = false;
    return frame;
}

// Qt's native EGL backend resolves its GL dispatch through this symbol.
// Only count the render thread between its synchronization/render signals.
extern "C" __attribute__((visibility("default"))) EGLAPI __eglMustCastToProperFunctionPointerType EGLAPIENTRY
eglGetProcAddress(const char *name)
{
    const auto original = realResolver()(name);
    if (!original || !name)
        return original;
#define GPU_METRIC_PROC(glName, wrapper) \
    if (std::strcmp(name, glName) == 0) \
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(wrapper)
    GPU_METRIC_PROC("glDrawArrays", drawArrays);
    GPU_METRIC_PROC("glDrawElements", drawElements);
    GPU_METRIC_PROC("glTexImage2D", texImage2D);
    GPU_METRIC_PROC("glTexSubImage2D", texSubImage2D);
    GPU_METRIC_PROC("glBindTexture", bindTexture);
    GPU_METRIC_PROC("glUseProgram", useProgram);
    GPU_METRIC_PROC("glScissor", scissor);
#undef GPU_METRIC_PROC
    return original;
}
