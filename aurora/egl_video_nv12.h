#ifndef ANDROID_COMPATIBILITY_LAYER_EGL_VIDEO_NV12_H
#define ANDROID_COMPATIBILITY_LAYER_EGL_VIDEO_NV12_H

#include "codec_mpp_gpu.h"
#include "egl_frame_transport.h"

bool auroraVideoNv12Capture(EGLDisplay display, const MppGpuBuffer &input, AuroraEglFrame *frame, bool *unsafe);
bool auroraVideoNv12Read(const AuroraEglFrame &frame, void *bgra, size_t size);

#endif
