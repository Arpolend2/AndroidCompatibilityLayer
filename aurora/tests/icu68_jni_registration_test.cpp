#include <nativehelper/JNIHelp.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../icu_bridge/icu68_c_forward.h"

extern "C" int icu68_locale_test_data_init();

static int registrations;
static int fail_at;
static bool pending;
static bool other_vm;
static const char *missing_class;
static int (*register_bridge)(JNIEnv *);

static void capture_interpose(const char *name, void *function)
{
    if (std::strcmp(name, "MeglerRegisterIcu68") == 0) {
        if (register_bridge) std::abort();
        register_bridge = reinterpret_cast<int (*)(JNIEnv *)>(function);
    }
}

static jclass find_class(JNIEnv *, const char *name)
{
    if (missing_class && !std::strcmp(name, missing_class)) {
        pending = true;
        return nullptr;
    }
    return reinterpret_cast<jclass>(0x1000);
}

static jobject new_global(JNIEnv *, jobject value) { return value; }
static void delete_local(JNIEnv *, jobject) {}
static jboolean exception_check(JNIEnv *) { return pending ? JNI_TRUE : JNI_FALSE; }
static jint get_vm(JNIEnv *, JavaVM **vm)
{
    *vm = reinterpret_cast<JavaVM *>(other_vm ? 0x2000 : 0x1000);
    return JNI_OK;
}
static jint register_natives(JNIEnv *, jclass, const JNINativeMethod *, jint)
{
    ++registrations;
    if (registrations == fail_at) {
        pending = true;
        return JNI_ERR;
    }
    return JNI_OK;
}

static int reg(JNIEnv *env, const char *name)
{
    return jniRegisterNativeMethods(env, name, nullptr, 0);
}

extern "C" int icu68_register_locale(JNIEnv *env) { return reg(env, "libcore/icu/ICU"); }
extern "C" int icu68_register_native_converter(JNIEnv *env) { return reg(env, "libcore/icu/NativeConverter"); }
void register_libcore_icu_TimeZoneNames(JNIEnv *env) { reg(env, "libcore/icu/TimeZoneNames"); }
void register_java_util_regex_Pattern(JNIEnv *env) { reg(env, "java/util/regex/Pattern"); }
void register_java_util_regex_Matcher(JNIEnv *env) { reg(env, "java/util/regex/Matcher"); }

int main(int argc, char **argv)
{
    if (argc != 2 || icu68_locale_test_data_init()) return 2;
    if (!std::strcmp(argv[1], "missing")) missing_class = "java/nio/charset/CharsetICU";
    else fail_at = std::atoi(argv[1]);
    JNINativeInterface table = {};
    table.FindClass = find_class;
    table.NewGlobalRef = new_global;
    table.DeleteLocalRef = delete_local;
    table.ExceptionCheck = exception_check;
    table.GetJavaVM = get_vm;
    table.RegisterNatives = register_natives;
    JNIEnv env = {&table};

    acl_icu68_prepare_runtime(capture_interpose);
    acl_icu68_prepare_runtime(capture_interpose);
    if (!register_bridge || acl_icu68_jni_registered()) return 1;
    int result = register_bridge(&env);
    if (missing_class || fail_at) {
        if (result != JNI_ERR || registrations != fail_at || acl_icu68_jni_registered()) return 1;
        pending = false;
        missing_class = nullptr;
        fail_at = 0;
        if (register_bridge(&env) != JNI_ERR || acl_icu68_jni_registered()) return 1;
    } else {
        if (result != JNI_OK || registrations != 5 || !acl_icu68_jni_registered()) return 1;
        if (register_bridge(&env) != JNI_OK || registrations != 5) return 1;
        other_vm = true;
        if (register_bridge(&env) != JNI_ERR) return 1;
    }
    std::puts("JNI registration state passed.");
    return 0;
}
