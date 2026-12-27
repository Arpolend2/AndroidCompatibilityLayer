#pragma once

#include <string>

struct NativeRuntimeLoadResult {
    void *handle = nullptr;
    void *entry = nullptr;
    std::string error;
};

NativeRuntimeLoadResult loadNativeRuntime(const char *marker, const char *library,
                                         const char *abi, const char *entry);
NativeRuntimeLoadResult loadNativeWebViewBridge(const char *library);
