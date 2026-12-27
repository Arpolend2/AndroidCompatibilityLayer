#include "native_runtime_load.h"

#include <dlfcn.h>
#include <fstream>

namespace {
NativeRuntimeLoadResult loadEntry(const char *library, const char *entry,
                                  const char *loadError, const char *entryError)
{
    NativeRuntimeLoadResult result;
    result.handle = dlopen(library, RTLD_NOW | RTLD_GLOBAL);
    if (!result.handle) {
        const char *reason = dlerror();
        result.error = std::string(loadError) + (reason ? reason : "unknown dynamic loader error");
        return result;
    }
    dlerror();
    result.entry = dlsym(result.handle, entry);
    const char *symbolError = dlerror();
    if (symbolError || !result.entry) {
        result.error = std::string(entryError) + (symbolError ? symbolError : entry);
        dlclose(result.handle);
        result.handle = nullptr;
        result.entry = nullptr;
    }
    return result;
}
}

NativeRuntimeLoadResult loadNativeRuntime(const char *marker, const char *library,
                                         const char *abi, const char *entry)
{
    NativeRuntimeLoadResult result;
    std::ifstream input(marker, std::ios::binary);
    if (!input) {
        result.error = "Native runtime ABI marker is unavailable";
        return result;
    }
    char bytes[33];
    input.read(bytes, sizeof(bytes));
    const std::streamsize count = input.gcount();
    if (input.bad() || count == sizeof(bytes)) {
        result.error = "Native runtime ABI marker cannot be read or is too large";
        return result;
    }
    std::string version(bytes, static_cast<size_t>(count));
    if (!version.empty() && version.back() == '\n') version.pop_back();
    if (version != abi) {
        result.error = "Native runtime ABI marker is invalid or incompatible";
        return result;
    }
    return loadEntry(library, entry, "Native runtime could not be loaded: ",
                     "Native runtime entry is unavailable: ");
}

NativeRuntimeLoadResult loadNativeWebViewBridge(const char *library)
{
    return loadEntry(library, "acl_webview_bridge_abi1", "Shared WebView bridge could not be loaded: ",
                     "Shared WebView bridge entry is unavailable: ");
}
