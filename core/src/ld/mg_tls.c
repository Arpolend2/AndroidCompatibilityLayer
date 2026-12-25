/*
 * Guest thread-local storage.
 *
 * Each thread that runs guest code has a block that the guest's thread
 * pointer points at: bionic's slots first (code reads a few of them by
 * number), then the static thread-local data of every loaded library, each at
 * the offset it was given when it loaded (variant 1 of the ELF TLS ABI, as on
 * ARM: data above the thread pointer).
 *
 * The block has room for MG_TLS_STATIC_MAX bytes of library data from the
 * start, so a library loaded later -- after threads exist -- still gets its
 * data in every thread without moving anything a thread may be using.
 *
 * A library unloaded with its process (mg_ld_unload_scope: the process's
 * threads stopped for good, nothing runs its code any more) gives its place
 * and its module number back, for a library loaded after it. They were never
 * given back: Chrome 158 starts a process for each of its utility services,
 * each with a copy of libchrome.so of 1816 bytes of thread-local data, and
 * ends it a second later; nine copies filled the room, and the renderer that
 * came after found none ("no room for 1816 bytes of thread-local data") and
 * read its thread-local data at address 0 (HP Elite x3, 0.1.0.795).
 *
 * A library whose block has no place left in the static room -- Facebook's libpapayamerged.so, 5.5 KB after its other
 * merged libraries had taken most of the 16 KB, read its variables at address 0 (0.1.0.850) -- is given a module number
 * alone, and its block is dynamic, as bionic's is for a library dlopen'd once threads exist: each thread's is made at the
 * thread's first __tls_get_addr of it, from its initial data, and freed with the thread. That serves the global- and
 * local-dynamic accesses, which go through __tls_get_addr; an initial-exec one (a thread pointer offset, or ARM64's
 * descriptor) cannot reach it, and the loader says so (mg_ld.c).
 */
#include "../host/mg_host.h"
#include "mg_ld_internal.h"

/* A thread's block of a dynamic library: whose (its tls_dynamic_id), where, and the allocation it is aligned in. */
typedef struct tls_dynamic {
    u32 id;
    u8 *at;
    void *made;
} tls_dynamic;
/*
 * On iOS a block also holds what the entries to host functions save of the guest's (host/darwin/mg_ios_asm.S): its r9 and
 * return address for every call into the host that has not returned yet, a pair each, and in the word just below the
 * thread pointer how far they reach.
 */
#if defined(__APPLE__)
#define SAVED_WORDS 2048
#endif

typedef struct tls_block {
    struct tls_block *next, *prev;
#if defined(__APPLE__)
    u32 saved[SAVED_WORDS];
    u32 *saved_top;
#endif
    void *tcb[MG_TCB_SLOTS];
    u8 data[MG_TLS_STATIC_MAX];
    tls_dynamic dynamic[64];           /* by module number - 1 (g_tls_libs) */
} tls_block;

static mg_lock g_tls_lock = MG_LOCK_NAMED("the thread-local data's lock");
#if defined(__APPLE__)
_Static_assert(offsetof(tls_block, tcb) - offsetof(tls_block, saved_top) == 4, "the saved pairs' top is the word below the thread pointer");
#endif

static tls_block *g_blocks;
/* The library of each module number (module i + 1), NULL where it was unloaded: that number and its place are free. */
static mg_lib *g_tls_libs[64];
static u32 g_ntls_libs;              /* the module numbers given so far, the highest */

static u32 g_dynamic_ids;

static void init_lib_data(tls_block *b, const mg_lib *lib)
{
    u8 *at;
    if (!lib || !lib->tls_ready) return;
    if (lib->tls_dynamic) {
        const tls_dynamic *d = &b->dynamic[lib->tls_module - 1];
        if (d->id != lib->tls_dynamic_id || !d->at) return;
        at = d->at;
    } else {
        at = (u8 *)b->tcb + lib->tls_offset;
    }
    if (lib->tls_filesz) memcpy(at, lib->tls_image, lib->tls_filesz);
    memset(at + lib->tls_filesz, 0, lib->tls_memsz - lib->tls_filesz);
}

bool mg_tls_register(mg_lib *lib)
{
    const mg_addr first = (mg_addr)(MG_TCB_SLOTS * sizeof(void *)), end = first + MG_TLS_STATIC_MAX;
    mg_addr align = lib->tls_align < 4 ? 4 : lib->tls_align, start = first;
    u32 i, slot = MG_COUNT(g_tls_libs);
    if (align > 64 || (align & (align - 1)) || lib->tls_filesz > lib->tls_memsz ||
        lib->tls_memsz > SIZE_MAX - align) {
        lib->has_tls = false;
        return false;
    }
    mg_lock_acquire(&g_tls_lock);
    /* The lowest place that fits beside the libraries' loaded now -- offsets are from the thread pointer, so that is what is
       aligned --, so that what an unloaded library held is used again. */
    for (;;) {
        mg_addr at = MG_ALIGN_UP(start, align), past = 0;
        for (i = 0; i < g_ntls_libs; i++) {
            const mg_lib *o = g_tls_libs[i];
            if (o && !o->tls_dynamic && at < o->tls_offset + o->tls_memsz && o->tls_offset < at + lib->tls_memsz && o->tls_offset + o->tls_memsz > past)
                past = o->tls_offset + o->tls_memsz;
        }
        if (!past) {
            start = at;
            break;
        }
        start = past;
        if (start >= end) break;
    }
    /* A module number an unloaded library left, else the next. */
    for (i = 0; i < g_ntls_libs && slot == MG_COUNT(g_tls_libs); i++)
        if (!g_tls_libs[i]) slot = i;
    if (slot == MG_COUNT(g_tls_libs) && g_ntls_libs >= MG_COUNT(g_tls_libs)) {
        mg_lock_release(&g_tls_lock);
        lib->has_tls = false;
        return false;
    }
    if (slot == MG_COUNT(g_tls_libs)) slot = g_ntls_libs++;
    /* No place left in the static room: a block of its own in each thread, made as the thread first asks (see above). */
    lib->tls_dynamic = start > end || lib->tls_memsz > end - start;
    lib->tls_offset = lib->tls_dynamic ? 0 : start;
    if (lib->tls_dynamic) lib->tls_dynamic_id = ++g_dynamic_ids;
    g_tls_libs[slot] = lib;
    lib->tls_module = slot + 1;
    mg_lock_release(&g_tls_lock);
    if (lib->tls_dynamic)
        mg_info("ld: %s: its %u bytes of thread-local data have no place left in the threads' static blocks (%u KB): a block of "
                "its own in each thread, made at the thread's first use (__tls_get_addr), as bionic's for a library loaded late",
                lib->name ? lib->name : "?", (unsigned)lib->tls_memsz, (unsigned)(MG_TLS_STATIC_MAX >> 10));
    return true;
}

/*
 * The initial data is copied only once the library is relocated: .tdata holds pointers (a thread_local const char *
 * initialised to a string literal), which relocation makes addresses. Copied at registration, as it was, the threads that
 * already existed -- the main thread, always -- kept the library's link-time values: Brave's libchrome.so read its thread
 * name through one and strlen faulted at 0x00c0aa77.
 */
void mg_tls_ready(mg_lib *lib)
{
    tls_block *b;
    if (!lib->has_tls) return;
    mg_lock_acquire(&g_tls_lock);
    lib->tls_ready = true;
    for (b = g_blocks; b; b = b->next) init_lib_data(b, lib);
    mg_lock_release(&g_tls_lock);
}

/*
 * The stack guard, bionic's slot 5, which code of x86_64, x86 and ARM64 reads at every function with an array on its
 * stack, from the thread pointer (32-bit ARM's code reads the global __stack_chk_guard instead). One value for the
 * process, as bionic's, given to every thread as it first runs guest code: in its block, and in the host's own slot where
 * the patched reads find it (mg_guest_guard_set, x86/mg_patch_x86.c).
 */
void mg_tls_forget(mg_lib *lib)
{
    if (!lib->has_tls) return;
    mg_lock_acquire(&g_tls_lock);
    lib->tls_ready = false;
    /* Its module number and its place free for a library loaded later (the header says why). */
    if (lib->tls_module >= 1 && lib->tls_module <= g_ntls_libs && g_tls_libs[lib->tls_module - 1] == lib) g_tls_libs[lib->tls_module - 1] = NULL;
    mg_lock_release(&g_tls_lock);
}

static mg_addr stack_guard(void)
{
    static volatile mg_addr guard;
    if (!guard) {
        mg_addr g = 0;
        mg_random(&g, sizeof(g));
        /* (A zero byte at the bottom, as bionic's has, which ends a string overrun before it reaches the rest.) */
        guard = (g & ~(mg_addr)0xff) | 0x100;
    }
    return guard;
}

#if (MG_ARCH_X86_64 || MG_ARCH_ARM64 || MG_ARCH_ARM32) && MG_GUEST_CODE
/* Whether every block gets a stack for system calls (MG_TCB_SYSCALL): since a library has one of its own led out. */
static bool g_syscall_stacks;

void mg_tls_syscall_stacks(void)
{
    tls_block *b;
    mg_lock_acquire(&g_tls_lock);
    if (!g_syscall_stacks) {
        g_syscall_stacks = true;
        /* (Another thread's own stack is not known here: the host's thread block says it, where the entry looks.) */
        for (b = g_blocks; b; b = b->next)
            if (!b->tcb[MG_TCB_SYSCALL]) b->tcb[MG_TCB_SYSCALL] = mg_patch_syscall_stack_new(NULL, NULL, b->tcb[MG_TCB_HOST]);
    }
    mg_lock_release(&g_tls_lock);
}
#endif

bool mg_tls_syscall_stack_in(const void *base, size_t size)
{
#if (MG_ARCH_X86_64 || MG_ARCH_ARM64 || MG_ARCH_ARM32) && MG_GUEST_CODE
    tls_block *b;
    bool in = false;
    mg_lock_acquire(&g_tls_lock);
    for (b = g_blocks; b && !in; b = b->next) {
        const u8 *s = (const u8 *)b->tcb[MG_TCB_SYSCALL];
        in = s && s >= (const u8 *)base && s < (const u8 *)base + size;
    }
    mg_lock_release(&g_tls_lock);
    return in;
#else
    (void)base;
    (void)size;
    return false;
#endif
}

void **mg_tls_thread_pointer(void)
{
    void **tp = (void **)mg_guest_tp_get();
    tls_block *b;
    u32 i;
    if (tp) return tp;
    /* The thread's first step towards Android code, whoever made it: the app, a driver, the shell. */
    mg_thread_whole_stack();
    b = (tls_block *)mg_alloc(sizeof(*b));
    /* bionic's slot 0 is the thread pointer itself; the others are filled in by the pthread shim as it needs them. */
    b->tcb[0] = b->tcb;
    b->tcb[5] = (void *)stack_guard();
#if MG_ARCH_ARM64 && defined(MG_CORE_ELF)
    /* The thread's TEB, which x18 holds in the core's code (MG_TCB_HOST: for the system calls led out, mg_patch_arm64.c). */
    __asm__ volatile("mov %0, x18" : "=r"(b->tcb[MG_TCB_HOST]));
#endif
    mg_guest_guard_set(stack_guard());
#if defined(__APPLE__)
    b->saved_top = b->saved;
#endif
    mg_lock_acquire(&g_tls_lock);
    for (i = 0; i < g_ntls_libs; i++) init_lib_data(b, g_tls_libs[i]);
    b->next = g_blocks;
    if (g_blocks) g_blocks->prev = b;
    g_blocks = b;
#if (MG_ARCH_X86_64 || MG_ARCH_ARM64 || MG_ARCH_ARM32) && MG_GUEST_CODE
    if (g_syscall_stacks) {
        void *lo = NULL, *hi = NULL;
        mg_thread_stack_bounds(&lo, &hi);
        b->tcb[MG_TCB_SYSCALL] = mg_patch_syscall_stack_new(lo, hi, b->tcb[MG_TCB_HOST]);
    }
#endif
    mg_lock_release(&g_tls_lock);
    mg_guest_tp_set(b->tcb);
    return b->tcb;
}

void mg_tls_thread_exit(void)
{
    void **tp = (void **)mg_guest_tp_get();
    tls_block *b;
    if (!tp) return;
    b = (tls_block *)((u8 *)tp - offsetof(tls_block, tcb));
#if defined(__APPLE__)
    /* Called from inside a call of guest code into the host (DetachCurrentThread, say): the entry that call came through
       still has to find the guest's r9 and return address here on its way back, so the block stays, a small leak. */
    if (b->saved_top != b->saved) return;
#endif
    mg_lock_acquire(&g_tls_lock);
    if (b->prev) b->prev->next = b->next;
    else g_blocks = b->next;
    if (b->next) b->next->prev = b->prev;
    mg_lock_release(&g_tls_lock);
    mg_guest_tp_set(NULL);
#if (MG_ARCH_X86_64 || MG_ARCH_ARM64 || MG_ARCH_ARM32) && MG_GUEST_CODE
    if (b->tcb[MG_TCB_SYSCALL]) mg_patch_syscall_stack_free(b->tcb[MG_TCB_SYSCALL]);
#endif
    {
        u32 i;
        for (i = 0; i < MG_COUNT(b->dynamic); i++) free(b->dynamic[i].made);
    }
    free(b);
}

/*
 * The calling thread's block of a dynamic library (see above), made now if the thread has none of this library's: its
 * initial data and zeros, aligned as it asks. Only the thread itself reads or writes its entries. NULL if out of memory.
 */
static u8 *dynamic_block(void **tp, const mg_lib *lib)
{
    tls_block *b = (tls_block *)((u8 *)tp - offsetof(tls_block, tcb));
    tls_dynamic *d = &b->dynamic[lib->tls_module - 1];
    mg_addr align = lib->tls_align < 8 ? 8 : lib->tls_align;
    if (d->id == lib->tls_dynamic_id && d->at) return d->at;
    free(d->made);
    d->made = mg_try_alloc((size_t)(lib->tls_memsz + align));
    d->id = 0;
    d->at = NULL;
    if (!d->made) return NULL;
    d->at = (u8 *)MG_ALIGN_UP((mg_addr)d->made, align);
    if (lib->tls_ready && lib->tls_filesz) memcpy(d->at, lib->tls_image, lib->tls_filesz);
    d->id = lib->tls_dynamic_id;
    return d->at;
}

/* The address of a thread-local variable: module as R_ARM_TLS_DTPMOD32 gave it, offset within that module's block. */
void *mg_tls_get_addr(u32 module, mg_addr offset)
{
    void **tp = mg_tls_thread_pointer();
    const mg_lib *lib = module && module <= g_ntls_libs ? g_tls_libs[module - 1] : NULL;
    u8 *result = NULL;
    bool exhausted = false;
    if (!lib) return NULL;
    if (!lib->tls_dynamic) return (u8 *)tp + lib->tls_offset + offset;
    /* (Under the lock: mg_tls_ready fills the thread's dynamic blocks from another thread.) */
    mg_lock_acquire(&g_tls_lock);
    lib = module <= g_ntls_libs ? g_tls_libs[module - 1] : NULL;
    if (lib && lib->tls_dynamic && offset <= lib->tls_memsz) {
        u8 *block = dynamic_block(tp, lib);
        if (block) result = block + offset;
        else exhausted = true;
    }
    mg_lock_release(&g_tls_lock);
    if (exhausted) mg_warn("ld: cannot allocate a dynamic TLS block for module %u", module);
    return result;
}
