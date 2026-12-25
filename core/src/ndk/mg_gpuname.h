/*
 * What an app is told of the graphics processor: its OpenGL ES's GL_RENDERER and GL_VENDOR as Android's driver for that
 * graphics processor says them, "Adreno (TM) 530" by "Qualcomm" on the HP Elite x3, where the OpenGL ES beneath says
 * "ANGLE (Qualcomm, Qualcomm Adreno 530 (0x46363432) Direct3D11 vs_5_0 ps_5_0, D3D11-11.18.1052.29)" by "Google Inc.
 * (Qualcomm)" (ANGLE) or "FD530" by "freedreno" (Mesa); and EGL_VENDOR as Android's EGL says it on every device,
 * "Android" (mg_gpuname.c; docs/ARCHITECTURE.md, "What an app is told of the graphics processor"). GL_VERSION and
 * GL_SHADING_LANGUAGE_VERSION are never changed: they are what the OpenGL ES in use is. Not for Chromium's code (the
 * WebView's, Chrome's), which chooses its own ways and its driver's workarounds by the host's strings, nor for the core's
 * own drawing and logs, which ask the host directly; the flag gpu-host-name (an app's own) tells the app the host's
 * strings as before.
 */
#ifndef MG_GPUNAME_H
#define MG_GPUNAME_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The graphics processor as Android's driver for it names it, from what the host's OpenGL ES says of it (`renderer`,
 * GL_RENDERER; `vendor`, GL_VENDOR, may be NULL) or from the adapter's name as Windows gives it (DXGI's description):
 *   - a Qualcomm Adreno (ANGLE's renderer or Windows' name with "Adreno" and its model in it, Mesa's "FDnnn"): "Adreno (TM)
 *     nnn" by "Qualcomm", as Qualcomm's Android driver names every Adreno -- "Adreno (TM) 530", "Adreno (TM) 304",
 *     "Adreno (TM) X1-85" (a Snapdragon X's, named by its chip's part number where Windows gives no model);
 *   - any other adapter ANGLE names (Intel, NVIDIA, AMD, Microsoft's WARP...): the adapter's name as Windows gives it,
 *     "Intel(R) UHD Graphics 620", by the vendor as its own drivers name themselves to OpenGL on Android and Linux,
 *     "Intel", "NVIDIA Corporation", "AMD" -- their Android and Linux renderers carry what Windows does not say (Mesa's
 *     chip code names and LLVM's version, NVIDIA's bus), so the adapter's name stands for them;
 *   - anything else (the tests' stand-in, a renderer this does not know): false, and nothing written.
 */
bool mg_gpu_android_name(const char *renderer, const char *vendor, char *out_renderer, size_t renderer_size, char *out_vendor,
                         size_t vendor_size);

/*
 * What an app's glGetString(name) is told: for GL_RENDERER and GL_VENDOR, Android's name of the graphics processor
 * (mg_gpu_android_name of the host's own two) in place of `host`, the host's answer for `name`; `get`, the host's
 * glGetString, asks it for the other of the two (the current context's). Anything else, NULL, a graphics processor with no
 * Android name, or the flag gpu-host-name: `host` itself. The text given stays where it is for the process's life. The first
 * time, the log says what apps are told (one line: "gl: apps are told of ...").
 */
const u8 *mg_gpu_told(u32 name, const u8 *host, const u8 *(*get)(u32 name));
/* What an app's eglQueryString(EGL_VENDOR) is told: "Android", as Android's EGL says; `host` with the flag gpu-host-name. */
const char *mg_gpu_told_egl_vendor(const char *host);
/*
 * Whether code of the library of this name (a path, or a name, as the loader has it; NULL for code that is no guest
 * library's) is told Android's names: not Chromium's -- libwebviewchromium.so (the WebView's), libchrome.so and
 * libmonochrome.so (Chrome's, Edge's, Brave's...) -- whose GPU code and ANGLE choose their ways and workarounds by the
 * host's strings and are told them as before.
 */
bool mg_gpu_told_to_library(const char *name);
/* The flags read again and the names worked out again at the next question (the tests, between their OpenGLs). */
void mg_gpu_forget(void);

#ifdef __cplusplus
}
#endif

#endif
