#pragma once

#include <string_view>

namespace megler::arm64 {

struct MesaEglStatus {
    const char* failure = nullptr;
    int egl_error = 0;
    explicit operator bool() const { return !failure; }
};

// Initialize on the playback thread without creating or binding a context.
// The translated core initializes the same display again when it starts EGL.
template<typename Resolve>
MesaEglStatus initializeMesaEgl(Resolve resolve) {
    const auto get_display = reinterpret_cast<void* (*)(void*)>(resolve("eglGetDisplay"));
    const auto initialize = reinterpret_cast<unsigned (*)(void*, int*, int*)>(resolve("eglInitialize"));
    const auto query_string = reinterpret_cast<const char* (*)(void*, int)>(resolve("eglQueryString"));
    const auto get_error = reinterpret_cast<int (*)()>(resolve("eglGetError"));
    if (!resolve("MesaGLInteropEGLQueryDeviceInfo") || !get_display || !initialize || !query_string || !get_error)
        return {"the required Mesa EGL exports are unavailable"};

    const auto display = get_display(nullptr);
    if (!display)
        return {"eglGetDisplay failed", get_error()};
    int major = 0, minor = 0;
    if (!initialize(display, &major, &minor))
        return {"eglInitialize failed", get_error()};
    if (major > 1 || (major == 1 && minor >= 5))
        return {};

    const auto extensions = query_string(display, 0x3055); // EGL_EXTENSIONS
    std::string_view remaining = extensions ? extensions : "";
    while (!remaining.empty()) {
        const auto separator = remaining.find(' ');
        if (remaining.substr(0, separator) == "EGL_KHR_surfaceless_context")
            return {};
        if (separator == std::string_view::npos)
            break;
        remaining.remove_prefix(separator + 1);
    }
    return {"the EGL display does not support surfaceless contexts"};
}

} // namespace megler::arm64
