#pragma once

#include "native_webview_gpu.h"
#include "cef_cookie_store.h"

struct NativeWebViewHooks {
    NativeWebViewGpuCheck *gpuCheck;
    NativeWebViewInputSource *inputSource;
    NativeWebViewTouchSender *touchSender;
    NativeWebViewWheelSender *wheelSender;
    NativeWebViewProfileHandler *profileHandler;
};

struct NativeRuntimeWebView {
    void (*initialize)(int, char **);
    void (*installHooks)(NativeWebViewHooks *);
    int (*version)(int);
};

using NativeRuntimeEntry = int (*)(int, char **, const NativeRuntimeWebView *);

#define ACL_STRINGIFY_IMPL(value) #value
#define ACL_STRINGIFY(value) ACL_STRINGIFY_IMPL(value)
