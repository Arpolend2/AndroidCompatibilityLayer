// What ART (Android 9's libart.so) calls in platform libraries that Megler has no use for, or not yet
// (docs/ART-PLAN.md). Built into libart.so by tools/android9-art.sh.
//
//   libnativeloader   no linker namespaces: a library is dlopen'ed by its path, as on Android before 7
//   libnativebridge   no bridge: Megler runs only the machine's own code
//   libtombstoned_client, libmetricslogger: nothing to report to

#include <dlfcn.h>
#include <string>

#include <jni.h>
#include <nativebridge/native_bridge.h>
#include <nativeloader/native_loader.h>
#include <metricslogger/metrics_logger.h>
#include <android-base/unique_fd.h>
#include <tombstoned/tombstoned.h>

namespace android {

void InitializeNativeLoader() {}
void ResetNativeLoader() {}

jstring CreateClassLoaderNamespace(JNIEnv*, int32_t, jobject, bool, bool, jstring, jstring) { return nullptr; }

}  // namespace android

// Set by Megler (artvm/mg_artvm.c): around the dlopen of a class loader's library, the linker's scope of the app's process
// that loader is of (one of the app's other processes has a copy of its libraries of its own, as on Android). Defined in
// libart's own code (tools/android9-art/patch-art.py, "libscope"): this archive's symbols are not exported.
extern "C" {
extern int (*MeglerLibraryScopeEnter)(JNIEnv*, jobject);
extern void (*MeglerLibraryScopeLeave)(int);
}

namespace android {

void* OpenNativeLibrary(JNIEnv* env, int32_t, const char* path, jobject class_loader, jstring, bool* needs_native_bridge,
                        std::string* error_msg) {
  *needs_native_bridge = false;
  int previous = MeglerLibraryScopeEnter != nullptr ? MeglerLibraryScopeEnter(env, class_loader) : 0;
  void* handle = dlopen(path, RTLD_NOW);
  if (handle == nullptr && error_msg != nullptr) {
    const char* e = dlerror();
    *error_msg = e != nullptr ? e : "dlopen failed";
  }
  if (MeglerLibraryScopeLeave != nullptr) MeglerLibraryScopeLeave(previous);
  return handle;
}

bool CloseNativeLibrary(void* handle, const bool) { return dlclose(handle) == 0; }

#if defined(__ANDROID__)
android_namespace_t* FindNamespaceByClassLoader(JNIEnv*, jobject) { return nullptr; }
#endif

bool LoadNativeBridge(const char*, const NativeBridgeRuntimeCallbacks*) { return false; }
bool NeedsNativeBridge(const char*) { return false; }
bool PreInitializeNativeBridge(const char*, const char*) { return false; }
bool InitializeNativeBridge(JNIEnv*, const char*) { return false; }
void UnloadNativeBridge() {}
bool NativeBridgeAvailable() { return false; }
bool NativeBridgeInitialized() { return false; }
void* NativeBridgeLoadLibrary(const char*, int) { return nullptr; }
void* NativeBridgeGetTrampoline(void*, const char*, const char*, uint32_t) { return nullptr; }
bool NativeBridgeIsSupported(const char*) { return false; }
uint32_t NativeBridgeGetVersion() { return 0; }
NativeBridgeSignalHandlerFn NativeBridgeGetSignalHandler(int) { return nullptr; }
bool NativeBridgeError() { return false; }
const char* NativeBridgeGetError() { return "no native bridge"; }

namespace metricslogger {
ComplexEventLogger::ComplexEventLogger(int) : logger(0) {}
void ComplexEventLogger::SetPackageName(const std::string&) {}
void ComplexEventLogger::AddTaggedData(int, int32_t) {}
void ComplexEventLogger::AddTaggedData(int, const std::string&) {}
void ComplexEventLogger::AddTaggedData(int, int64_t) {}
void ComplexEventLogger::AddTaggedData(int, float) {}
void ComplexEventLogger::Record() {}
}  // namespace metricslogger

}  // namespace android

bool tombstoned_connect(pid_t, android::base::unique_fd*, android::base::unique_fd*, DebuggerdDumpType) { return false; }
bool tombstoned_notify_completion(int) { return false; }
