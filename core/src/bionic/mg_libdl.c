/* libdl: dlopen and friends over the guest linker, and the unwinder's way of finding a library's tables. */
#include "mg_bionic.h"

#include <stdio.h>

#include "../ld/mg_ld_internal.h"
#include "mg_fd.h"
#include "../ndk/mg_egl.h"
#include "../zip/mg_zip.h"

/* Where the function this is written in returns to: called by a guest, an address in the guest's code (as mg_libc_mem.c's). */
#if defined(_MSC_VER)
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)
#define DL_CALLER() _ReturnAddress()
#else
#define DL_CALLER() __builtin_return_address(0)
#endif

/* What dlopen returns for a system library: its symbols are the shims'. */
static int g_system_handle;
#define SYSTEM_HANDLE ((void *)&g_system_handle)

/* 32-bit bionic's RTLD_DEFAULT and RTLD_NEXT, and 64-bit bionic's RTLD_NEXT (its RTLD_DEFAULT is 0). dlsym took a
   64-bit RTLD_NEXT for a library and read it at 0x127: a library of the Play Store's sign-in page on an x64 PC
   (0.1.0.699). On a 32-bit core the last is 32-bit bionic's RTLD_DEFAULT. */
#define G_RTLD_DEFAULT ((void *)(mg_addr)0xFFFFFFFFu)
#define G_RTLD_NEXT ((void *)(mg_addr)0xFFFFFFFEu)
#define G_RTLD_NEXT64 ((void *)~(mg_addr)0)
#define G_RTLD_GLOBAL (MG_GUEST_LP64 ? 0x100 : 2)

static MG_THREAD_LOCAL char g_dlerror[200];
static MG_THREAD_LOCAL bool g_dlerror_set;

static void set_error(const char *fmt, const char *what)
{
    snprintf(g_dlerror, sizeof(g_dlerror), fmt, what);
    g_dlerror_set = true;
}

/*
 * The Android root's libraries an app may open by name: Android 7 to 9 list ICU's two among the public libraries
 * (public.libraries.android.txt), whose functions carry ICU's version in their names ("ucnv_open_60"), and apps open them:
 * MX Player's player library converts and detects the character sets of subtitles with them and ends its start-up with an
 * UnsatisfiedLinkError when it cannot. They are the copies the runtime loaded at its start, where libcore runs; without the
 * root they are not found, as before.
 */
static mg_lib *root_public_lib(const char *base)
{
    if (strcmp(base, "libicuuc.so") && strcmp(base, "libicui18n.so")) return NULL;
    return mg_ld_find_runtime_lib(base);
}

/*
 * (mg_bionic.h.) A library is looked for by its file name everywhere else -- the APKs, then the folders of
 * mg_ld_add_search_dir, the app's library folder first -- and up to 0.1.0.685 a path was too, wherever it led. TikTok Lite
 * 47.7.4 unpacks libnpth.so out of an archive of its own (Zoin's tt_lib) into files/esolib and loads it with System.load; its
 * APK has none, but the library folder still had the older version's, which was loaded in its place, and whose natives were
 * not the new Java's: the app ended at its start with an UnsatisfiedLinkError. Only the app's own folder is looked at: a path
 * into the Android root or elsewhere keeps the name's library.
 *
 * The file is not read to see whether it is the APK's library after all: loading it reads it once, as loading the APK's
 * would (a deflated entry is inflated whole), and loaders that unpack an app's libraries themselves and load them by path
 * (SoLoader's ApkSoSource, ReLinker) would have every one read twice at every start. Except where the APK stores a large
 * library as it is (MG_DL_SUMMED_FROM): read where it lies, it never needs its size of addresses again beside its image, as
 * a file read whole does; a copy of the entry's size is summed against it, once for the load, and the APK's taken when the
 * two are the same. `other`: whether the APK has a library of this name that the file is known not to be.
 */
#define MG_DL_SUMMED_FROM (16u << 20)

char *mg_dl_own_library(const char *path, bool *other)
{
    const char *internal = mg_fs_internal_dir(), *slash = path ? strrchr(path, '/') : NULL, *base = slash ? slash + 1 : NULL;
    char *host, *home, *placed;
    size_t n;
    mg_stat st;
    bool own = false;
    if (other) *other = false;
    if (!base || !base[0] || !internal || !internal[0] || strstr(path, "!/")) return NULL;
    host = mg_fs_host_path(path);
    home = mg_fs_host_path(internal);
    placed = home ? mg_sprintf("%s/lib/%s", home, base) : NULL;
    n = home ? strlen(home) : 0;
    if (host && home && !strncmp(host, home, n) && (host[n] == '/' || host[n] == '\\') && strcmp(host, placed) && mg_path_stat(host, &st, NULL) &&
        !st.is_dir && st.size > 0) {
        u64 size = 0;
        u32 crc = 0;
        bool stored = false;
        own = true;
        if (mg_ld_apk_lib_entry(base, &size, &crc, &stored)) {
            if (st.size != size) {
                if (other) *other = true;
            } else if (stored && size >= MG_DL_SUMMED_FROM) {
                u32 file_crc = 0;
                u64 file_size = 0;
                own = !(mg_zip_file_crc(host, &file_crc, &file_size) && file_crc == crc && file_size == size);
                if (other) *other = own;
            }
        }
    }
    free(home);
    free(placed);
    if (!own) {
        free(host);
        return NULL;
    }
    return host;
}

/*
 * `caller`: where in guest code it was asked from. Asked by name from one of the runtime's own libraries (Android's ART, whose
 * libraries are the runtime's here: artvm/mg_artvm.c), the runtime's library of the name, as Android's linker finds it in the
 * caller's namespace: libart opens libjavacore.so and libopenjdk.so so, and libcore's System.loadLibrary("javacrypto") by
 * its path in /system/lib. Any other, and any other path, are the app's, as before (an app's own libcrypto.so, which ART
 * opens by its path, stays the app's).
 */
static void *open_from(const char *name, int flags, const void *caller);
int mg_dvm_service_apk_scope(const char *apk);

static void *g_dlopen(const char *name, int flags) { return open_from(name, flags, DL_CALLER()); }

static void *open_from(const char *name, int flags, const void *caller)
{
    const char *base;
    mg_lib *lib;
    char *own;
    mg_trace("dlopen(%s)", name ? name : "(null)");
    if (!name) return G_RTLD_DEFAULT;
    base = strrchr(name, '/');
    base = base ? base + 1 : name;
    /* The system's libc.so, a library of its own where there is one (ld/mg_ld.c): its handle, as bionic's dlopen gives it. */
    if (!strcmp(base, "libc.so") && mg_ld_system_libc()) return mg_ld_system_libc();
    if (mg_bionic_is_system_lib(base)) {
        /*
         * Libraries of the system's that a library may name (it loads, its functions there unfound) but that are not here,
         * which an app opened by name to find out whether they are: said not to be, as on a phone without them. Vulkan; and
         * the Neural Networks API, which TensorFlow Lite (Google Play services' own, in Transit's process) takes to be there
         * once libneuralnetworks.so opens, every one of its functions then unfound -- and called one of them: a call through
         * a null pointer, at every start of Transit on 0.1.0.677. And the binder's NDK (libbinder_ndk.so, AIBinder_* and
         * AParcel_*, none of which is here): Chromium takes it to be there on an Android of API 29 or later once it opens
         * (base/android/binder.cc's BinderApi) and calls its functions with no look at each -- Chrome 138's renderer called
         * a null pointer at its start and no page loaded (report #133). Told it is not there, Chromium does without, as on
         * Android 9.
         */
        if (!strcmp(base, "libvulkan.so") || !strcmp(base, "libneuralnetworks.so") || !strcmp(base, "libbinder_ndk.so")) {
            set_error("dlopen failed: library \"%s\" not found", name);
            return NULL;
        }
        return SYSTEM_HANDLE;
    }
    if ((base == name || !strncmp(name, "/system/", 8)) && caller && mg_ld_lib_is_runtime(mg_ld_lib_of(caller))) {
        lib = mg_ld_find_runtime_lib(base);
        if (!lib && mg_ld_has_runtime_lib(base)) lib = mg_ld_load_runtime(base);
        if (lib) {
            if (flags & G_RTLD_GLOBAL) mg_ld_make_global(lib);
            mg_ld_init(lib);
            return lib;
        }
    }
    /*
     * A path into a service APK, "<apk>!/lib/<abi>/<name>", from a loader the linker's scope does not know: that APK's
     * scope's library. Under ART a module's DelegateLastClassLoader over Google Play services' APK (Cronet's,
     * cronet_dynamite) is no scope of its own, so its System.loadLibrary came here in the app's scope, which has no
     * libcronet: "not found", and Authenticator saw no network (Starkka15's Anuwp 0.1.0.249).
     */
    {
        const char *bang = strstr(name, "!/");
        int scope = 0, previous;
        if (bang && bang > name && (size_t)(bang - name) < 512) {
            char apk[512];
            memcpy(apk, name, (size_t)(bang - name));
            apk[bang - name] = 0;
            scope = mg_dvm_service_apk_scope(apk);
        }
        if (scope > 0 && scope != mg_ld_scope()) {
            previous = mg_ld_set_scope(scope);
            lib = open_from(bang + 2, flags, caller);
            mg_ld_set_scope(previous);
            if (lib) return lib;
            set_error("dlopen failed: library \"%s\" not found", name);
            return NULL;
        }
    }
    lib = mg_ld_find_lib(base);
    if (!lib && (own = mg_dl_own_library(name, NULL)) != NULL) {
        /* A file of the app's own, by its path: that file, as bionic opens it. */
        lib = mg_ld_load_file_at(own, name);
        free(own);
    } else if (!lib) {
        if (!mg_ld_has_lib(base)) {
            lib = root_public_lib(base);
            if (lib) return lib;
            set_error("dlopen failed: library \"%s\" not found", name);
            return NULL;
        }
        lib = mg_ld_load(base);
    }
    if (!lib) {
        set_error("dlopen failed: \"%s\" could not be loaded", name);
        return NULL;
    }
    if (flags & G_RTLD_GLOBAL) mg_ld_make_global(lib);
    mg_ld_init(lib);
    return lib;
}

/*
 * android_dlextinfo as Android 9's bionic has it (android/dlext.h), and its flags: pointers and size_t of the guest's
 * width, which every build that runs guest code has (on 32-bit ARM 32 bits, in the desktop's ELF its processor's).
 */
typedef struct g_dlextinfo {
    u64 flags;
    void *reserved_addr;
    size_t reserved_size;
    i32 relro_fd, library_fd;
    u64 library_fd_offset;
    void *library_namespace;
} g_dlextinfo;

enum {
    DLEXT_RESERVED_ADDRESS = 0x1, DLEXT_RESERVED_ADDRESS_HINT = 0x2, DLEXT_WRITE_RELRO = 0x4, DLEXT_USE_RELRO = 0x8,
    DLEXT_USE_LIBRARY_FD = 0x10, DLEXT_USE_LIBRARY_FD_OFFSET = 0x20, DLEXT_FORCE_LOAD = 0x40, DLEXT_FORCE_FIXED_VADDR = 0x80,
    DLEXT_LOAD_AT_FIXED_ADDRESS = 0x100, DLEXT_USE_NAMESPACE = 0x200, DLEXT_RESERVED_ADDRESS_RECURSIVE = 0x400, DLEXT_VALID = 0x7FF,
};

/* A library's PT_GNU_RELRO, page by page as bionic serializes it: [start, start + size). False when it has none. */
static bool relro_of(const mg_lib *lib, u8 **start, size_t *size)
{
    int i;
    for (i = 0; i < lib->phnum; i++) {
        const ElfW(Phdr) *p = &lib->phdr[i];
        if (p->p_type != PT_GNU_RELRO) continue;
        *start = lib->base + MG_ALIGN_DOWN(p->p_vaddr, MG_PAGE);
        *size = (size_t)(MG_ALIGN_UP(p->p_vaddr + p->p_memsz, MG_PAGE) - MG_ALIGN_DOWN(p->p_vaddr, MG_PAGE));
        return true;
    }
    return false;
}

/*
 * android_dlopen_ext, for what apps ask of it. Chromium's linker (Brave, every Chromium-based browser, WebView's loader)
 * reserves address space and has its library loaded at the start of it (ANDROID_DLEXT_RESERVED_ADDRESS), then reads the
 * library's ELF header there; and it shares the library's RELRO between its processes.
 *  - RESERVED_ADDRESS: the library's image at the reserved range's start, or a failure that says it does not fit;
 *    RESERVED_ADDRESS_HINT: there if it fits, anywhere if not; RESERVED_ADDRESS_RECURSIVE: what it needs too
 *    (mg_ld_load_placed). A library already loaded is given as it is, as bionic gives it.
 *  - WRITE_RELRO: the RELRO, relocated, is written to relro_fd, as bionic serializes it. There is one process here, so
 *    nothing maps it back; the pages are the library's own and already hold those bytes.
 *  - USE_RELRO: accepted. Mapping another process's relocated RELRO over identical pages saves memory between
 *    processes, and there is one.
 * The others are noted once and the library is loaded by its name.
 */
static void *g_android_dlopen_ext(const char *name, int flags, const void *info)
{
    const void *caller = DL_CALLER();
    const g_dlextinfo *x = (const g_dlextinfo *)info;
    const char *base;
    char why[200];
    mg_lib *lib;
    if (!x || !name || !(x->flags & (DLEXT_RESERVED_ADDRESS | DLEXT_RESERVED_ADDRESS_HINT | DLEXT_WRITE_RELRO | DLEXT_USE_RELRO))) return open_from(name, flags, caller);
    mg_trace("android_dlopen_ext(%s, flags 0x%x, at %p, %u bytes, relro fd %d)", name, (unsigned)x->flags, x->reserved_addr,
             (unsigned)x->reserved_size, (int)x->relro_fd);
    if (x->flags & ~(u64)DLEXT_VALID) {
        snprintf(g_dlerror, sizeof(g_dlerror), "invalid extended flags to android_dlopen_ext: 0x%llx", (unsigned long long)x->flags);
        g_dlerror_set = true;
        return NULL;
    }
    if (x->flags & (DLEXT_USE_LIBRARY_FD | DLEXT_FORCE_FIXED_VADDR | DLEXT_LOAD_AT_FIXED_ADDRESS | DLEXT_USE_NAMESPACE))
        mg_note_once("android_dlopen_ext: flags 0x%x besides the reserved address and RELRO are not done; the library is loaded by its name", (unsigned)x->flags);
    base = strrchr(name, '/');
    base = base ? base + 1 : name;
    if (mg_bionic_is_system_lib(base)) return open_from(name, flags, caller);
    lib = mg_ld_find_lib(base);
    if (!lib && (x->flags & (DLEXT_RESERVED_ADDRESS | DLEXT_RESERVED_ADDRESS_HINT)) && x->reserved_addr) {
        if (!mg_ld_has_lib(base)) {
            set_error("dlopen failed: library \"%s\" not found", name);
            return NULL;
        }
        lib = mg_ld_load_placed(base, x->reserved_addr, x->reserved_size, !(x->flags & DLEXT_RESERVED_ADDRESS),
                                (x->flags & DLEXT_RESERVED_ADDRESS_RECURSIVE) != 0, why, sizeof(why));
        if (!lib) {
            set_error("%s", why[0] ? why : "dlopen failed: the library could not be loaded");
            return NULL;
        }
    } else if (!lib) {
        return open_from(name, flags, caller);
    }
    if ((x->flags & DLEXT_WRITE_RELRO) && x->relro_fd >= 0) {
        u8 *start;
        size_t size, done = 0;
        if (relro_of(lib, &start, &size)) {
            while (done < size) {
                i32 n = mg_fd_write(x->relro_fd, start + done, (u32)(size - done));
                if (n <= 0) break;
                done += (size_t)n;
            }
            if (done < size) {
                set_error("dlopen failed: the RELRO of \"%s\" could not be written", name);
                return NULL;
            }
        }
    }
    if (flags & G_RTLD_GLOBAL) mg_ld_make_global(lib);
    mg_ld_init(lib);
    return lib;
}

static void *g_dlsym(void *handle, const char *name)
{
    void *p;
    if (!name) return NULL;
    if (!handle || handle == G_RTLD_DEFAULT || handle == G_RTLD_NEXT || handle == G_RTLD_NEXT64) p = mg_ld_sym(NULL, name);
    /* A system library's handle, libc.so's among them: the function as an import of it is bound (libc.so's where it has it). */
    else if (handle == SYSTEM_HANDLE || mg_ld_is_system_libc((mg_lib *)handle)) p = mg_ld_system_function(name);
    else {
        p = mg_ld_sym_deep((mg_lib *)handle, name, NULL);
        if (!p) p = mg_ld_system_function(name);
    }
    if (!p) {
        set_error("undefined symbol: %s", name);
        /*
         * What an app looks up in the system's libraries and is not there, once each: an engine that probes for a newer
         * platform's functions (Flutter's for AChoreographer, ASurfaceControl, AHardwareBuffer) takes another way then, and
         * the log says which.
         */
        if (handle == SYSTEM_HANDLE || !handle || handle == G_RTLD_DEFAULT) mg_note_once("dl: dlsym(%s) found nothing, in the system's libraries or the app's", name);
    }
    return p;
}

static void *g_dlvsym(void *handle, const char *name, const char *version)
{
    (void)version;
    return g_dlsym(handle, name);
}

static int g_dlclose(void *handle) { (void)handle; return 0; }

static const char *g_dlerror_fn(void)
{
    if (!g_dlerror_set) return NULL;
    g_dlerror_set = false;
    return g_dlerror;
}

typedef struct g_dl_info {
    const char *dli_fname;
    const void *dli_fbase;
    const char *dli_sname;
    const void *dli_saddr;
} g_dl_info;

static int g_dladdr(const void *addr, g_dl_info *info)
{
    const char *lib = NULL, *sym;
    const void *sym_addr = NULL, *base = NULL;
    sym = mg_ld_dladdr(addr, &lib, &sym_addr, &base);
    /* (By its path, as Android's realpath: the runtime's, the system's libc.so among them, /system/lib64/libc.so; an app's the
       file it was loaded from -- Facebook's libdexload.so finds lib-compressed by the folder of its own.) */
    if (lib && mg_ld_lib_of(addr)) lib = mg_ld_lib_path(mg_ld_lib_of(addr));
    /* (A system function: libc.so's, as Android's dladdr names it -- ld/mg_ld_debug.c.) */
    if (!lib && !mg_ld_system_symbol_at(addr, &lib, &sym, &sym_addr, &base)) return 0;
    info->dli_fname = lib;
    info->dli_fbase = base;
    info->dli_sname = sym;
    info->dli_saddr = sym_addr;
    return 1;
}

typedef struct g_dl_phdr_info {
    mg_addr dlpi_addr;
    const char *dlpi_name;
    const void *dlpi_phdr;
    u16 dlpi_phnum;
    u64 dlpi_adds, dlpi_subs;
    size_t dlpi_tls_modid;
    void *dlpi_tls_data;
} g_dl_phdr_info;

typedef struct iterate_ctx {
    mg_addr cb;
    void *data;
} iterate_ctx;

static int iterate_one(mg_addr bias, const char *name, const void *phdr, unsigned phnum, void *user)
{
    iterate_ctx *c = (iterate_ctx *)user;
    g_dl_phdr_info info;
    memset(&info, 0, sizeof(info));
    info.dlpi_addr = bias;
    info.dlpi_name = name;
    info.dlpi_phdr = phdr;
    info.dlpi_phnum = (u16)phnum;
    info.dlpi_adds = 1;
    return MG_GFN(int (*)(g_dl_phdr_info *, size_t, void *), c->cb)(&info, sizeof(info), c->data);
}

static int g_dl_iterate_phdr(mg_addr cb, void *data)
{
    iterate_ctx c;
    c.cb = cb;
    c.data = data;
    return mg_ld_iterate_all(iterate_one, &c);
}

/* The ARM unwinder asks the C library which exception index covers a return address. */
static const void *g_find_exidx(mg_addr pc, int *count) { return mg_ld_find_exidx(pc, count); }

/* bionic's TLS_INDEX: two unsigned longs. */
typedef struct g_tls_index {
    gulong module, offset;
} g_tls_index;

static void *g_tls_get_addr(const g_tls_index *ti) { return mg_tls_get_addr((u32)ti->module, (mg_addr)ti->offset); }
#if MG_ARCH_X86
/*
 * x86's global-dynamic thread-local variables go through ___tls_get_addr (three underscores), which takes its tls_index in
 * %eax (regparm(1)), not on the stack: GNU's i386 TLS ABI, which Android's x86 follows. Without it such a variable read
 * as NULL (the guest tests' t_user_tls_len).
 */
static __attribute__((regparm(1))) void *g_tls_get_addr_x86(const g_tls_index *ti) { return g_tls_get_addr(ti); }
#endif

static int g_target_sdk(void) { return 28; }
static void g_set_target_sdk(int v) { (void)v; }
static void *g_android_get_exported_namespace(const char *name) { (void)name; return NULL; }
static void g_android_update_ld_library_path(const char *path) { (void)path; }
/*
 * Where an app's own libraries are looked for by name, as the linker's own search path would say: libcore's System.c asks
 * for java.library.path. libdl's on Android 9; Megler's own runtime answered it alone (dvm/mg_dvm_jvm.c), and under ART,
 * which leaves libcore's natives to ask libdl, nothing did.
 */
static void g_android_get_ld_library_path(char *buf, size_t n)
{
    if (n) mg_strlcpy(buf, "/system/lib", n);
}

/*
 * The linker's own entry points, which Android 8 and later's libdl.so calls (ld-android.so, bionic/linker/dlfcn.cpp): dlopen,
 * dlsym and the rest, with the caller's address added, by which Android picks the caller's linker namespace. Apps look them
 * up in libdl.so to open a library as another library would: Instagram's app state logger
 * (AppStateLoggerNative.registerSelfSigkillHandlers) threw "Could not find __loader_dlopen from libdl.so" and ended the app's
 * start. There are no namespaces here, so the caller changes nothing.
 */
static void *g_loader_dlopen(const char *name, int flags, const void *caller) { return open_from(name, flags, caller); }
static void *g_loader_android_dlopen_ext(const char *name, int flags, const void *info, const void *caller)
{
    (void)caller;
    return g_android_dlopen_ext(name, flags, info);
}
static void *g_loader_dlsym(void *handle, const char *name, const void *caller) { (void)caller; return g_dlsym(handle, name); }
static void *g_loader_dlvsym(void *handle, const char *name, const char *version, const void *caller)
{
    (void)caller;
    return g_dlvsym(handle, name, version);
}

const mg_sym mg_tab_dl[] = {
    MG_WRAP("dlopen", g_dlopen),
    MG_WRAP("android_dlopen_ext", g_android_dlopen_ext),
    MG_WRAP("dlsym", g_dlsym),
    MG_WRAP("dlvsym", g_dlvsym),
    MG_WRAP("dlclose", g_dlclose),
    MG_WRAP("dlerror", g_dlerror_fn),
    MG_WRAP("dladdr", g_dladdr),
    MG_WRAP("dl_iterate_phdr", g_dl_iterate_phdr),
    MG_WRAP("dl_unwind_find_exidx", g_find_exidx),
    MG_WRAP("__gnu_Unwind_Find_exidx", g_find_exidx),
    MG_WRAP("__tls_get_addr", g_tls_get_addr),
#if MG_ARCH_X86
    MG_WRAP("___tls_get_addr", g_tls_get_addr_x86),
#endif
    MG_WRAP("android_get_application_target_sdk_version", g_target_sdk),
    MG_WRAP("android_set_application_target_sdk_version", g_set_target_sdk),
    MG_WRAP("android_get_device_api_level", mg_sdk_level),
    MG_WRAP("android_get_exported_namespace", g_android_get_exported_namespace),
    MG_WRAP("android_update_LD_LIBRARY_PATH", g_android_update_ld_library_path),
    MG_WRAP("android_get_LD_LIBRARY_PATH", g_android_get_ld_library_path),
    MG_WRAP("__loader_dlopen", g_loader_dlopen),
    MG_WRAP("__loader_android_dlopen_ext", g_loader_android_dlopen_ext),
    MG_WRAP("__loader_dlsym", g_loader_dlsym),
    MG_WRAP("__loader_dlvsym", g_loader_dlvsym),
    MG_WRAP("__loader_dlclose", g_dlclose),
    MG_WRAP("__loader_dlerror", g_dlerror_fn),
    MG_WRAP("__loader_dladdr", g_dladdr),
    MG_WRAP("__loader_dl_iterate_phdr", g_dl_iterate_phdr),
    MG_WRAP("__loader_dl_unwind_find_exidx", g_find_exidx),
    MG_WRAP("__loader_android_get_application_target_sdk_version", g_target_sdk),
    MG_WRAP("__loader_android_set_application_target_sdk_version", g_set_target_sdk),
    MG_WRAP("__loader_android_get_exported_namespace", g_android_get_exported_namespace),
    MG_WRAP("__loader_android_update_LD_LIBRARY_PATH", g_android_update_ld_library_path),
    MG_END
};
