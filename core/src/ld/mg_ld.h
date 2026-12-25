/*
 * The guest dynamic linker.
 *
 * Takes an Android app's 32-bit ARM shared objects (armeabi-v7a, or armeabi)
 * out of its APK and makes them run inside this process: maps them, relocates
 * them, binds their imports to the bionic shims (bionic/) or to each other,
 * rewrites the few instructions that cannot run here as they are
 * (arm/mg_patch.c), and runs their constructors.
 *
 * It follows Android's linker where that decides whether a library works:
 *
 *   - an import is looked up first in the importing library's own scope --
 *     itself, then its DT_NEEDED closure breadth-first -- and only then in the
 *     system (the shims) and the other loaded libraries. Engines ship libraries
 *     that each carry a private C++ runtime, and binding one library's
 *     exceptions to another's would break both;
 *   - a library's dependencies are mapped, relocated and initialised before it;
 *   - initialisers receive (argc, argv, envp), as bionic passes them;
 *   - the app's libraries and Android's own are two sets that do not see each
 *     other, as the linker namespaces of Android 7 and later keep them: an app
 *     may carry a libcrypto.so or a libicuuc.so of its own, and Android's
 *     runtime has libraries of those very names (see "The runtime's
 *     libraries" below).
 *
 * Guest code is native code here: the phone's CPU runs it directly. See
 * docs/ARCHITECTURE.md for what differs between Android's ABI and the host's
 * and how each difference is bridged.
 */
#ifndef MG_LD_H
#define MG_LD_H

#include "../mg_base.h"
#include "../apk/mg_apk.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mg_lib mg_lib;
struct mg_zip;

/* Where libraries come from: the APKs' lib/armeabi-v7a/ (or lib/armeabi/) directories, in the order added. */
#define MG_LD_MAX_APKS (MG_APK_MAX_SPLITS + 8)
bool mg_ld_add_apk(const char *path);
/*
 * Service APK libraries and their dependencies are isolated from the client's; so are a module's, whose class loader has a
 * scope of its own (dvm/mg_dvm_art.c, child scopes: 32 on), from its APK.
 */
#define MG_LD_MAX_SCOPES 96
bool mg_ld_add_service_apk(const char *path, int scope);
int mg_ld_set_scope(int scope);
int mg_ld_scope(void);
/* The calling thread's own scope variable, which another thread may read to know whose code it runs now (mg_gthread.scope_now). */
volatile int *mg_ld_scope_ptr(void);
/*
 * An ended isolated process's own copies of the libraries (bionic: mg_bionic_end_process): those of `scope` out of the
 * linker's lists, up to `max` in `out` (how many); whether an address is in what one occupies; and, once nothing can reach
 * them, their own reservations given back (the bytes).
 */
int mg_ld_unload_scope(int scope, mg_lib **out, int max);
/* The address space the libraries loaded in `scope` hold, as mg_ld_lib_extent says each (an isolated process's own copies). */
u64 mg_ld_scope_bytes(int scope);
bool mg_ld_lib_holds(const mg_lib *lib, mg_addr a);
u64 mg_ld_release_unloaded(mg_lib **libs, int n);
/* The APKs added, for asset access; NULL past the last. */
const struct mg_zip *mg_ld_apk_at(int index);
/* A folder to look for libraries in by file name, after the APKs. */
void mg_ld_add_search_dir(const char *dir);
/* The ABI directory the app's libraries come from: "armeabi-v7a", "armeabi", or NULL when no APK has 32-bit ARM code. */
const char *mg_ld_abi(void);
bool mg_ld_has_lib(const char *name);
/* Whether an address is inside a loaded library. Takes no lock: for asking about a thread that has been stopped. */
bool mg_ld_is_guest_code(mg_addr pc);
/*
 * Whether `p` is in a library's image, linked or only listed (in /proc/self/maps from the moment it is mapped): one another
 * thread is linking is waited for first, up to ten seconds (mprotect of an app's thread that found it in maps; mg_ld.c).
 */
bool mg_ld_wait_linked(const void *p);
/*
 * For the tests: `fn` called on the thread loading a library once the library is listed and its dependencies loaded, before
 * it is relocated, patched and protected (NULL: none).
 */
void mg_ld_set_linking_hook(void (*fn)(mg_lib *lib, void *user), void *user);

/*
 * The app's libraries as files of their own in `dir`, its ApplicationInfo.nativeLibraryDir (mg_ld_place.c): every
 * lib/<abi>/<name>.so of the APKs -- of the first APK that has the name, as the linker takes it -- and no other library,
 * as Android's installer leaves the folder at each install and update. A file is written when it is not that entry's:
 * absent, of another size, or of another CRC-32 than `index` says the last placing wrote (the APK's central directory
 * has the entry's, so a start that changes nothing reads no library). A file of the entry's size that the index does not
 * name is summed once, and written only when it differs. A library no APK has any more -- an update dropped it, or moved
 * it into an archive the app unpacks itself -- is removed. `index` is a file of Megler's, outside the app's folders,
 * written again when anything changed; NULL: none. `abi` NULL: the APKs have no libraries, and the folder keeps none.
 * False when the folder cannot be made.
 */
typedef struct mg_ld_placed {
    int libs;                          /* the APKs' libraries */
    int written, summed, failed;       /* written now; read and summed for want of the index; could not be written */
    int removed;                       /* an older version's, removed */
    char removed_names[200];           /* the first of them, joined by ", " */
} mg_ld_placed;
bool mg_ld_place_libs(const struct mg_zip *const *apks, int napks, const char *abi, const char *dir, const char *index, mg_ld_placed *out);
/*
 * The APK's library `name` (a file name: lib/<abi>/<name> of the first APK that has it, as the linker takes it; in a
 * service's scope, its APK's): the entry's size and CRC-32, and whether the APK stores it as it is -- such a library is
 * read where it lies when it is loaded, never whole in memory. False when no APK has it.
 */
bool mg_ld_apk_lib_entry(const char *name, u64 *size, u32 *crc, bool *stored);

/* Bind every later import of `name` to `fn` instead of whatever defines it. Call before the libraries load. */
void mg_ld_interpose(const char *name, void *fn);

/*
 * Load a library by file name or soname, with everything it needs (an
 * already-loaded one is returned as it is). NULL, with the reason logged, on
 * failure. A system library ("libc.so") returns NULL without an error: the
 * system is the shims, not a library this linker owns.
 */
mg_lib *mg_ld_load(const char *name);
/* Run the constructors of a library and of anything it needs that has not run. */
bool mg_ld_init(mg_lib *lib);
/*
 * dlopen's RTLD_GLOBAL, before the library's constructors run: it and those of its closure that loaded with it (none of
 * whose constructors has run) join the global group, where every later import of a library of their kind is looked up
 * first, as bionic does.
 */
void mg_ld_make_global(mg_lib *lib);

mg_lib *mg_ld_find_lib(const char *name);
/* A symbol exported by `lib`, or (lib == NULL) by any loaded library in load order; then the shims. */
void *mg_ld_sym(mg_lib *lib, const char *name);
/* The library, then its dependencies, as bionic's dlsym(handle) searches. */
void *mg_ld_sym_deep(mg_lib *lib, const char *name, mg_lib **found_in);

mg_lib *mg_ld_lib_of(const void *addr);
/*
 * One of Go's (its build ID note): its runtime runs goroutines on stacks it cuts from its own heap, whose free pages it
 * gives back with madvise (bionic/mg_libc_mem.c), and reaches its g through the thread pointer's segment by a register
 * on x86_64 (x86/mg_patch_x86.c).
 */
bool mg_ld_lib_is_go(const mg_lib *lib);
void *mg_ld_lib_base(const mg_lib *lib);
const char *mg_ld_lib_name(const mg_lib *lib);
/* The scope it was loaded in (mg_ld_set_scope): 0 the app's own, another for each copy a service or a module has of it. */
int mg_ld_lib_scope(const mg_lib *lib);
/* The address space a library holds: its image and the code the patcher adds beside it. */
size_t mg_ld_lib_extent(const mg_lib *lib);
/* The library whose image -- from its first PT_LOAD's page to its last's end -- holds all of [p, p + size): NULL where none's does. */
mg_lib *mg_ld_image_of(const void *p, size_t size);
/* The nearest exported symbol at or below an address, for crash reports and dladdr. */
const char *mg_ld_symbol_at(const void *addr, const char **lib_name, const void **sym_addr, const void **lib_base);
/* As dladdr reports it: the guest library path and the symbol's biased ELF value, including the Thumb bit. */
const char *mg_ld_dladdr(const void *addr, const char **lib_path, const void **sym_addr, const void **lib_base);

/* dl_iterate_phdr: load bias, guest path, program headers and their count; a non-zero return stops the walk. */
typedef int (*mg_ld_phdr_cb)(mg_addr bias, const char *path, const void *phdr, unsigned phnum, void *user);
int mg_ld_iterate(mg_ld_phdr_cb cb, void *user);
/* The synthetic app_process image describes the guest process, not the host executable. */
const char *mg_ld_executable_path(void);
bool mg_ld_executable_info(mg_addr *bias, const void **phdr, unsigned *phnum, mg_addr *entry);
/*
 * The executable as Android's linker shows it (mg_ld_debug.c): app_process's program headers, their count, its entry point
 * and its span -- an image of one, made on the first call, whose DT_DEBUG leads to the linker's r_debug and its list of
 * libraries. For the auxiliary vector (AT_PHDR, AT_PHNUM, AT_ENTRY) and /proc/self/stat. NULL when it could not be made.
 */
const void *mg_ld_exe_phdr(unsigned *phnum, mg_addr *entry, mg_addr *start, mg_addr *end);
/* The linker's r_debug: its version, its list of libraries (link_map), the debugger's breakpoint. */
const void *mg_ld_r_debug(void);
/* A system function (a shim) of that very address: libc.so's path, its name, its address and the system image's base, for dladdr. */
bool mg_ld_system_symbol_at(const void *addr, const char **lib_path, const char **name, const void **sym_addr, const void **lib_base);
/*
 * The same as bionic's dl_iterate_phdr walks the process: the executable (app_process) and the system's libraries
 * (/system/lib/libc.so and the others, the one image of the shims: mg_ld_debug.c) first, then the loaded libraries.
 */
int mg_ld_iterate_all(mg_ld_phdr_cb cb, void *user);
/* __gnu_Unwind_Find_exidx / dl_unwind_find_exidx: the unwind index of the library holding `pc`. */
const void *mg_ld_find_exidx(mg_addr pc, int *count);
/*
 * The .eh_frame_hdr (PT_GNU_EH_FRAME) of the library holding `pc`, which leads to its DWARF unwind tables (bionic/mg_unwind.c),
 * and that library's image as [*lo, *hi); NULL where no library holds `pc` or the one that does has none.
 */
const void *mg_ld_find_eh_frame_hdr(mg_addr pc, const u8 **lo, const u8 **hi);

/*
 * The runtime's libraries.
 *
 * The Java runtime's native half -- Android's own libjavacore.so,
 * libopenjdk.so and what they need, out of the Android root -- is loaded by
 * this linker like an app's library, and is not the app's. A library knows
 * which of the two it is. Everything that looks a library up by name looks
 * only among its own kind, and in its own places: the app's in the APKs and
 * the folders of mg_ld_add_search_dir, the runtime's in the folders of
 * mg_ld_add_runtime_dir. That holds for
 *
 *   - a DT_NEEDED entry: the library needed is found, or loaded, where the
 *     one that needs it came from, and nowhere else. An app's library that
 *     needs "libcrypto.so" gets the APK's, or fails to load as on Android;
 *     it never gets the runtime's, and the runtime's never get the app's;
 *   - an import that is not in the importing library's own scope nor the
 *     system's: looked for among the loaded libraries of the same kind only;
 *   - mg_ld_load, mg_ld_find_lib, mg_ld_has_lib and mg_ld_sym(NULL, ...),
 *     which is dlopen and dlsym(RTLD_DEFAULT): the app's. The runtime's have
 *     the calls below.
 *
 * So two libraries of one name can be loaded at once, one of each kind. The
 * system's own (libc.so, liblog.so: the shims) are one for both.
 */
void mg_ld_add_runtime_dir(const char *dir);
/* Whether a runtime folder (mg_ld_add_runtime_dir) has a library of this name. */
bool mg_ld_has_runtime_lib(const char *name);
mg_lib *mg_ld_load_runtime(const char *name);
/*
 * One of the app's libraries loaded into a range the app has reserved (android_dlopen_ext with ANDROID_DLEXT_RESERVED_ADDRESS,
 * as Android 9's bionic does it): its image starts at `at`, and it must fit in `size` bytes. When it does not, NULL with
 * the reason in `why` -- unless `hint`, when it is loaded wherever it goes (ANDROID_DLEXT_RESERVED_ADDRESS_HINT).
 * `recursive`: the libraries it needs that are not loaded yet go into the rest of the range too
 * (ANDROID_DLEXT_RESERVED_ADDRESS_RECURSIVE). A library already loaded is given as it is, wherever it is.
 */
mg_lib *mg_ld_load_placed(const char *name, void *at, size_t size, bool hint, bool recursive, char *why, size_t why_size);
/*
 * The part of [p, p + size) that a library placed in the app's range occupies -- its image and the code the patcher added
 * right after it -- as [*lo, *hi); false when none does. munmap leaves it (bionic has nothing after the image, so an app
 * may unmap the rest of its range there, and Chromium's linker does).
 */
bool mg_ld_placed_overlap(const void *p, size_t size, u8 **lo, u8 **hi);
mg_lib *mg_ld_find_runtime_lib(const char *name);
bool mg_ld_lib_is_runtime(const mg_lib *lib);
/*
 * The system's libc.so (ld/mg_ld.c, "the system's libc.so"): the library, loaded now where a runtime folder has it and it
 * was not yet; NULL where there is none (no Android root yet, none built, the flag libc-direct). Whether `lib` is it.
 */
mg_lib *mg_ld_system_libc(void);
bool mg_ld_is_system_libc(const mg_lib *lib);
/*
 * A system function by name as an app's import of it is bound and dlsym answers for it: libc.so's export where libc.so
 * has it and the core has the function, else the core's own (or ANGLE's); NULL where nothing has it.
 */
void *mg_ld_system_function(const char *name);
/* libc.so's export `name` where the system's libc.so is loaded, else NULL (it is never loaded for this). */
void *mg_ld_libc_function(const char *name);
/* The system's linker (/system/bin/linker, loaded beside libc.so: tools/libc-so.py's linker mode), and its export `name`. */
bool mg_ld_is_system_linker(const mg_lib *lib);
void *mg_ld_linker_function(const char *name);
/* Megler's own runtime libraries, whose code nothing walks or patches (libc.so, the linker, libart.so, libandroidfw.so). */
bool mg_ld_is_megler_runtime_lib(const mg_lib *lib);
/* Whether the runtime's own libraries are loaded by now (libc.so and those beside it), or known to be none. */
bool mg_ld_runtime_libs_loaded(void);
/* A symbol of libart.so's .symtab (its own, no export), as an address in it; NULL where it is not loaded. */
void *mg_ld_art_symbol(const char *name);
/* A library's path as Android's linker has it: the runtime's /system/lib64/libc.so, an app's the file it was loaded from (mg_ld.c). */
const char *mg_ld_lib_path(mg_lib *lib);
/* How far a library's image reaches from its base: the end of its last segment. */
size_t mg_ld_lib_span(const mg_lib *lib);
/* mg_ld_symbol_at as dladdr answers: the symbol's address its value and the load bias, a Thumb function's with bit 0 set. */
const char *mg_ld_dladdr(const void *addr, const char **lib_name, const void **sym_addr, const void **lib_base);
/* A function exported by a loaded library of the one kind or the other, in the order they were loaded; never the shims'. */
void *mg_ld_sym_among(bool runtime, const char *name, mg_lib **found_in);
/*
 * An app's library that is a file of its own rather than part of an APK: one
 * the app unpacked or downloaded and names by its path (System.load). The
 * name it is known by is the file's; what it needs comes from the APKs.
 */
mg_lib *mg_ld_load_file(const char *host_path);
/* The same, with the path the app named the file by (guest_path, or NULL): the library's path for dladdr and the rest. */
mg_lib *mg_ld_load_file_at(const char *host_path, const char *guest_path);

/* Imports that nothing provided, bound to a stub that logs when called. */
size_t mg_ld_unresolved_count(void);
/* Recognised direct Linux calls are intercepted by default. Diagnostic mode
 * makes them fatal UDFs instead; it applies only to subsequently loaded code. */
void mg_patch_set_trap_svc(bool on);
/* 32-bit ARM, for the tests: every thread-pointer read and Go's svc made in the far form, as if no island were in reach. */
void mg_patch_set_far_only(bool on);
/* Exact registered trap lookup; returns the continuation with its ISA bit. */
bool mg_patch_svc_target(mg_addr pc, mg_addr *target);
/*
 * 32-bit ARM: the system calls by number in code the app wrote into anonymous memory of its own, which it is making
 * executable (bionic/mg_libc_mem.c's mprotect, while the pages are still writable), made registered traps, as a library's
 * are; how many. mg_patch_code_forget lets those of a range go as the app unmaps it. By default those shaped as a system
 * call stub's (MG_WRITTEN_SVC_DEFAULT); every one with the flag written-svc, none with no-written-svc; mg_patch_set_written_svc
 * sets which for the tests (-1: as the flags say). arm/mg_patch.c says why. (Nothing elsewhere, yet.)
 */
enum { MG_WRITTEN_SVC_NEVER = 0, MG_WRITTEN_SVC_ALWAYS = 1, MG_WRITTEN_SVC_DEFAULT = 2 };
u32 mg_patch_code_written(u8 *p, size_t size);
void mg_patch_code_forget(const u8 *p, size_t size);
void mg_patch_set_written_svc(int mode);
/* A thread-pointer read left as the file has it, at a hardware breakpoint: the register it sets, and where to go on. */
bool mg_patch_tp_target(mg_addr pc, int *reg, mg_addr *target);
#if MG_ARCH_ARM32
bool mg_patch_tp_trap_target(mg_addr pc, u32 *cpsr, int *reg, mg_addr *target);
#endif
/*
 * 32-bit ARM: an access fault at `pc` (`thumb` its state) that is the first use of a thread-pointer read left as the file
 * has it with no breakpoint (arm/mg_patch.c, "at its use"): the read gave the host's register, a processor's number, and
 * the load or store through it touched `address`, near zero. The register made the guest's thread pointer in `regs`, and
 * where the thread makes that access again in `resume`. False for any other fault.
 */
bool mg_patch_tp_use_fault(mg_addr pc, bool thumb, mg_addr address, mg_addr *regs, mg_addr *resume);
/*
 * x86_64, x86: pages of [p, p + size) of a library's own code that the app wrote and is making executable again (bionic's
 * mprotect, while they are writable still): what of them was packed when it was loaded -- code the library unpacks as it
 * runs, x86/mg_patch_x86.c -- walked now, as the rest was at load. Nothing elsewhere.
 */
void mg_ld_code_unpacked(void *p, size_t size);
/*
 * x86_64, x86: a fault at `address`, under 64 KB, of the app's instruction at `pc` that reads a thread pointer's slot
 * through the segment as the file has it (code no walk saw): rewritten where it is, true, and the thread runs it again.
 */
mg_addr mg_patch_tp_fault(mg_addr pc, mg_addr address, mg_addr *regs);
/*
 * ARM64: the cache's type that a read of CTR_EL0 gives an app's code (arm64/mg_patch_arm64.c), an ARMv8 core's: 64-byte
 * lines of the instruction cache (IminLine 4) and of the data cache (DminLine 4), PIPT (L1Ip 3), reservations and
 * write-backs of 64 bytes (ERG, CWG 4), neither cache coherent of itself (IDC, DIC 0), bit 31 set as the architecture
 * has it.
 */
#define MG_ARM64_CTR_EL0 0x8444C004u
/* ARM64: an instruction Linux lets user code run and Windows refuses (a read of CTR_EL0, cache maintenance by address), done to `regs`. */
bool mg_patch_sys_emulate(u32 w, mg_addr *regs);
/* The same for the instruction at `pc`, where it faulted: the thread then goes on after it. */
bool mg_patch_sys_fault(mg_addr pc, mg_addr *regs);
/*
 * ARM64, the virtual x18 (arm64/mg_x18_arm64.c): the tests' switch (1 made, 0 not, -1 as the flags say: no-virtual-x18 on
 * Windows, virtual-x18 elsewhere), for libraries loaded from now on; and the trap of a br x18 no piece of island answers
 * (udf #0xa7), where the thread is sent to the value of its virtual x18 -- true, the target in *target.
 */
void mg_patch_set_virtual_x18(int on);
bool mg_patch_x18_fault(mg_addr pc, mg_addr *regs, mg_addr *target);
/*
 * 0 quiet, 1 one line per library, one naming its imports nothing provides (the first ones, as many as the line has room
 * for) and one naming its weak imports nothing provides, 2 every unresolved import as it is met as well.
 */
void mg_ld_set_verbosity(int v);

/* What was done to a library's code so it runs here, for reports and tests. */
typedef struct mg_ld_stats {
    u32 tp_reads;          /* thread-pointer reads redirected */
    u32 tp_reads_failed;   /* found but out of reach of an island */
    u32 tp_trapped;        /* ARM32 thread-pointer reads handled by a registered trap */
    u32 plt_entries;       /* ARM-mode PLT entries rewritten */
    u32 arm_functions;     /* exported functions in ARM (not Thumb) mode */
    u32 thumb_functions;
    u32 unresolved;        /* imports nothing provides, each name once */
    u32 weak_absent;       /* weak imports nothing provides, left 0, each name once (not C++'s _ZTH... nor the toolchain's __...) */
    u32 svc_sites;         /* direct system calls intercepted */
    u32 tp_led_out;        /* x86_64: accesses of the thread pointer's segment through a register, led out to the island */
    u32 svc_led_out;       /* 32-bit ARM: of svc_sites, ARM ones of a library of Go's led out to the core (arm/mg_patch.c), not traps; ARM64: every one led out */
    u32 x18_writes;        /* ARM64: instructions of its code that write x18, Windows' TEB (arm64/mg_patch_arm64.c), less words its mapping symbols mark as data */
    u32 ctr_reads;         /* ARM64: reads of CTR_EL0 made MG_ARM64_CTR_EL0's (Windows refuses them in user mode) */
    u32 far_sites;         /* 32-bit ARM: of tp_reads and svc_led_out, those with no island in reach, made a jump by address (arm/mg_patch.c) */
    u32 packed_pages;      /* x86_64, x86: pages of its code whose bytes were as even as enciphered ones when it was loaded, left for when it unpacks them; 32-bit ARM: those of the code its init function unpacks (arm/mg_patch.c) */
    u32 unpacked_pages;    /* of those, the ones it wrote and made executable again, walked then */
    u32 tp_late;           /* x86_64, x86: of tp_reads, those rewritten as they faulted, never seen by a walk (x86/mg_patch_x86.c) */
    u32 tp_native;         /* ARM64 on Windows: accesses of TPIDR_EL0 left as they are, the register the guest's own (mg_guest_tp_native) */
    /* ARM64, a library that writes x18, its x18 made virtual (arm64/mg_x18_arm64.c): */
    u32 x18_rewritten;     /* instructions that read or write x18 made branches to pieces of island that work on the thread's slot */
    u32 x18_reads;         /* of them, those that only read it */
    u32 x18_seqs;          /* exclusive sequences that name x18, made whole into one piece each */
    u32 x18_tables;        /* br x18 of a jump table recognised, its targets compared in the island */
    u32 x18_traps;         /* br x18 and ret x18 made the trap the fault handler sends where x18 says */
    u32 x18_runs;          /* runs of neighbours among them made one piece each, x18 loaded and stored once a run */
    u32 x18_left;          /* naming x18, left as they are: x18 into sp, forms not rewritten, no island in reach */
    u32 x18_doubt;         /* naming x18 outside the unwind tables' functions, among words that do not read as code: left */
    u32 x18_outside;       /* of x18_rewritten, outside the unwind tables' functions (in stretches that read as code) */
    u32 x18_island;        /* bytes of island they took */
} mg_ld_stats;
void mg_ld_get_stats(const mg_lib *lib, mg_ld_stats *out);
/* The committed memory of the libraries the loader mapped: their segments, as read from their files. */
u64 mg_ld_image_bytes(void);
/*
 * A library's code and read-only data in a section its copies in other scopes share (ld/mg_ld_text.c): whether this copy
 * is another's (shared) or the one that made it; how many copies map it and the scope of the first; the bytes of the span
 * it holds, of them filled so far, and of the copy's span its own (granules with addresses of its own, 32-bit ARM's).
 * False for a private copy, as every library had before.
 */
typedef struct mg_ld_text_info {
    bool shared, demand;
    int users, first_scope;
    u64 bytes, filled, own;
} mg_ld_text_info;
bool mg_ld_text_info_of(const mg_lib *lib, mg_ld_text_info *out);
/* Over every library's text: the bytes of their spans, of them filled, and what the copies beyond each text's first did not take. */
void mg_ld_text_totals(u64 *bytes, u64 *filled, u64 *shared);
/* The texts, the largest first, as many as `cap` has room for: "libchrome.so 61 of 217 MB filled, 3 copies; ...". False for none. */
bool mg_ld_text_describe(char *out, size_t cap);
/*
 * The fault handler's part (mg_core.c): a fault at `address` in a page of a library's text not filled yet, or not given
 * its access in this copy yet, filled and given it -- true, and the thread tries the access again. False for any other.
 * Takes no lock of the loader's: the text's own, which nothing holds while it faults.
 */
bool mg_ld_text_fault(mg_addr address, bool write, bool exec);
/*
 * Pages of [p, p + size) that the app is about to give an access of its own (mprotect, an mmap over them: an inline hook,
 * an unpacker), filled first where they are in a text: from then on their access is the app's, and their faults its own.
 */
void mg_ld_text_settle(void *p, size_t size);
/*
 * Pages of [p, p + size) in a copy's text filled and given their access now, as a fault there would have it, for code of
 * the core's that reads them where a fault must not happen (the fault handler's report): false where one is not readable
 * even so (a page of no segment's, one whose bytes could not be read). True where none is in a text.
 */
bool mg_ld_text_page_in(const void *p, size_t size);
/*
 * For a fault's report: what the loader's part knows of the page of `address` (and of `pc`'s, when it is another) where
 * either is in a copy's span or in the fault handler's list -- the copy, its scope and base, the page's access, whether
 * filled and given its access in this copy, whether the list holds this copy there, why the last fault there was not
 * taken. The bytes written into `out` (each part on a line of its own, starting "\n  "), 0 where neither is in a span.
 */
size_t mg_ld_text_explain(mg_addr address, mg_addr pc, bool write, bool exec, char *out, size_t cap);
/* With the flag ld-demand-audit: the pages of the texts filled as touched that have their access, compared with what they are to hold. */
void mg_ld_text_audit(void);
/* The bytes of the libraries' reservations reserved and not committed (the gaps between and after their segments). */
u64 mg_ld_reserved_bytes(void);
/* Whether a thread's stack for system calls (mg_tls.c, MG_TCB_SYSCALL) lies in [base, base + size): the census of the addresses asks. */
bool mg_tls_syscall_stack_in(const void *base, size_t size);

/*
 * The address to call for a guest function pointer. Thumb code is called as it
 * is; this is where an ARM-mode function gets its stand-in once ARM code is
 * translated rather than run (docs/ARCHITECTURE.md, "ARM mode"). Every call
 * from the host into guest code goes through it.
 */
mg_addr mg_code_entry(mg_addr fn);
#define MG_GFN(type, addr) ((type)mg_code_entry((mg_addr)(addr)))

/*
 * The fault handler's part of the linker. When `pc` is a rewritten PLT entry
 * that a thread was left on in Thumb state, `*target` is where the entry jumps
 * (bit 0 says Thumb, as in any code pointer) and the result is true.
 */
bool mg_ld_plt_target(mg_addr pc, mg_addr *target);

/*
 * The crash report's part (32-bit ARM): whether `lr` is where a call returns to, the instruction before it a BL or BLX in
 * an executable segment of the guest library lr is in -- 1 if so, 0 if lr is in such a library and is not (in its data, or
 * after any other instruction), -1 where that is not known (lr in no guest library, or another processor).
 */
int mg_ld_after_call(mg_addr lr);

#ifdef __cplusplus
}
#endif

#endif /* MG_LD_H */
