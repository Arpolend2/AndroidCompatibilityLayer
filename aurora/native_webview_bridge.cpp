#include "native_runtime_api.h"

void initReportWebView(int argc, char **argv);
extern "C" int cef_version_info(int entry);

extern "C" __attribute__((visibility("default")))
const NativeRuntimeWebView *acl_webview_bridge_abi1()
{
    static const NativeRuntimeWebView bridge{
        initReportWebView, installNativeWebViewGpuCheck, cef_version_info
    };
    return &bridge;
}
