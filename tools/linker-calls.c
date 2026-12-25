/*
 * The code of Megler's linker (/system/bin/linker, linker64 on the 64-bit ABIs) that is not a stub of tools/libc-so.py's
 * (its linker mode): bionic 9's libdl entry points in the linker (bionic/linker/dlfcn.cpp), which go through do_dlopen and
 * dlsym_impl as there, and those two, which go on to the core's loader. Each of do_dlopen, dlsym_impl and do_dlopen's
 * failure guard has its hookable entry in linker.S under the linker's own name (__dl__Z9do_dlopen..., found in the file's
 * .symtab), which jumps here; the exports call the entries, so that a hook there sees every dlopen and dlsym that goes
 * through the linker, as on Android.
 *
 * tools/build-libc.sh compiles this with the NDK's clang for each ABI, freestanding, and links it with linker.S, with
 * -Bsymbolic-functions: calls of the entries and of the core's stubs are direct.
 */

typedef struct android_dlextinfo android_dlextinfo;

/* linker.S's entries (hookable, under the linker's names) and its stubs to the core's functions. */
extern void *do_dlopen(const char *name, int flags, const android_dlextinfo *extinfo, const void *caller)
    __asm__("__dl__Z9do_dlopenPKciPK17android_dlextinfoPKv");
extern void *dlsym_impl(void *handle, const char *symbol, const char *version, const void *caller)
    __asm__("__dl__Z10dlsym_implPvPKcS1_PKv");
extern void dlopen_failed(const void *closure) __asm__("__dl__ZZ9do_dlopenPKciPK17android_dlextinfoPKvENK3$_5clEv");
extern void *megler_core___loader_android_dlopen_ext(const char *name, int flags, const android_dlextinfo *extinfo, const void *caller);
extern void *megler_core___loader_dlsym(void *handle, const char *symbol, const void *caller);
extern void *megler_core___loader_dlvsym(void *handle, const char *symbol, const char *version, const void *caller);

/* do_dlopen: the library found, loaded and linked, its constructors run (the core's loader); its failure guard run where
   it failed, as android::base::make_scope_guard runs it. */
__attribute__((visibility("hidden"))) void *megler_linker_do_dlopen(const char *name, int flags, const android_dlextinfo *extinfo, const void *caller)
{
    void *handle = megler_core___loader_android_dlopen_ext(name, flags, extinfo, caller);
    if (!handle) dlopen_failed(&handle);
    return handle;
}

/* The failure guard's lambda: it says the failure to the linker's log, which is not on (LD_LOG, kLogDlopen). */
__attribute__((visibility("hidden"))) void megler_linker_dlopen_failed(const void *closure) { (void)closure; }

__attribute__((visibility("hidden"))) void *megler_linker_dlsym_impl(void *handle, const char *symbol, const char *version, const void *caller)
{
    return version ? megler_core___loader_dlvsym(handle, symbol, version, caller) : megler_core___loader_dlsym(handle, symbol, caller);
}

void *__loader_dlopen(const char *filename, int flags, const void *caller) { return do_dlopen(filename, flags, 0, caller); }

void *__loader_android_dlopen_ext(const char *filename, int flags, const android_dlextinfo *extinfo, const void *caller)
{
    return do_dlopen(filename, flags, extinfo, caller);
}

void *__loader_dlsym(void *handle, const char *symbol, const void *caller) { return dlsym_impl(handle, symbol, 0, caller); }

void *__loader_dlvsym(void *handle, const char *symbol, const char *version, const void *caller)
{
    return dlsym_impl(handle, symbol, version, caller);
}
