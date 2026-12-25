/*
 * The process as Android's linker describes it to the code in it: the executable, its program headers and its dynamic
 * section, whose DT_DEBUG leads to the linker's r_debug and its list of every library loaded (link_map), for code that
 * finds the libraries so instead of asking the linker.
 *
 * Mir Pay's protection library (libgp.so, package 759) has no imports at all: it finds the process's first stack through
 * /proc/self/stat (its 28th field, startstack), walks argv and envp there to the auxiliary vector, takes the executable's
 * program headers from AT_PHDR and AT_PHNUM, its dynamic section from PT_DYNAMIC, r_debug from DT_DEBUG, and in the
 * link_map list the libraries its unpacked code names (DT_NEEDED), each by its file name, whose symbol tables it then
 * reads for every function it calls. Here there was no /proc/self/stat, and it read through null as it started.
 *
 * On Android the executable is app_process32 (app_process64), the zygote every app's process is forked from; the list
 * begins with it, then the libraries it had loaded, then each library as it is loaded (bionic's
 * insert_link_map_into_debug_map, after the library is linked and before its constructors run). Here the executable is an
 * image of what such code reads of one: an ELF header, program headers (PT_PHDR, PT_INTERP, PT_LOAD, PT_DYNAMIC), a
 * dynamic section with DT_DEBUG and an empty symbol table. The system's libraries -- the shims, bionic/ -- are one image,
 * listed under each of their names (/system/lib/libc.so, libm.so, libdl.so...): an ELF image whose dynamic symbol table
 * has every system function and object registered, each symbol's value its distance from the image, as the vDSO's are
 * (bionic/mg_libc_misc.c). A library's import is bound to the same address by name whichever system library it names
 * (ld/mg_ld.c, resolve), and the image answers so. The libraries loaded from APKs and from the Android root are listed with
 * their own images, as they are.
 *
 * Made once, the first time anything asks for the executable (the auxiliary vector, a library's constructor arguments,
 * /proc/self/stat); libraries loaded before that are listed then, in the order they were loaded.
 */
#include "mg_ld_internal.h"

#include "../bionic/mg_bionic.h"
#include "../host/mg_host.h"

typedef struct g_link_map {
    mg_addr l_addr;                    /* the load bias */
    const char *l_name;
    const ElfW(Dyn) *l_ld;
    struct g_link_map *l_next, *l_prev;
} g_link_map;

typedef struct g_r_debug {
    i32 r_version;
    g_link_map *r_map;
    mg_addr r_brk;
    i32 r_state;                       /* RT_CONSISTENT 0, RT_ADD 1, RT_DELETE 2 */
    mg_addr r_ldbase;
} g_r_debug;

typedef struct image {
    u8 *base;
    size_t size;
    ElfW(Phdr) *phdr;
    int phnum;
    ElfW(Dyn) *dyn;
} image;

static mg_lock g_debug_lock = MG_LOCK_INIT;
static volatile i32 g_made;            /* 0 not yet, 1 being made, 2 made (or failed: g_exe.base NULL) */
static g_r_debug g_debug;
static g_link_map *g_tail;
static image g_exe, g_system;
static mg_addr g_exe_entry;

#if MG_GUEST_LP64
#define G_EXE_NAME "/system/bin/app_process64"
#define G_INTERP "/system/bin/linker64"
#else
#define G_EXE_NAME "/system/bin/app_process32"
#define G_INTERP "/system/bin/linker"
#endif

/* The system's libraries Android's zygote has loaded before an app's code runs, whose functions the shims are. */
static const char *const k_system_libs[] = { "libc.so", "libm.so", "libdl.so", "liblog.so", "libz.so", "libandroid.so", "libstdc++.so",
                                             "libjnigraphics.so", "libOpenSLES.so", "libnativewindow.so", "libmediandk.so", "libaaudio.so",
                                             "libcamera2ndk.so", "libsync.so" };

/* Their paths, as the list and dl_iterate_phdr name them (/system/lib/libc.so...): made with the list, never freed. */
static char *g_system_path[MG_COUNT(k_system_libs)];

/* Where a debugger puts its breakpoint, called before and after each change of the list, as bionic's rtld_db_dlactivity. */
static MG_NOINLINE void rtld_db_dlactivity(void) {}

/* ---------------------------------------------------------------- images */

typedef struct sym_list {
    const char **names;
    mg_addr *addrs;
    u32 n, cap;
    size_t chars;
} sym_list;

static void collect(const char *name, void *addr, void *user)
{
    sym_list *l = (sym_list *)user;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 1024;
        l->names = (const char **)mg_realloc((void *)l->names, l->cap * sizeof(*l->names));
        l->addrs = (mg_addr *)mg_realloc(l->addrs, l->cap * sizeof(*l->addrs));
    }
    l->names[l->n] = name;
    l->addrs[l->n++] = (mg_addr)addr;
    l->chars += strlen(name) + 1;
}

/* The System V hash of a symbol's name (DT_HASH). */
static u32 sysv_name_hash(const char *s)
{
    u32 h = 0, g;
    for (; *s; s++) {
        h = (h << 4) + (u8)*s;
        g = h & 0xf0000000u;
        if (g) h ^= g >> 24;
        h &= ~g;
    }
    return h;
}

/*
 * An image of `syms` (none for the executable's): the ELF header, its program headers, the dynamic section, a System V hash
 * table, the symbols and their names, in memory of the app's (an anonymous mapping, as the kernel's and the linker's are).
 * A symbol's type is a function's where its address is a Thumb function's on 32-bit ARM (bit 0: the host's code is all
 * Thumb), an object's otherwise; a function's elsewhere, where addresses do not say.
 */
static bool make_image(image *im, bool exe, const char *soname, const sym_list *syms)
{
    u32 nsym = (syms ? syms->n : 0) + 1, nbucket = nsym > 8 ? nsym / 2 + 1 : 1, i;
    int nph = exe ? 5 : 3, ndyn = exe ? 9 : 7, k = 0;
    size_t ph_at = sizeof(ElfW(Ehdr)), dyn_at = MG_ALIGN_UP(ph_at + nph * sizeof(ElfW(Phdr)), 8);
    size_t hash_at = dyn_at + ndyn * sizeof(ElfW(Dyn)), sym_at = MG_ALIGN_UP(hash_at + (2u + nbucket + nsym) * 4u, 8);
    size_t str_at = sym_at + nsym * sizeof(ElfW(Sym)), at, interp_at = 0, soname_at = 0, code_at, size;
    u8 *b;
    ElfW(Ehdr) *eh;
    ElfW(Phdr) *ph;
    ElfW(Dyn) *dyn;
    ElfW(Sym) *sym;
    u32 *hash;
    size = str_at + 1 + (syms ? syms->chars : 0) + strlen(soname) + 1 + sizeof(G_INTERP) + 16;
    size = MG_ALIGN_UP(size, MG_PAGE);
    b = (u8 *)mg_g_mmap2(NULL, size, 3 /* PROT_READ | PROT_WRITE */, 0x22 /* MAP_PRIVATE | MAP_ANONYMOUS */, -1, 0);
    if (!b || b == (u8 *)(mg_addr)-1) return false;
    memset(b, 0, size);
    eh = (ElfW(Ehdr) *)b;
    ph = (ElfW(Phdr) *)(b + ph_at);
    dyn = (ElfW(Dyn) *)(b + dyn_at);
    hash = (u32 *)(b + hash_at);
    sym = (ElfW(Sym) *)(b + sym_at);

    /* The names: the empty one, the symbols', the soname, the interpreter's path. */
    at = str_at + 1;
    for (i = 1; i < nsym; i++) {
        size_t n = strlen(syms->names[i - 1]) + 1;
        memcpy(b + at, syms->names[i - 1], n);
        sym[i].st_name = (u32)(at - str_at);
        sym[i].st_value = (mg_addr)(syms->addrs[i - 1] - (mg_addr)b);
#if MG_ARCH_ARM32
        sym[i].st_info = (u8)((STB_GLOBAL << 4) | ((syms->addrs[i - 1] & 1) ? STT_FUNC : STT_OBJECT));
#else
        sym[i].st_info = (u8)((STB_GLOBAL << 4) | STT_FUNC);
#endif
        sym[i].st_shndx = 1;           /* defined */
        at += n;
    }
    soname_at = at - str_at;
    memcpy(b + at, soname, strlen(soname) + 1);
    at += strlen(soname) + 1;
    if (exe) {
        interp_at = at;
        memcpy(b + at, G_INTERP, sizeof(G_INTERP));
        at += sizeof(G_INTERP);
    }
    code_at = MG_ALIGN_UP(at, 4);      /* the entry point's place, which nothing calls */

    /* One chain of symbols in each bucket, by the hash of their names. */
    hash[0] = nbucket;
    hash[1] = nsym;
    for (i = 1; i < nsym; i++) {
        u32 bucket = sysv_name_hash(syms->names[i - 1]) % nbucket;
        hash[2 + nbucket + i] = hash[2 + bucket];
        hash[2 + bucket] = i;
    }

    memcpy(eh->e_ident, "\177ELF", 4);
    eh->e_ident[4] = MG_ELFCLASS;
    eh->e_ident[5] = 1;                /* little-endian */
    eh->e_ident[6] = 1;
    eh->e_type = ET_DYN;               /* app_process is position-independent, as every executable on Android 5 and later */
    eh->e_machine = MG_EM;
    eh->e_version = 1;
    eh->e_entry = exe ? code_at : 0;
    eh->e_phoff = ph_at;
    eh->e_flags = MG_ARCH_ARM32 ? 0x05000200u : 0;     /* EABI 5, soft-float calls, as Android's own armeabi-v7a code */
    eh->e_ehsize = (u16)sizeof(ElfW(Ehdr));
    eh->e_phentsize = (u16)sizeof(ElfW(Phdr));
    eh->e_phnum = (u16)nph;
    eh->e_shentsize = (u16)sizeof(ElfW(Shdr));
    if (exe) {
        ph[k].p_type = 6;              /* PT_PHDR: the table itself, by which the load bias is found */
        ph[k].p_offset = ph[k].p_vaddr = ph[k].p_paddr = ph_at;
        ph[k].p_filesz = ph[k].p_memsz = nph * sizeof(ElfW(Phdr));
        ph[k].p_flags = PF_R;
        ph[k++].p_align = sizeof(mg_addr);
        ph[k].p_type = 3;              /* PT_INTERP */
        ph[k].p_offset = ph[k].p_vaddr = ph[k].p_paddr = interp_at;
        ph[k].p_filesz = ph[k].p_memsz = sizeof(G_INTERP);
        ph[k].p_flags = PF_R;
        ph[k++].p_align = 1;
    }
    ph[k].p_type = PT_LOAD;
    ph[k].p_filesz = ph[k].p_memsz = code_at + 4;
    ph[k].p_flags = PF_R | PF_X;
    ph[k++].p_align = MG_PAGE;
    ph[k].p_type = PT_DYNAMIC;
    ph[k].p_offset = ph[k].p_vaddr = ph[k].p_paddr = dyn_at;
    ph[k].p_filesz = ph[k].p_memsz = ndyn * sizeof(ElfW(Dyn));
    ph[k].p_flags = PF_R | PF_W;
    ph[k++].p_align = sizeof(mg_addr);
    ph[k].p_type = 0x6474e551u;        /* PT_GNU_STACK: not executable */
    ph[k].p_flags = PF_R | PF_W;
    ph[k++].p_align = 16;

    k = 0;
    if (!exe) {
        dyn[k].d_tag = DT_SONAME;
        dyn[k++].d_val = soname_at;
    }
    dyn[k].d_tag = DT_HASH;
    dyn[k++].d_val = hash_at;
    dyn[k].d_tag = DT_STRTAB;
    dyn[k++].d_val = str_at;
    dyn[k].d_tag = DT_SYMTAB;
    dyn[k++].d_val = sym_at;
    dyn[k].d_tag = DT_STRSZ;
    dyn[k++].d_val = at - str_at;
    dyn[k].d_tag = DT_SYMENT;
    dyn[k++].d_val = sizeof(ElfW(Sym));
    if (exe) {
        dyn[k].d_tag = 21;             /* DT_DEBUG: the linker's r_debug */
        dyn[k++].d_val = (mg_addr)&g_debug;
        dyn[k].d_tag = 0x6ffffffb;     /* DT_FLAGS_1: DF_1_NOW | DF_1_PIE */
        dyn[k++].d_val = 0x00000001u | 0x08000000u;
        dyn[k].d_tag = DT_FLAGS;       /* DF_BIND_NOW */
        dyn[k++].d_val = 8;
    }
    /* (dyn[k], DT_NULL, the end.) */

    im->base = b;
    im->size = size;
    im->phdr = ph;
    im->phnum = nph;
    im->dyn = dyn;
    if (exe) g_exe_entry = (mg_addr)b + code_at;
    return true;
}

/* -------------------------------------------------------------- the list */

/* An entry at the list's end, the debugger told before and after (the caller holds g_debug_lock). */
static void add_entry(mg_addr bias, const char *name, const ElfW(Dyn) *dyn)
{
    g_link_map *m = (g_link_map *)mg_alloc(sizeof(*m));
    m->l_addr = bias;
    m->l_name = name;
    m->l_ld = dyn;
    m->l_prev = g_tail;
    g_debug.r_state = 1;               /* RT_ADD */
    rtld_db_dlactivity();
    /* (Filled before it is linked in, the exchange a barrier: a reader that walks the list without the lock finds it whole.) */
    mg_atomic_cas_ptr(g_tail ? (void *volatile *)&g_tail->l_next : (void *volatile *)&g_debug.r_map, NULL, m);
    g_tail = m;
    g_debug.r_state = 0;               /* RT_CONSISTENT */
    rtld_db_dlactivity();
}

/*
 * The system's libc.so where it is a library of its own (ld/mg_ld.c, "the system's libc.so"): it takes the place the image
 * had under its name, right after the executable, as Android lists it -- in place, where the list was made before it
 * loaded (its name and dynamic section written first, its address last).
 */
static g_link_map *g_libc_entry;

static void add_lib(mg_lib *lib)
{
    if (lib->debug_listed || !lib->dyn || !lib->relocated) return;
    lib->debug_listed = true;
    if (mg_ld_is_system_libc(lib) && g_libc_entry) {
        g_debug.r_state = 1;           /* RT_ADD */
        rtld_db_dlactivity();
        g_libc_entry->l_name = mg_ld_lib_path(lib);
        g_libc_entry->l_ld = lib->dyn;
        g_libc_entry->l_addr = (mg_addr)lib->base;
        g_debug.r_state = 0;           /* RT_CONSISTENT */
        rtld_db_dlactivity();
        return;
    }
    add_entry((mg_addr)lib->base, mg_ld_lib_path(lib), lib->dyn);
}

/* The system's libc.so where it is loaded and linked, without loading it: NULL for none. */
static mg_lib *loaded_libc(void)
{
    mg_lib *lib;
    for (lib = mg_ld_first_lib(); lib; lib = lib->next)
        if (mg_ld_is_system_libc(lib) && lib->relocated) return lib;
    return NULL;
}

static void make(void)
{
    sym_list syms;
    mg_lib *lib;
    size_t i;
    memset(&syms, 0, sizeof(syms));
    g_debug.r_version = 1;
    g_debug.r_brk = (mg_addr)&rtld_db_dlactivity;
    if (!make_image(&g_exe, true, G_EXE_NAME, NULL)) {
        mg_err("ld: the executable's image could not be made: the auxiliary vector has no program headers");
        return;
    }
    add_entry((mg_addr)g_exe.base, G_EXE_NAME, g_exe.dyn);
    mg_bionic_each(collect, &syms);
    if (make_image(&g_system, false, "libc.so", &syms)) {
        for (i = 0; i < MG_COUNT(k_system_libs); i++) {
            g_system_path[i] = mg_fs_lib_path(k_system_libs[i], true);
            if (!strcmp(k_system_libs[i], "libc.so") && loaded_libc()) {
                add_lib(loaded_libc());
                continue;
            }
            add_entry((mg_addr)g_system.base, g_system_path[i], g_system.dyn);
            if (!strcmp(k_system_libs[i], "libc.so")) g_libc_entry = g_tail;
        }
        mg_info("ld: the system's libraries are an image of %u symbols, %u KB, listed for the code that reads the linker's list (r_debug)",
                (unsigned)syms.n, (unsigned)(g_system.size >> 10));
    } else {
        mg_err("ld: the system's libraries' image could not be made");
    }
    free((void *)syms.names);
    free(syms.addrs);
    /* (Libraries are never unloaded, and the list only grows at its end: walked without the list's lock.) */
    for (lib = mg_ld_first_lib(); lib; lib = lib->next) add_lib(lib);
}

static void ensure(void)
{
    if (g_made == 2) return;
    mg_lock_acquire(&g_debug_lock);
    if (!g_made) {
        g_made = 1;
        make();
        mg_atomic_xchg(&g_made, 2);
    }
    mg_lock_release(&g_debug_lock);
}

/* ---------------------------------------------------------------- outside */

void mg_ld_debug_add(mg_lib *lib)
{
    /* (Before the list is made, nothing: it lists the library when it is, relocated by then.) */
    mg_lock_acquire(&g_debug_lock);
    if (g_made) add_lib(lib);
    mg_lock_release(&g_debug_lock);
}

void mg_ld_debug_remove(mg_lib *lib)
{
    g_link_map *m;
    mg_lock_acquire(&g_debug_lock);
    if (lib->debug_listed) {
        for (m = g_debug.r_map; m && !(m->l_addr == (mg_addr)lib->base && m->l_ld == lib->dyn); m = m->l_next) { }
        if (m) {
            /* (Unlinked, not freed: a reader walking the list without the lock may be on it, and goes on from it.) */
            g_debug.r_state = 2;           /* RT_DELETE */
            rtld_db_dlactivity();
            if (m->l_prev) m->l_prev->l_next = m->l_next;
            if (m->l_next) m->l_next->l_prev = m->l_prev;
            if (g_tail == m) g_tail = m->l_prev;
            g_debug.r_state = 0;           /* RT_CONSISTENT */
            rtld_db_dlactivity();
        }
        lib->debug_listed = false;
    }
    mg_lock_release(&g_debug_lock);
}

const void *mg_ld_exe_phdr(unsigned *phnum, mg_addr *entry, mg_addr *start, mg_addr *end)
{
    ensure();
    if (phnum) *phnum = g_exe.base ? (unsigned)g_exe.phnum : 0;
    if (entry) *entry = g_exe.base ? g_exe_entry : 0;
    if (start) *start = (mg_addr)g_exe.base;
    if (end) *end = (mg_addr)g_exe.base + g_exe.size;
    return g_exe.base ? (const void *)g_exe.phdr : NULL;
}

const char *mg_ld_executable_path(void) { return G_EXE_NAME; }

bool mg_ld_executable_info(mg_addr *bias, const void **phdr, unsigned *phnum, mg_addr *entry)
{
    mg_addr start;
    const void *headers = mg_ld_exe_phdr(phnum, entry, &start, NULL);
    if (!headers) return false;
    if (bias) *bias = start;
    if (phdr) *phdr = headers;
    return true;
}

void mg_ld_debug_publish(mg_lib *lib) { mg_ld_debug_add(lib); }

const void *mg_ld_r_debug(void)
{
    ensure();
    return &g_debug;
}

/*
 * dl_iterate_phdr as bionic's walks the process: the executable first, then the system's libraries, then every library the
 * app loaded. It walked the app's libraries alone, and code that finds a system library so found none: ByteDance's
 * shadowhook (Discord Phoenix's) opens libc.so with its xDL -- the entry of dl_iterate_phdr whose name ends in libc.so,
 * its PT_DYNAMIC, its hash table and symbols -- for pthread_getspecific, pthread_setspecific, pthread_mutex_lock,
 * pthread_mutex_unlock and abort (sh_safe_init), and its init ended with SHADOWHOOK_ERRNO_INIT_SAFE ("shadowhook init ... init-errno: 11", 0.1.0.758). The system's are the image the list
 * has (above), under each of their names, its symbols' values their distance from it.
 */
int mg_ld_iterate_all(mg_ld_phdr_cb cb, void *user)
{
    mg_lib *libc, *lib;
    size_t i;
    int r = 0;
    ensure();
    libc = loaded_libc();
    if (g_exe.base) r = cb((mg_addr)g_exe.base, G_EXE_NAME, g_exe.phdr, (unsigned)g_exe.phnum, user);
    for (i = 0; !r && g_system.base && i < MG_COUNT(k_system_libs); i++) {
        /* (libc.so, where it is a library of its own, in the image's place: ld/mg_ld.c, "the system's libc.so".) */
        if (libc && !strcmp(k_system_libs[i], "libc.so")) r = cb((mg_addr)libc->base, mg_ld_lib_path(libc), libc->phdr, (unsigned)libc->phnum, user);
        else if (g_system_path[i]) r = cb((mg_addr)g_system.base, g_system_path[i], g_system.phdr, (unsigned)g_system.phnum, user);
    }
    /* Then the libraries loaded, the runtime's by their paths as Android names them, libc.so not again. */
    for (lib = mg_ld_first_lib(); !r && lib; lib = lib->next)
        if (lib != libc) r = cb((mg_addr)lib->base, mg_ld_lib_path(lib), lib->phdr, (unsigned)lib->phnum, user);
    return r;
}

/*
 * dladdr of a system function, as Android's names the library whose symbol it is: the system's image (above), its symbol of
 * that address, under libc.so's path. dladdr said nothing of them (it knows the libraries loaded from APKs and the Android
 * root alone), where Android's says /system/lib/libc.so and the function's name: code that checks where a function it was
 * handed lies finds it in no library.
 */
bool mg_ld_system_symbol_at(const void *addr, const char **lib_path, const char **name, const void **sym_addr, const void **lib_base)
{
    static char *path;
    const ElfW(Dyn) *d;
    const ElfW(Sym) *syms = NULL;
    const char *strs = NULL;
    const u32 *hash = NULL;
    u32 i, n;
    ensure();
    if (!g_system.base || !addr) return false;
    for (d = g_system.dyn; d->d_tag; d++) {
        if (d->d_tag == DT_SYMTAB) syms = (const ElfW(Sym) *)(void *)(g_system.base + d->d_val);
        else if (d->d_tag == DT_STRTAB) strs = (const char *)(g_system.base + d->d_val);
        else if (d->d_tag == DT_HASH) hash = (const u32 *)(void *)(g_system.base + d->d_val);
    }
    if (!syms || !strs || !hash) return false;
    n = hash[1];
    for (i = 1; i < n; i++) {
        if ((mg_addr)g_system.base + syms[i].st_value != (mg_addr)addr) continue;
        if (!path) path = mg_fs_lib_path("libc.so", true);
        if (lib_path) *lib_path = path;
        if (name) *name = strs + syms[i].st_name;
        if (sym_addr) *sym_addr = addr;
        if (lib_base) *lib_base = g_system.base;
        return true;
    }
    return false;
}
