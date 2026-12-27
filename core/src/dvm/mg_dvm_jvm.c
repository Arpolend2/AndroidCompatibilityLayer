/*
 * libcore's own native libraries, and the one of them that is not a file.
 *
 * libjavacore.so and libopenjdk.so are Android code like an app's: the linker
 * (ld/) loads them, their JNI_OnLoad registers their native methods through
 * the JNIEnv (jni/), and from then on libcore's files, character sets,
 * regular expressions, time zones and big numbers are theirs. That is
 * mg_dvm_load_libcore_natives, in the order Android's runtime does it
 * (art/runtime/runtime.cc, InitNativeMethods).
 *
 * libopenjdk.so imports some two dozen functions from libopenjdkjvm.so, which
 * on Android is part of the runtime (art/runtime/openjdkjvm/OpenjdkJvm.cc):
 * the files it opens and reads go through them, and a few questions about the
 * virtual machine. They are here, registered with the linker as a system
 * library's.
 *
 * Guest code calls these, so nothing that crosses has a float in its
 * signature (docs/ARCHITECTURE.md): JVM_IsNaN takes its double as bits.
 */
#include "mg_dvm_internal.h"

#include <stdio.h>

#include "../bionic/mg_bionic.h"
#include "../bionic/mg_fd.h"
#include "../ld/mg_ld.h"
#include "../mg_core.h"


#ifdef ACL_AURORA_CACERTS
#include "../../../aurora/system_cacerts.h"
const char *megler_data_dir(void);
#endif

/* The layer's own C library, by name: these functions are its open, read and the rest, as the guest would call them. */
static void *libc(const char *name)
{
    void *fn = mg_bionic_find(name);
    if (!fn) mg_fatal("dvm: the layer's C library has no %s", name);
    return fn;
}

/* As art/openjdkjvm/OpenjdkJvm.cc has them: the C library's own calls, with the few differences that file says. */
static i32 JVM_Open(const char *path, i32 flags, i32 mode)
{
    i32 fd;
    /* JVM_O_DELETE (delete on close) is fatal on Android; here it is refused out loud and the file opened without it. */
    if (flags & 0x10000) mg_warn("java: JVM_Open of %s asked for delete-on-close, which Android does not have", path);
    fd = ((i32 (*)(const char *, i32, ...))libc("open"))(path, flags & ~0x10000, mode);
    /* -1 for a failure, but JVM_EEXIST (-100) when it is that the file is there and was asked not to be. */
    if (fd < 0 && *mg_errno_ptr() == GE_EXIST) return -100;
    return fd;
}
static i32 JVM_Close(i32 fd) { return ((i32 (*)(i32))libc("close"))(fd); }
static i32 JVM_Read(i32 fd, char *buf, i32 n) { return ((i32 (*)(i32, void *, u32))libc("read"))(fd, buf, (u32)n); }
static i32 JVM_Write(i32 fd, char *buf, i32 n) { return ((i32 (*)(i32, const void *, u32))libc("write"))(fd, buf, (u32)n); }
static i64 JVM_Lseek(i32 fd, i64 offset, i32 whence) { return ((i64 (*)(i32, i64, i32))libc("lseek64"))(fd, offset, whence); }
static i32 JVM_Sync(i32 fd) { return ((i32 (*)(i32))libc("fsync"))(fd); }
static char *JVM_NativePath(char *path) { return path; }
static i32 JVM_GetLastErrorString(char *buf, i32 len)
{
    /* What went wrong last, for an exception's message: the guest's errno, as its own C library words it. */
    if (len <= 0) return 0;
    snprintf(buf, (size_t)len, "%s", ((const char *(*)(i32))libc("strerror"))(*((i32 *(*)(void))libc("__errno"))()));
    return (i32)strlen(buf);
}

static i64 JVM_CurrentTimeMillis(void *env, void *cls)
{
    (void)env; (void)cls;
    return (i64)(mg_time_realtime_ns() / 1000000ull);
}
/* Nothing is collected and nothing is counted: the figures say "there is room", which is all a caller can use them for. */
static i64 JVM_FreeMemory(void) { return (i64)128 << 20; }
static i64 JVM_TotalMemory(void) { return (i64)256 << 20; }
static i64 JVM_MaxMemory(void) { return (i64)256 << 20; }
static void JVM_GC(void) {}
static i32 JVM_InitializeSocketLibrary(void) { return 0; }
static u32 JVM_IsNaN(u64 bits)
{
    double d = mg_d(bits);
    return d != d;
}
static void JVM_Exit(i32 status)
{
    /* Who ended the app: an app that closes by itself looks like a crash to whoever used it (The Weather Channel, package 502). */
    char frames[1200];
    frames[0] = 0;
    mg_dvm_fault_frames(frames, sizeof(frames));
    mg_warn("java: Runtime.exit(%d)%s", (int)status, frames[0] ? frames : ", from no Java frame");
    /*
     * Code of one of the app's other processes (megler.Processes: a class scope of its own) ends that process alone, as Android
     * ends only the process that calls exit: the framework forgets the process and throws Processes$Exited, which this returns
     * with, pending, to unwind the thread that called it (Runtime.nativeExit throws it). Fennec's Gecko child processes call
     * System.exit(0) as their service is destroyed, and the whole app ended with them (issue #32). Anything else it throws is
     * no reason to stay: the app ends, as before.
     */
    if (mg_dvm_class_exists("megler/Processes")) {
        mg_jvalue arg;
        mg_jobj *e;
        arg.j = 0;
        arg.i = status;
        if (mg_dvm_call_static("megler/Processes", "exiting", "(I)V", &arg, NULL) && !mg_dvm_pending()) {
            /* the app's own process: it ends */
        } else if ((e = mg_dvm_pending()) != NULL && mg_dvm_class_exists("megler/Processes$Exited")
                   && mg_dvm_is_instance(e, mg_dvm_find_class("megler/Processes$Exited"))) {
            return;
        } else {
            mg_dvm_clear_pending();
        }
    }
    ((void (*)(i32))libc("exit"))(status);
}
static void *JVM_FindLibraryEntry(void *handle, const char *name) { return ((void *(*)(void *, const char *))libc("dlsym"))(handle, name); }

/* A "raw monitor" is a plain lock of the virtual machine's. */
static void *JVM_RawMonitorCreate(void)
{
    mg_lock *l = (mg_lock *)mg_alloc(sizeof(*l));
    mg_lock_init(l);
    return l;
}
static void JVM_RawMonitorDestroy(void *mon) { free(mon); }
static i32 JVM_RawMonitorEnter(void *mon)
{
    mg_lock_acquire((mg_lock *)mon);
    return 0;
}
static void JVM_RawMonitorExit(void *mon) { mg_lock_release((mg_lock *)mon); }

static i32 jio_snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = ((int (*)(char *, size_t, const char *, va_list))libc("vsnprintf"))(buf, n, fmt, ap);
    va_end(ap);
    return r;
}
static i32 jio_fprintf(void *file, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = ((int (*)(void *, const char *, va_list))libc("vfprintf"))(file, fmt, ap);
    va_end(ap);
    return r;
}

static bool load_native(const char *name_or_path, bool runtime, int class_scope, char *why, size_t why_size);

/*
 * Runtime.nativeLoad: System.load and System.loadLibrary. The library is
 * loaded by the layer's linker and its JNI_OnLoad run; what is handed back is
 * null, or the reason it could not be done, as a string for the
 * UnsatisfiedLinkError, in ART's words (JavaVMExt::LoadNativeLibrary).
 *
 * Whose library it is follows from the class loader libcore passes, which is
 * that of the class that called System.loadLibrary: none for the runtime's own
 * classes, whose libraries are the Android root's, the app's for the app's,
 * whose libraries are the APK's. libcore has found the path before it comes
 * here (BaseDexClassLoader.findLibrary: the app's library folder, where the
 * Java driver has put each of the APK's libraries), so a library the APK does
 * not have never gets this far: that is libcore's own UnsatisfiedLinkError,
 * "... couldn't find "libfoo.so"".
 */
static mg_jobj *JVM_NativeLoad(void *env, mg_jobj *path, mg_jobj *loader)
{
    const char *name = mg_dvm_string_utf8(path);
    char why[700];
    (void)env;
    if (!name) return NULL;
    int scope = mg_dvm_loader_scope(loader);
    int previous = mg_ld_set_scope(mg_dvm_library_scope(scope));
    bool loaded = load_native(name, loader == NULL, scope, why, sizeof(why));
    mg_ld_set_scope(previous);
    if (loaded) return NULL;
    /*
     * An exception JNI_OnLoad left is not the answer: the reason is. The log says it, as it is often why: Mir Pay's libgp.so
     * asked through JNI for a hidden field Megler's ActivityThread lacked then (mBoundApplication), stopped at the exception
     * and answered -1206, and nothing showed which (an exception that native code meets is not one bytecode throws:
     * trace-exceptions does not see it).
     */
    if (mg_dvm_pending()) {
        char text[400];
        mg_warn("dvm: %s: its JNI_OnLoad left this exception pending: %s", name, mg_dvm_describe_pending(text, sizeof(text)) ? text : "?");
    }
    mg_dvm_clear_pending();
    return mg_dvm_new_string(why);
}

static const mg_sym k_jvm[] = {
    MG_WRAP("JVM_Open", JVM_Open), MG_WRAP("JVM_Close", JVM_Close), MG_WRAP("JVM_Read", JVM_Read), MG_WRAP("JVM_Write", JVM_Write),
    MG_WRAP("JVM_Lseek", JVM_Lseek), MG_WRAP("JVM_Sync", JVM_Sync), MG_WRAP("JVM_NativePath", JVM_NativePath),
    MG_WRAP("JVM_GetLastErrorString", JVM_GetLastErrorString), MG_WRAP("JVM_CurrentTimeMillis", JVM_CurrentTimeMillis),
    MG_WRAP("JVM_FreeMemory", JVM_FreeMemory), MG_WRAP("JVM_TotalMemory", JVM_TotalMemory), MG_WRAP("JVM_MaxMemory", JVM_MaxMemory),
    MG_WRAP("JVM_GC", JVM_GC), MG_WRAP("JVM_InitializeSocketLibrary", JVM_InitializeSocketLibrary), MG_WRAP("JVM_IsNaN", JVM_IsNaN),
    MG_WRAP("JVM_Exit", JVM_Exit), MG_WRAP("JVM_FindLibraryEntry", JVM_FindLibraryEntry), MG_WRAP("JVM_NativeLoad", JVM_NativeLoad),
    MG_WRAP("JVM_RawMonitorCreate", JVM_RawMonitorCreate), MG_WRAP("JVM_RawMonitorDestroy", JVM_RawMonitorDestroy),
    MG_WRAP("JVM_RawMonitorEnter", JVM_RawMonitorEnter), MG_WRAP("JVM_RawMonitorExit", JVM_RawMonitorExit),
    MG_WRAP("jio_snprintf", jio_snprintf), MG_WRAP("jio_fprintf", jio_fprintf),
    MG_END
};

/*
 * The libraries whose JNI_OnLoad has run for Java, as ART keeps the libraries a
 * class loader has loaded. A library can be in the process before Java loads
 * it -- for example, dlopen from native code -- and its JNI_OnLoad then runs at the first
 * System.loadLibrary of it, as ART's does.
 */
typedef struct java_library {
    mg_lib *lib;
    u32 owner;
    int state;                         /* 0 loading, 1 loaded, -1 failed */
    char why[700];
    struct java_library *next;
} java_library;
static java_library *g_java_loaded;
static mg_lock g_java_loaded_lock = MG_LOCK_INIT;
static mg_cond g_java_loaded_cond = MG_COND_INIT;

/* 1: this thread must run JNI_OnLoad; 0: already loaded; -1: failed. */
static int java_load_begin(mg_lib *lib, char *why, size_t why_size)
{
    java_library *entry;
    int result;
    u32 self = mg_thread_self_id();
    mg_lock_acquire(&g_java_loaded_lock);
    for (entry = g_java_loaded; entry && entry->lib != lib; entry = entry->next) {}
    if (!entry) {
        entry = (java_library *)mg_alloc(sizeof(*entry));
        entry->lib = lib;
        entry->owner = self;
        entry->next = g_java_loaded;
        g_java_loaded = entry;
        result = 1;
    } else {
        while (entry->state == 0 && entry->owner != self)
            mg_cond_wait(&g_java_loaded_cond, &g_java_loaded_lock);
        result = entry->state < 0 ? -1 : 0;
        if (result < 0) mg_strlcpy(why, entry->why, why_size);
    }
    mg_lock_release(&g_java_loaded_lock);
    return result;
}

static void java_load_end(mg_lib *lib, bool success, const char *why)
{
    java_library *entry;
    mg_lock_acquire(&g_java_loaded_lock);
    for (entry = g_java_loaded; entry && entry->lib != lib; entry = entry->next) {}
    if (!entry) mg_fatal("dvm: Java library load was not registered");
    entry->state = success ? 1 : -1;
    if (!success) mg_strlcpy(entry->why, why, sizeof(entry->why));
    mg_cond_broadcast(&g_java_loaded_cond);
    mg_lock_release(&g_java_loaded_lock);
}

/*
 * One library, of the runtime's or of the app's, loaded once: a second call
 * for it answers true and does nothing, as ART does for a library its class
 * loader has loaded (the library's JNI_OnLoad is not run again).
 *
 * A system library -- one the layer itself answers for, as libjnigraphics.so or
 * libwebviewchromium_plat_support.so, which the WebView loads by name -- is
 * there already and has no JNI_OnLoad: the answer is true. A path inside an APK,
 * "<apk>!/lib/<abi>/<name>" (an APK whose libraries are used from it, as the
 * WebView's are), is the library of that name, as a file of its own is.
 *
 * An app's library is the APK's of that file name, unless the path names a
 * file of the app's own in its data folder (not the copy in its library
 * folder) -- a library the app unpacked or downloaded for itself and loads
 * with System.load, which on Android loads the file it is given
 * (mg_dl_own_library, bionic/mg_bionic.h): that file is read. So is a path
 * outside the app's folder that names a file with something in it when no APK
 * has the name. What it needs still comes from the APK. Up to 0.1.0.685 a
 * library of the APK's name, or of an older version's library folder, was
 * loaded in place of the app's own file: TikTok Lite 47.7.4's libnpth.so,
 * unpacked by the app, gave way to the older version's, whose natives were not
 * the new Java's.
 *
 * Like dlsym on the loaded handle, JNI_OnLoad is searched in the requested
 * library and then its dependencies, while the Java load state remains keyed
 * by the requested library. While JNI_OnLoad runs, the thread says so
 * (onload_*): FindClass in there is
 * for the loader the library is loaded for. An exception JNI_OnLoad leaves
 * stays pending when the library is otherwise loaded, and is what
 * System.loadLibrary then throws; that too is ART's. Where the runtime does not
 * run -- the Unity driver's JNI, whose System.load comes here too
 * (mg_dvm_load_app_library) -- there is no such thread, and FindClass finds
 * every class from everywhere.
 *
 * One kind of library is loaded without its JNI_OnLoad: an Xposed bridge
 * over LSPlant, Aliucord's libaliuhook.so, known by the native method it
 * exports under its JNI name, Java_de_robv_android_xposed_XposedBridge_hook0.
 * LSPlant hooks methods by rewriting ART's own (libart.so's symbols, its
 * ArtMethod), and its start in that JNI_OnLoad returns JNI_ERR where there is
 * no ART ("failed to open /system/lib/libart.so"), which ended Aliucord in
 * XposedBridge's static initialiser. The runtime hooks methods itself
 * (mg_dvm_hook.c), and XposedBridge's natives are its own, registered for the
 * class, which comes before any library's function: the library is loaded
 * (its constructors run, what it needs too) and nothing of it is called.
 */
#if MG_GUEST_CODE
/*
 * A library whose loading took a second or more, said: how much of it its constructors and its JNI_OnLoad took, and what
 * the fault handler answered meanwhile in every thread (mg_core_trap_counts) -- each such answer an exception of the
 * host's, which a library that makes its own system calls by svc, or reads the thread pointer itself, pays for. TikTok
 * Lite's System.load of libmetasec_ov.so stood 4.2 s in Runtime.nativeLoad on a Lumia 930 (0.1.0.758), holding the
 * Runtime's lock (as ART's load0 holds it), with the WebView's loadLibrary and then the main thread behind it.
 */
static void say_slow_load(const char *name, u64 began, u64 linked, u64 inited, u64 ended, const u32 was[3])
{
    u32 now[3];
    if (ended - began < 1000000000ull) return;
    mg_core_trap_counts(&now[0], &now[1], &now[2]);
    mg_info("dvm: %s took %u ms to load: %u ms finding and linking it, %u ms initializing it, %u ms in JNI_OnLoad; meanwhile, in all threads, %u system "
            "calls at a trap or a breakpoint, %u thread-pointer reads at a breakpoint and %u at their value's first use",
            name, (unsigned)((ended - began) / 1000000u), (unsigned)((linked - began) / 1000000u),
            (unsigned)((inited - linked) / 1000000u), (unsigned)((ended - inited) / 1000000u),
            (unsigned)(now[0] - was[0]), (unsigned)(now[1] - was[1]), (unsigned)(now[2] - was[2]));
}
#endif

static bool load_native_lifted(const char *name_or_path, bool runtime, int class_scope, char *why, size_t why_size)
{
#if MG_GUEST_CODE
    u64 began = mg_time_monotonic_ns(), linked, inited;
    u32 traps[3];
    const char *slash = strrchr(name_or_path, '/'), *base = slash ? slash + 1 : name_or_path;
    mg_dvm_thread *t = g_dvm.running ? mg_dvm_self() : NULL;
    mg_lib *lib = runtime ? mg_ld_find_runtime_lib(base) : mg_ld_find_lib(base), *provider = NULL;
    mg_dvm_frame *was_frame;
    bool was_running, was_app;
    int was_scope;
    void *onload;
    i32 version;
    char *own;
    bool other = false;
    int load_state;
    if (why_size) why[0] = 0;
    mg_core_trap_counts(&traps[0], &traps[1], &traps[2]);
    if (!runtime && mg_bionic_is_system_lib(base)) return true;
    if (lib) {
        /* in the process already, not yet by Java: its JNI_OnLoad is run now, once (see above) */
    } else if (runtime) {
        lib = mg_ld_load_runtime(base);
    } else if ((own = mg_dl_own_library(name_or_path, &other)) != NULL) {
        /* The app's own file, whatever library of its name the APK has (see above). */
        if (other) mg_info("dvm: %s is a build of the app's own, not the APK's %s: it is loaded from that file", name_or_path, base);
        lib = mg_ld_load_file_at(own, name_or_path);
        free(own);
    } else if (mg_ld_has_lib(base)) {
        lib = mg_ld_load(base);
    } else {
        char *host = slash ? mg_fs_host_path(name_or_path) : NULL;
        mg_stat st;
        if (host && mg_path_stat(host, &st, NULL) && !st.is_dir && st.size > 0) {
            lib = mg_ld_load_file_at(host, name_or_path);
        } else {
            snprintf(why, why_size, "dlopen failed: library \"%s\" not found", name_or_path);
            free(host);
            return false;
        }
        free(host);
    }
    linked = mg_time_monotonic_ns();
    if (!lib) {
        snprintf(why, why_size, "dlopen failed: \"%s\" could not be loaded (the layer's log says what its linker made of it)", name_or_path);
        return false;
    }
    load_state = java_load_begin(lib, why, why_size);
    if (load_state <= 0) return load_state == 0;
    if (!mg_ld_init(lib)) {
        snprintf(why, why_size, "dlopen failed: \"%s\" could not be initialized", name_or_path);
        java_load_end(lib, false, why);
        return false;
    }
    inited = mg_time_monotonic_ns();
    onload = mg_ld_sym_deep(lib, "JNI_OnLoad", &provider);
    if (!onload || !provider || mg_ld_lib_of(onload) != provider) {
        say_slow_load(name_or_path, began, linked, inited, inited, traps);
        java_load_end(lib, true, why);
        return true;                                            /* a library need not have one */
    }
    if (!runtime) {
        void *hook0 = mg_ld_sym(provider, "Java_de_robv_android_xposed_XposedBridge_hook0");
        if (hook0 && mg_ld_lib_of(hook0) == provider) {
            mg_info("dvm: %s is an Xposed bridge over LSPlant, which needs ART: its JNI_OnLoad is not run, and XposedBridge's natives are the "
                    "runtime's own (mg_dvm_hook.c)",
                    name_or_path);
            java_load_end(lib, true, why);
            return true;
        }
    }
    was_frame = t ? t->onload_frame : NULL;
    was_running = t && t->onload_running;
    was_app = t && t->onload_app;
    was_scope = t ? t->onload_scope : 0;
    if (t) {
        t->onload_frame = t->top;
        t->onload_running = true;
        t->onload_app = !runtime;
        t->onload_scope = class_scope;
    }
    if (!runtime && provider != lib)
        mg_info("ACL JNI: running dependency initializer %s for %s", mg_ld_lib_name(provider), base);
    version = MG_GFN(i32 (*)(void *, void *), onload)(mg_jni_vm(), NULL);
    if (t) {
        t->onload_frame = was_frame;
        t->onload_running = was_running;
        t->onload_app = was_app;
        t->onload_scope = was_scope;
    }
    say_slow_load(name_or_path, began, linked, inited, mg_time_monotonic_ns(), traps);
    if (version == -1) {
        snprintf(why, why_size, "JNI_ERR returned from JNI_OnLoad in \"%s\"", name_or_path);
        java_load_end(lib, false, why);
        return false;
    }
    if (version != 0x10002 && version != 0x10004 && version != 0x10006) {
        snprintf(why, why_size, "Bad JNI version returned from JNI_OnLoad in \"%s\": %d", name_or_path, (int)version);
        java_load_end(lib, false, why);
        return false;
    }
    java_load_end(lib, true, why);
    return true;
#else
    (void)runtime;
    (void)class_scope;
    snprintf(why, why_size, "dlopen failed: \"%s\" is 32-bit ARM code, which this host does not run", name_or_path);
    mg_note_once("dvm: %s cannot be loaded on this host, which does not run ARM code", name_or_path);
    return false;
#endif
}

/*
 * System.loadLibrary's thread lifted above the app's others (mg_thread_lift_begin) while the library loads, its
 * constructors run and its JNI_OnLoad: on QNX each call of theirs that blocked waited for 150-200 threads' turns.
 * libcronet's JNI_OnLoad took 2.6-3.2 s in Play Store's process on the BlackBerry Leap, on the way to its first request.
 */
static bool load_native(const char *name_or_path, bool runtime, int class_scope, char *why, size_t why_size)
{
    int lift = mg_thread_lift_begin();
    bool ok = load_native_lifted(name_or_path, runtime, class_scope, why, why_size);
    mg_thread_lift_end(lift);
    return ok;
}

bool mg_dvm_load_app_library(const char *name_or_path, char *why, size_t why_size)
{
    return load_native(name_or_path, false, mg_ld_scope(), why, why_size);
}

bool mg_dvm_load_library(const char *name_or_path)
{
    char why[700];
    if (load_native(name_or_path, false, mg_ld_scope(), why, sizeof(why))) return true;
    mg_warn("dvm: %s", why);
    return false;
}

/* One of the runtime's own: the reason it did not load, or the exception its JNI_OnLoad left, is for the log. */
static bool load_runtime_library(const char *name)
{
    char why[700], text[400];
    bool ok = load_native(name, true, 0, why, sizeof(why));
    if (!ok) mg_warn("dvm: %s", why);
    if (mg_dvm_pending()) {
        mg_warn("dvm: JNI_OnLoad of %s left %s", name, mg_dvm_describe_pending(text, sizeof(text)) ? text : "an exception");
        mg_dvm_clear_pending();
        ok = false;
    }
    return ok;
}

bool mg_dvm_load_libcore_natives(const char *root)
{
#if MG_GUEST_CODE
    static bool registered;
    char *dir = mg_sprintf("%s/lib", root), *probe = mg_sprintf("%s/lib/libjavacore.so", root);
    mg_stat st;
    mg_lib *helper;
    void *init;
    bool ok = false;
    if (mg_path_stat(probe, &st, NULL)) {
        if (!registered) {
            registered = true;
            mg_bionic_register(k_jvm);
        }
        /* Android's own layout to the libraries: ICU maps /system/usr/icu/icudt60l.dat, libcore reads /system/usr/share/zoneinfo. */
        mg_fs_mount("/system", root);
#ifdef ACL_AURORA_CACERTS
        {
            char error[512];
            int system_available;
            size_t count, excluded;
            char *certs = acl_system_cacerts_prepare(root, megler_data_dir(), NULL, NULL, NULL,
                                                     &system_available, &count, &excluded, error, sizeof(error));
            /* A failed merge must not stop libjavacore/libopenjdk from loading below. */
            if (!certs && error[0])
                mg_warn("ACL CA: system certificate store failed: %s; using built-in certificates", error);
            if (certs) {
                mg_fs_mount_read_only("/system/etc/security/cacerts", certs);
                if (system_available)
                    mg_info("ACL CA: system certificate store ready (%zu certificates, %zu excluded)", count, excluded);
                else
                    mg_info("ACL CA: system bundle unavailable; using built-in certificates (%zu certificates, %zu excluded)", count, excluded);
                free(certs);
            } else {
                char *builtin = mg_sprintf("%s/etc/security/cacerts", root);
                mg_fs_mount_read_only("/system/etc/security/cacerts", builtin);
                free(builtin);
                mg_info("ACL CA: system bundle unavailable; using built-in certificates");
            }
        }
#endif
        /* These are the runtime's libraries, not the app's: the linker keeps the two apart (ld/mg_ld.h). */
        mg_ld_add_runtime_dir(dir);
        /* libnativehelper keeps the classes and fields the two libraries name; Android's runtime has it look them up before either is loaded. */
        helper = mg_ld_load_runtime("libnativehelper.so");
        init = helper && mg_ld_init(helper) ? mg_ld_sym(helper, "_ZN12JniConstants4initEP7_JNIEnv") : NULL;
        if (init) {
            MG_GFN(void (*)(void *), init)(mg_jni_env());
            if (mg_dvm_pending()) {
                char text[400];
                mg_warn("dvm: libnativehelper's JniConstants::init left %s", mg_dvm_describe_pending(text, sizeof(text)) ? text : "an exception");
                mg_dvm_clear_pending();
            }
            ok = load_runtime_library("libjavacore.so") && load_runtime_library("libopenjdk.so");
        } else {
            mg_warn("dvm: libnativehelper.so did not load from %s", dir);
        }
    }
    free(dir);
    free(probe);
    return ok;
#else
    (void)root;
    (void)k_jvm;
    return false;
#endif
}
