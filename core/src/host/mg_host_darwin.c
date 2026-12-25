/*
 * The host layer over iOS (armv7, iOS 6 and later; a jailbroken device, which
 * lets a program run code it wrote itself).
 *
 * Compiled with the rest of the core to Android's calling convention
 * (docs/IOS-ABI.md). It calls iOS directly wherever the two conventions agree --
 * 32-bit arguments, structures with no 64-bit members out of their AAPCS
 * places -- and through host/darwin/mg_darwin_sys.c wherever they do not
 * (an off_t, a struct stat). Close to mg_host_posix.c, which it was made from;
 * what iOS lacks of Linux is done another way here and says so.
 */
#if defined(__APPLE__)

#include "mg_host.h"
#include "darwin/mg_darwin_sys.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <libkern/OSCacheControl.h>
#include <math.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <sys/event.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/statvfs.h>
#include <strings.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* (sys/stat.h is here for mkdir's prototype and these: its struct stat is iOS's layout, never used in this file.) */
#define S_IFMT_ S_IFMT
#define S_IFDIR_ S_IFDIR

/* The neutral structure is laid out alike by both conventions; mg_darwin_sys.c checks the same from Apple's side. */
_Static_assert(sizeof(mg_sys_stat) == 80 && offsetof(mg_sys_stat, size) == 8 && offsetof(mg_sys_stat, blocks) == 48, "mg_sys_stat");

u64 mg_call_aligned(void *fn, void *arg);
/* mg_call_aligned for a signal handler: the VFP registers and FPSCR kept, which iOS 6's sigreturn does not put back. */
u64 mg_call_signal(void *fn, void *arg);

/* ---------------------------------------------------------------- memory */

static int prot_of(int prot)
{
    switch (prot) {
    case MG_PROT_R: return PROT_READ;
    case MG_PROT_RW: return PROT_READ | PROT_WRITE;
    case MG_PROT_RX: return PROT_READ | PROT_EXEC;
    case MG_PROT_RWX: return PROT_READ | PROT_WRITE | PROT_EXEC;
    default: return PROT_NONE;
    }
}

static void *mm(void *addr, size_t len, int prot, int flags, int fd, u64 off)
{
    return mg_sys_mmap(addr, (u32)len, prot, flags, fd, (u32)off, (u32)(off >> 32));
}

void *mg_mem_reserve(size_t size)
{
    void *p = mm(NULL, size, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

/*
 * (Darwin's mmap places a mapping where it fits from the bottom up, not from the top: a lasting block goes wherever it
 * fits, as any other.)
 */
void *mg_mem_reserve_high(size_t size) { return mg_mem_reserve(size); }
/* (No stretch looked at here: placed as mg_mem_reserve places it.) */
void *mg_mem_reserve_largest(size_t size, size_t keep)
{
    (void)keep;
    return mg_mem_reserve(size);
}

/* Sections: a Mach memory entry, each view a vm_map of it. */
struct mg_section {
    u32 entry;
    u64 size;
};

static volatile i32 g_views_kb;

static void views_count(size_t size, int sign) { mg_atomic_add(&g_views_kb, sign * (i32)((size + 1023) >> 10)); }

u32 mg_views_kb(void) { return (u32)g_views_kb; }

void mg_views_set_high(int on) { (void)on; }

u32 mg_views_high_made(void) { return 0; }

/* (Code runs from a Mach memory entry's views as they are: mg_section_create's.) */
mg_section *mg_section_create_code(u64 size) { return mg_section_create(size); }

mg_section *mg_section_create(u64 size)
{
    mg_section *s;
    u32 entry;
    if (!size) return NULL;
    size = MG_ALIGN_UP(size, (u64)MG_PAGE);
    entry = mg_sys_mem_entry((u32)size, (u32)(size >> 32));
    if (!entry) return NULL;
    s = (mg_section *)calloc(1, sizeof(*s));
    if (!s) {
        mg_sys_mem_free(entry);
        return NULL;
    }
    s->entry = entry;
    s->size = size;
    return s;
}

static void *section_view(mg_section *s, u64 offset, size_t size, int prot, void **base)
{
    void *v;
    if (!s || !size) return NULL;
    size = MG_ALIGN_UP(size, MG_PAGE);
    v = mg_sys_mem_map(s->entry, (u32)offset, (u32)(offset >> 32), (u32)size, prot);
    if (!v) return NULL;
    views_count(size, 1);
    if (base) *base = v;
    return v;
}

void *mg_section_map(mg_section *s, u64 offset, size_t size, bool writable, void **base)
{
    return section_view(s, offset, size, writable ? 3 : 1, base);
}

void *mg_section_map_code(mg_section *s, u64 offset, size_t size, void **base) { return section_view(s, offset, size, 5, base); }

/*
 * Copy-on-write views of a section, as Linux's MAP_PRIVATE of a memfd and Windows' FILE_MAP_COPY have them: a page shows
 * the section's bytes -- what is written to the section after the view was made too (ld/mg_ld_text.c fills a text a page
 * at a time, as it is first touched, through a writable view of its own) -- until the view's own page is written, and is
 * the process's own from then on. Mach has no such view: vm_map's copy is the section as it was when the view was made
 * (Mach's copy is a snapshot, and a text so viewed showed zeros), and a view with no copy is the section itself, which a
 * write into would change for every copy. So a view here is the section itself (no copy), kept in g_private_views, and
 * nothing may write into one but the core's own window: a part of it given write access (mprotect: an app's inline hook,
 * an unpacker's pass over its code, the core's own patch of app code) is made the process's own first, in place and at
 * once -- vm_map's copy of those bytes put over them with the access they had (mg_sys_mem_privatize), a thread running
 * that code meanwhile never finding a hole -- and is no view of the section after. (Earlier than Linux by a little: a page
 * made writable and never written stops showing what is written to the section later; a text is written only where no
 * copy has a page yet.)
 */
typedef struct private_view {
    u8 *at;
    size_t size;
    u32 entry;
    u64 offset;
} private_view;
static private_view *g_private_views;
static u32 g_nprivate_views, g_private_views_cap;
static mg_lock g_private_views_lock = MG_LOCK_INIT;

/* The views' parts in [p, p + size) taken out of the list (the parts outside kept); with `own`, each made the process's own first. */
static void private_views_cut(u8 *p, size_t size, bool own)
{
    u32 i = 0;
    u8 *end = p + size;
    if (!g_nprivate_views) return;
    mg_lock_acquire(&g_private_views_lock);
    while (i < g_nprivate_views) {
        private_view v = g_private_views[i];
        u8 *a, *b;
        if (v.at + v.size <= p || end <= v.at) {
            i++;
            continue;
        }
        a = v.at > p ? v.at : p;
        b = v.at + v.size < end ? v.at + v.size : end;
        if (own) {
            u64 off = v.offset + (u64)(a - v.at);
            /* (Counted a view still, as mg_section_unmap takes the whole view back.) */
            if (mg_sys_mem_privatize(v.entry, (u32)off, (u32)(off >> 32), a, (u32)(b - a)) != 0)
                mg_warn("host: part of a view of a section could not be made the process's own at %p (%u KB): a write there is every copy's",
                        (void *)a, (unsigned)((b - a) >> 10));
        }
        /* What is left of the view: before the part, and after it. */
        if (a > v.at && b < v.at + v.size) {
            if (g_nprivate_views == g_private_views_cap) {
                g_private_views_cap = g_private_views_cap ? g_private_views_cap * 2 : 64;
                g_private_views = (private_view *)mg_realloc(g_private_views, sizeof(*g_private_views) * g_private_views_cap);
            }
            g_private_views[i].size = (size_t)(a - v.at);
            g_private_views[g_nprivate_views].at = b;
            g_private_views[g_nprivate_views].size = (size_t)(v.at + v.size - b);
            g_private_views[g_nprivate_views].entry = v.entry;
            g_private_views[g_nprivate_views].offset = v.offset + (u64)(b - v.at);
            g_nprivate_views++;
            i++;
        } else if (a > v.at) {
            g_private_views[i].size = (size_t)(a - v.at);
            i++;
        } else if (b < v.at + v.size) {
            g_private_views[i].at = b;
            g_private_views[i].size = (size_t)(v.at + v.size - b);
            g_private_views[i].offset = v.offset + (u64)(b - v.at);
            i++;
        } else {
            g_private_views[i] = g_private_views[--g_nprivate_views];
        }
    }
    mg_lock_release(&g_private_views_lock);
}

void *mg_section_map_private(mg_section *s, u64 offset, size_t size, void *at)
{
    void *v;
    if (!s || !size || !at) return NULL;
    size = MG_ALIGN_UP(size, MG_PAGE);
    v = mg_sys_mem_map_at(s->entry, (u32)offset, (u32)(offset >> 32), (u32)size, at, 0);
    if (!v) return NULL;
    views_count(size, 1);
    mg_lock_acquire(&g_private_views_lock);
    if (g_nprivate_views == g_private_views_cap) {
        g_private_views_cap = g_private_views_cap ? g_private_views_cap * 2 : 64;
        g_private_views = (private_view *)mg_realloc(g_private_views, sizeof(*g_private_views) * g_private_views_cap);
    }
    g_private_views[g_nprivate_views].at = (u8 *)v;
    g_private_views[g_nprivate_views].size = size;
    g_private_views[g_nprivate_views].entry = s->entry;
    g_private_views[g_nprivate_views].offset = offset;
    g_nprivate_views++;
    mg_lock_release(&g_private_views_lock);
    return v;
}

/*
 * Whether such views may be run: the entry was made of memory that may be run where the jailbreak lets it
 * (mg_sys_mem_entry), and a view of it then may be too. Asked once of a page's view, and said.
 */
bool mg_section_code_views(void)
{
    static volatile i32 known = -1;
    if (known < 0) {
        bool ok = false;
        mg_section *s = mg_section_create(MG_PAGE);
        void *at = s ? mg_mem_reserve(MG_PAGE) : NULL;
        if (at) {
            mg_mem_release(at, MG_PAGE);
            if (mg_section_map_private(s, 0, MG_PAGE, at) == at) {
                ok = mg_mem_protect(at, MG_PAGE, MG_PROT_RX);
                mg_section_unmap(at, MG_PAGE);
            }
        }
        mg_section_close(s);
        mg_info("host: copy-on-write views of a section %s be run here (a library's copies %s its code)", ok ? "may" : "may not",
                ok ? "share" : "are copies of");
        mg_atomic_xchg(&known, ok ? 1 : 0);
    }
    return known == 1;
}

/* A view of a file holds its file here: an unlinked or replaced file stays for whoever has it mapped. */
bool mg_view_holds_file(const void *base) { return base != NULL; }

void mg_section_unmap(void *base, size_t size)
{
    if (!base || !size) return;
    size = MG_ALIGN_UP(size, MG_PAGE);
    private_views_cut((u8 *)base, size, false);
    munmap(base, size);
    views_count(size, -1);
}

/* (A Mach memory entry has no file to pwrite to: a view is mapped instead.) */
bool mg_section_write(mg_section *s, u64 offset, const void *buf, size_t n)
{
    (void)s;
    (void)offset;
    (void)buf;
    (void)n;
    return false;
}

void mg_section_close(mg_section *s)
{
    if (!s) return;
    mg_sys_mem_free(s->entry);
    free(s);
}

void *mg_mem_reserve_at(void *p, size_t size)
{
    /* A hint, which the kernel follows when the range is free; anything else is given back. */
    void *got = p ? mm(p, size, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0) : MAP_FAILED;
    if (got == MAP_FAILED) return NULL;
    if (got != p) {
        munmap(got, size);
        return NULL;
    }
    return got;
}

/* (Write access to a part of a copy-on-write view of a section: the part made the process's own first, mg_section_map_private.) */
static void before_writable(void *p, size_t size, int prot)
{
    if (g_nprivate_views && (prot_of(prot) & PROT_WRITE)) private_views_cut((u8 *)p, size, true);
}

bool mg_mem_commit(void *p, size_t size, int prot)
{
    before_writable(p, size, prot);
    return mprotect(p, size, prot_of(prot)) == 0;
}

bool mg_mem_rwx(void) { return true; }

bool mg_mem_protect(void *p, size_t size, int prot)
{
    before_writable(p, size, prot);
    return mprotect(p, size, prot_of(prot)) == 0;
}

bool mg_mem_stack_end(void *p, size_t size) { return mprotect(p, size, PROT_NONE) == 0; }

bool mg_mem_decommit(void *p, size_t size)
{
    void *q;
    private_views_cut((u8 *)p, size, false);
    q = mm(p, size, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    return q != MAP_FAILED;
}

bool mg_mem_protect_committed(void *p, size_t size, int prot) { return mg_mem_protect(p, size, prot); }

i64 mg_mem_committed(const void *p, size_t size)
{
    (void)p;
    (void)size;
    return -1;
}

i64 mg_mem_touched_from(const void *lo, const void *hi)
{
    (void)lo;
    (void)hi;
    return -1;
}

/*
 * Given back as Linux's MADV_DONTNEED gives anonymous memory back, not decommitted as on Windows: fresh pages of the
 * system's in their place, readable and writable, zero when first touched. iOS 6 runs every signal's handler on the
 * thread's own stack, whatever SA_ONSTACK asks (the fault stack below is never used: a probe of its own on the iPad 2,
 * SIGILL and SIGBUS alike), and a thread whose stack pointer is on a page given back -- a goroutine's stack in Go's heap,
 * freed by other code -- faulted with its frame due on that page, which the kernel cannot write: it ended the process with
 * SIGILL at once. The layer is told (`fn`) as elsewhere, and counts them given back; no fault takes one back here, so a
 * page the app writes into again is counted given back still (the census's figure is that much low).
 */
size_t mg_mem_discard(void *p, size_t size, void (*fn)(u8 *at, size_t n, void *user), void *user)
{
    void *q;
    if (fn) fn((u8 *)p, size, user);
    q = mm(p, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    return q == p ? size : 0;
}

static void (*g_before_system_write)(void *p, size_t size);
void mg_mem_set_before_system_write(void (*fn)(void *p, size_t size)) { g_before_system_write = fn; }

bool mg_mem_page_state(const void *p, bool *committed, int *prot)
{
    (void)p;
    (void)committed;
    (void)prot;
    return false;
}
int mg_mem_writable(const void *p)
{
    int fds[2], w;
    if (pipe(fds) != 0) return -1;
    w = write(fds[1], p, 1) != 1 ? 0 : read(fds[0], (void *)p, 1) == 1 ? 1 : 0;
    close(fds[0]);
    close(fds[1]);
    return w;
}
#define BEFORE_SYSTEM_WRITE(p, n) do { if (g_before_system_write && (n)) g_before_system_write((p), (n)); } while (0)
static void (*g_before_system_read)(const void *p, size_t size);
void mg_mem_set_before_system_read(void (*fn)(const void *p, size_t size)) { g_before_system_read = fn; }
#define BEFORE_SYSTEM_READ(p, n) do { if (g_before_system_read && (n)) g_before_system_read((p), (n)); } while (0)

void mg_mem_release(void *p, size_t size)
{
    private_views_cut((u8 *)p, size, false);
    munmap(p, size);
}

void mg_icache_flush(void *p, size_t size) { sys_icache_invalidate(p, size); }

void *mg_mem_alloc(size_t size)
{
    void *p = mm(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

/* (No write watch here: a caller takes every page for written.) */
void *mg_mem_alloc_watched(size_t size)
{
    (void)size;
    return NULL;
}

/* (The space is not walked here: the caller makes it as before, mg_host.h.) */
void *mg_mem_alloc_fit(size_t size, bool watched)
{
    (void)size;
    (void)watched;
    return NULL;
}

void mg_mem_fit_window(void *lo, void *hi)
{
    (void)lo;
    (void)hi;
}

u32 mg_host_last_error(void) { return (u32)errno; }

int mg_mem_written_pages(void *p, size_t size, u32 *out, int max, bool reset)
{
    (void)p;
    (void)size;
    (void)out;
    (void)max;
    (void)reset;
    return -1;
}

/* (Nothing is watched here: no store is ever to be found by a watch.) */
bool mg_mem_flush_writes(void) { return false; }

static u64 (*g_limit)(void), (*g_usage)(void);
void mg_mem_set_probe(u64 (*limit)(void), u64 (*usage)(void)) { g_limit = limit; g_usage = usage; }
u64 mg_mem_limit(void) { return g_limit ? g_limit() : 0; }
u64 mg_mem_usage(void) { return g_usage ? g_usage() : mg_sys_resident(); }

/* ------------------------------------------------- emulated thread-locals
 *
 * The core's thread-local variables (MG_THREAD_LOCAL) are compiled with
 * -femulated-tls, iOS 6 having no TLS of its own: each access asks this for
 * the calling thread's copy. compiler-rt's emutls.c does the same; this one
 * is the core's, since iOS 6's libraries do not have it.
 */
typedef struct emutls_control {
    size_t size, align;
    union {
        uintptr_t index;               /* 1-based once given; 0 before */
        void *address;
    } object;
    void *value;                       /* the initial bytes, or NULL for zeros */
} emutls_control;

typedef struct emutls_array {
    size_t n;
    void *data[];
} emutls_array;

static pthread_key_t g_emutls_key;
static pthread_once_t g_emutls_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_emutls_lock = PTHREAD_MUTEX_INITIALIZER;
static uintptr_t g_emutls_count;

static void emutls_free(void *p)
{
    emutls_array *a = (emutls_array *)p;
    size_t i;
    if (!a) return;
    for (i = 0; i < a->n; i++)
        if (a->data[i]) free(((void **)a->data[i])[-1]);
    free(a);
}

static void emutls_init(void) { pthread_key_create(&g_emutls_key, emutls_free); }

void *__emutls_get_address(emutls_control *c);
void *__emutls_get_address(emutls_control *c)
{
    uintptr_t index = __atomic_load_n(&c->object.index, __ATOMIC_ACQUIRE);
    emutls_array *a;
    if (!index) {
        pthread_once(&g_emutls_once, emutls_init);
        pthread_mutex_lock(&g_emutls_lock);
        index = c->object.index;
        if (!index) {
            index = ++g_emutls_count;
            __atomic_store_n(&c->object.index, index, __ATOMIC_RELEASE);
        }
        pthread_mutex_unlock(&g_emutls_lock);
    }
    a = (emutls_array *)pthread_getspecific(g_emutls_key);
    if (!a || a->n < index) {
        size_t n = index + 16, old = a ? a->n : 0;
        emutls_array *b = (emutls_array *)realloc(a, sizeof(*b) + n * sizeof(void *));
        if (!b) abort();
        memset(b->data + old, 0, (n - old) * sizeof(void *));
        b->n = n;
        a = b;
        pthread_setspecific(g_emutls_key, a);
    }
    if (!a->data[index - 1]) {
        /* Aligned as asked, with the block malloc gave just before it so that it can be freed. */
        size_t align = c->align < sizeof(void *) ? sizeof(void *) : c->align;
        u8 *raw = (u8 *)malloc(c->size + align + sizeof(void *));
        u8 *at;
        if (!raw) abort();
        at = (u8 *)MG_ALIGN_UP((uintptr_t)raw + sizeof(void *), align);
        ((void **)at)[-1] = raw;
        if (c->value) memcpy(at, c->value, c->size);
        else memset(at, 0, c->size);
        a->data[index - 1] = at;
    }
    return a->data[index - 1];
}

/* Not known here (the tests run on whatever machine), but through a test's probe. */
static u64 (*g_available_probe)(void);
void mg_mem_set_available_probe(u64 (*available)(void)) { g_available_probe = available; }
u64 mg_mem_available(void) { return g_available_probe ? g_available_probe() : 0; }
u64 mg_mem_physical(void) { return 0; }

/* (Linux overcommits: no commit charge of the process's to say.) */
bool mg_mem_commit_charge(u64 *private_bytes, u64 *shared_bytes)
{
    (void)private_bytes;
    (void)shared_bytes;
    return false;
}

bool mg_mem_commit_peak(u64 *peak_bytes)
{
    (void)peak_bytes;
    return false;
}

u64 mg_mem_page_faults(void)
{
    struct rusage u;
    return getrusage(RUSAGE_SELF, &u) == 0 ? (u64)u.ru_minflt + (u64)u.ru_majflt : 0;
}

/* --------------------------------------------------------------- threads */

struct mg_thread {
    pthread_t t;
    mach_port_t port;
    mg_thread_fn fn;
    void *arg;
    /*
     * Stopped for the collector (mg_thread_suspend): its registers as the signal found them, whether it may go on, and
     * whether its handler is in its wait (1 from the registers' saving until it leaves the wait).
     */
    mg_thread_regs regs;
    volatile i32 go_on, stopped;
    /*
     * For the processor's profile (mg_thread_each): its name, its place in the list of the threads mg_thread_start started,
     * how deep it is in the layer's waits now (written by the thread alone), and the profile's word.
     */
    char name[24];
    mg_thread *list_prev, *list_next;
    bool listed;
    volatile i32 waits;
    void *volatile note;
    /* The waits it came out of (mg_thread_wakes): written by the thread alone. */
    volatile i32 wakes;
    /* What it waits on (mg_thread_wait_of), as its latest wait began, and what it said of its next wait (mg_thread_wait_say). */
    volatile i32 wait_kind;
    const char *volatile wait_what;
    volatile bool wait_said;
    const void *volatile wait_on, *volatile wait_caller;
    const mg_thread *volatile wait_holder;
    const char *wait_say;
    /* What held it up (mg_thread_held_up): its time in the layer's waits (the outermost), the stops other threads made of
       it; and those keeping it from ending (mg_thread_hold). */
    u64 wait_from;
    volatile u64 waited_ns;
    volatile i32 stops;
    volatile u64 stop_from, stopped_ns;
    volatile i32 users;
};

static MG_THREAD_LOCAL mg_thread *t_current;

/*
 * The calling thread waits in one of the layer's waits from here to WAIT_END (mg_thread_waiting): nothing for a thread not
 * ours. WAIT_BEGIN_ON says what it waits on (mg_thread_wait_of), as mg_host_win32.c's.
 */
#define WAIT_BEGIN_ON(kind, name, on, holder)                                   \
    mg_thread *const waiter_ = t_current;                                       \
    if (waiter_) {                                                              \
        waiter_->wait_kind = (kind);                                            \
        waiter_->wait_what = waiter_->wait_say ? waiter_->wait_say : (name);    \
        waiter_->wait_said = waiter_->wait_say != NULL;                         \
        waiter_->wait_say = NULL;                                               \
        waiter_->wait_on = (on);                                                \
        waiter_->wait_caller = MG_HOST_CALLER();                                \
        waiter_->wait_holder = (holder);                                        \
        if (waiter_->waits++ == 0) waiter_->wait_from = mg_time_monotonic_ns(); \
    }
#define WAIT_END()                     \
    if (waiter_ && --waiter_->waits == 0) waiter_->waited_ns += mg_time_monotonic_ns() - waiter_->wait_from, waiter_->wakes++

static void (*volatile g_end_hook)(void);
void mg_thread_set_end_hook(void (*fn)(void)) { g_end_hook = fn; }

/* The threads mg_thread_start started that run now (mg_thread_each): joined as each starts, left as it ends. */
static pthread_rwlock_t g_list_lock = PTHREAD_RWLOCK_INITIALIZER;
static mg_thread *g_list;
static void (*volatile g_leave_hook)(mg_thread *t);

void mg_thread_set_leave_hook(void (*fn)(mg_thread *t)) { g_leave_hook = fn; }

static void list_join(mg_thread *t)
{
    pthread_rwlock_wrlock(&g_list_lock);
    t->list_prev = NULL;
    t->list_next = g_list;
    if (g_list) g_list->list_prev = t;
    g_list = t;
    t->listed = true;
    pthread_rwlock_unlock(&g_list_lock);
}

static void list_leave(mg_thread *t)
{
    void (*hook)(mg_thread *) = g_leave_hook;
    if (!t || !t->listed) return;
    if (hook) hook(t);
    pthread_rwlock_wrlock(&g_list_lock);
    if (t->list_prev) t->list_prev->list_next = t->list_next;
    else g_list = t->list_next;
    if (t->list_next) t->list_next->list_prev = t->list_prev;
    t->listed = false;
    pthread_rwlock_unlock(&g_list_lock);
}

void mg_thread_each(void (*fn)(mg_thread *t, void *user), void *user)
{
    mg_thread *t;
    pthread_rwlock_rdlock(&g_list_lock);
    for (t = g_list; t; t = t->list_next) fn(t, user);
    pthread_rwlock_unlock(&g_list_lock);
}

const char *mg_thread_name(const mg_thread *t) { return t ? t->name : ""; }
bool mg_thread_waiting(const mg_thread *t) { return t && t->waits > 0; }

bool mg_thread_wait_of(const mg_thread *t, mg_thread_wait *w)
{
    memset(w, 0, sizeof(*w));
    if (!t || t->waits <= 0) return false;
    w->kind = (int)t->wait_kind;
    w->what = t->wait_what;
    w->said = t->wait_said;
    w->on = t->wait_on;
    w->from = t->wait_caller;
    w->holder = t->wait_holder;
    return true;
}

void mg_thread_wait_say(const char *what)
{
    if (t_current) t_current->wait_say = what;
}

bool mg_thread_name_if_live(const mg_thread *t, char *out, size_t cap)
{
    mg_thread *x;
    bool found = false;
    if (!cap) return false;
    out[0] = 0;
    if (!t) return false;
    pthread_rwlock_rdlock(&g_list_lock);
    for (x = g_list; x && x != t; x = x->list_next) {}
    if (x) {
        mg_strlcpy(out, x->name, cap);
        found = true;
    }
    pthread_rwlock_unlock(&g_list_lock);
    return found;
}
void *volatile *mg_thread_note(mg_thread *t) { return &t->note; }

/* (The thread, ending, waits for its holders before its record can go: thread_main.) */
bool mg_thread_hold(mg_thread *t)
{
    if (!t) return false;
    mg_atomic_add(&t->users, 1);
    return true;
}
void mg_thread_let_go(mg_thread *t)
{
    if (t) mg_atomic_add(&t->users, -1);
}

void mg_thread_held_up(mg_thread *t, u64 *waited_ns, u32 *stops, u64 *stopped_ns)
{
    if (!t) t = t_current;
    *waited_ns = t ? t->waited_ns : 0;
    *stops = t ? (u32)t->stops : 0;
    *stopped_ns = t ? t->stopped_ns : 0;
}

static void thread_body(void *p)
{
    mg_thread *t = (mg_thread *)p;
    t_current = t;
    t->port = pthread_mach_thread_np(pthread_self());
    if (t->name[0]) pthread_setname_np(t->name);
    list_join(t);
    t->fn(t->arg);
    if (g_end_hook) g_end_hook();
    list_leave(t);
    while (mg_atomic_cas(&t->users, 0, 0) != 0) sched_yield();
}

/* (iOS starts a thread on a stack it aligned its own way: the core's code begins on one aligned to 8.) */
static void *thread_main(void *p)
{
    mg_call_aligned((void *)thread_body, p);
    return NULL;
}

void mg_thread_runs_app_code(void) { }
bool mg_thread_set_priority(mg_thread *t, int level)
{
    (void)t;
    (void)level;
    return false;
}
void mg_thread_watch_starved(u64 after_ns) { (void)after_ns; }
void mg_thread_set_app(mg_thread *t) { (void)t; }
/* (No priorities are set here: nothing to turn off.) */
void mg_thread_priorities_off(void) { }
int mg_thread_lift_begin(void) { return -1; }
void mg_thread_lift_end(int was) { (void)was; }
int mg_thread_priority(mg_thread *t, u32 *lifts)
{
    (void)t;
    if (lifts) *lifts = 0;
    return 0;
}
bool mg_thread_ran_by_priority(u64 ran[MG_PRIO_RAN])
{
    memset(ran, 0, sizeof(u64) * MG_PRIO_RAN);
    return false;
}
/* (Linux's scheduler gives a thread of a higher nice value a share of the processor: a lock's holder is never kept from it.) */
u32 mg_thread_lock_lifts(void) { return 0; }
bool mg_machine_cpu_ns(u64 *idle, u64 *all)
{
    *idle = *all = 0;
    return false;
}

bool mg_thread_prefer_fast_cores(mg_thread *t, bool on)
{
    (void)t;
    (void)on;
    return false;
}

bool mg_host_has_fast_cores(void) { return false; }
bool mg_host_fast_cores_hard(void) { return false; }

int mg_host_unwind(const mg_thread_regs *regs, const void *stack, mg_addr at, size_t len, mg_addr *out, int max)
{
    (void)regs;
    (void)stack;
    (void)at;
    (void)len;
    (void)out;
    (void)max;
    return 0;
}

static u64 tv_ns(time_value_t t) { return (u64)t.seconds * 1000000000ull + (u64)t.microseconds * 1000ull; }

u64 mg_thread_cpu_ns(mg_thread *t)
{
    thread_basic_info_data_t info;
    mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
    mach_port_t port = t ? t->port : pthread_mach_thread_np(pthread_self());
    if (!port || thread_info(port, THREAD_BASIC_INFO, (thread_info_t)&info, &count) != KERN_SUCCESS) return 0;
    return tv_ns(info.user_time) + tv_ns(info.system_time);
}

u64 mg_process_cpu_ns(void)
{
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0) return 0;
    return ((u64)ru.ru_utime.tv_sec + (u64)ru.ru_stime.tv_sec) * 1000000000ull
           + ((u64)ru.ru_utime.tv_usec + (u64)ru.ru_stime.tv_usec) * 1000ull;
}

u64 mg_thread_cycles(mg_thread *t) { return mg_thread_cpu_ns(t); }
u32 mg_thread_wakes(mg_thread *t) { return t ? (u32)t->wakes : 0; }

/* (A thread's clock here is user and kernel time together.) */
bool mg_thread_cpu_parts(mg_thread *t, u64 *user, u64 *kernel)
{
    *user = mg_thread_cpu_ns(t);
    *kernel = 0;
    return false;
}

mg_thread *mg_thread_current(void)
{
    if (!t_current) {
        t_current = (mg_thread *)mg_alloc(sizeof(*t_current));
        t_current->t = pthread_self();
        t_current->port = pthread_mach_thread_np(pthread_self());
    }
    return t_current;
}

/*
 * Interrupting a thread in guest code: a signal of the host's own, whose handler looks at where the thread was. iOS has
 * no real-time signals; SIGUSR2 is free, since Android code never reaches a host signal handler of its own (bionic's
 * sigaction is the layer's).
 */
#define INTERRUPT_SIGNAL SIGUSR2
static void (*g_interrupt_fn)(void);
static bool (*g_interrupt_in_guest)(mg_addr pc);
static volatile i32 g_interrupts_asked, g_interrupts_done;
/* The patcher's word for a register (mg_guest_scratch_where, below with the guest thread pointer), which on_interrupt keeps. */
static MG_THREAD_LOCAL mg_addr g_guest_scratch;

void mg_thread_interrupt_report(char *out, size_t size)
{
    snprintf(out, size, "%d asked for, %d found the thread in guest code", (int)g_interrupts_asked, (int)g_interrupts_done);
}

typedef struct sig_args {
    int sig;
    siginfo_t *si;
    void *ctx;
} sig_args;

static void interrupt_body(void *p)
{
    sig_args *a = (sig_args *)p;
    ucontext_t *uc = (ucontext_t *)a->ctx;
    if (g_interrupt_fn && g_interrupt_in_guest && g_interrupt_in_guest((mg_addr)(uc->uc_mcontext->__ss.__pc & ~1u))) {
        /* (The patcher's word for a register: the thread may have been in the middle of a piece of island that keeps one
           there, and what runs here may use the word too.) */
        mg_addr scratch = g_guest_scratch;
        mg_atomic_add(&g_interrupts_done, 1);
        g_interrupt_fn();
        g_guest_scratch = scratch;
    }
}

static void on_interrupt(int sig, siginfo_t *si, void *ctx)
{
    int saved = errno;
    sig_args a = { sig, si, ctx };
    mg_call_signal((void *)interrupt_body, &a);
    errno = saved;
}

void mg_thread_set_interrupt(void (*fn)(void), bool (*in_guest_code)(mg_addr pc))
{
    struct sigaction sa;
    g_interrupt_fn = fn;
    g_interrupt_in_guest = in_guest_code;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_interrupt;
    /* NODEFER: `fn` may wait (a handler that parks its thread), and another interruption has to get through meanwhile. */
    sa.sa_flags = SA_SIGINFO | SA_RESTART | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(INTERRUPT_SIGNAL, &sa, NULL);
}

static void regs_of(const arm_thread_state_t *st, mg_thread_regs *out)
{
    int i;
    memset(out, 0, sizeof(*out));
    out->sp = st->__sp;
    out->pc = st->__pc;
    out->flags = st->__cpsr;
    for (i = 0; i < 13; i++) out->r[i] = st->__r[i];
    out->r[13] = st->__lr;
    out->n = 14;
}

/* Stopping a thread for the collector: Mach stops it where it is and says its registers, no signal needed. */
static bool stop_and_read(mach_port_t port, mg_thread_regs *out)
{
    arm_thread_state_t st;
    mach_msg_type_number_t count = ARM_THREAD_STATE_COUNT;
    if (thread_suspend(port) != KERN_SUCCESS) return false;
    if (thread_get_state(port, ARM_THREAD_STATE, (thread_state_t)&st, &count) != KERN_SUCCESS) {
        thread_resume(port);
        return false;
    }
    regs_of(&st, out);
    return true;
}

bool mg_thread_suspend(mg_thread *t, mg_thread_regs *out)
{
    memset(out, 0, sizeof(*out));
    if (!t || pthread_equal(t->t, pthread_self())) return false;
    u64 from = mg_time_monotonic_ns();
    if (!t->port) t->port = pthread_mach_thread_np(t->t);
    if (!stop_and_read(t->port, out)) return false;
    out->kernel = -1;
    t->stop_from = from;
    mg_atomic_add(&t->stops, 1);
    return true;
}

void mg_thread_resume(mg_thread *t)
{
    if (!t || !t->port) return;
    if (t->stop_from) t->stopped_ns += mg_time_monotonic_ns() - t->stop_from;
    thread_resume(t->port);
}

void mg_thread_suspend_report(char *out, size_t size) { snprintf(out, size, "registers as Mach's thread_get_state gave them"); }

/* (x18 is nobody's here: mg_host.h.) */
void mg_thread_set_x18_report(void (*fn)(mg_addr pc, mg_addr x18, mg_addr teb, u32 thread, u32 stops)) { (void)fn; }

/* No hardware breakpoints here: see mg_host.h. */
bool mg_breakpoints_available(void) { return false; }
bool mg_breakpoints_stop(void) { return false; }
bool mg_breakpoint_add(mg_addr at)
{
    (void)at;
    return false;
}
int mg_breakpoint_count(void) { return 0; }
bool mg_breakpoints_arm(mg_thread *t)
{
    (void)t;
    return true;
}
const char *mg_breakpoints_why(void) { return ""; }

bool mg_thread_interrupt(mg_thread *t)
{
    if (!t || !g_interrupt_fn) return false;
    mg_atomic_add(&g_interrupts_asked, 1);
    return pthread_kill(t->t, INTERRUPT_SIGNAL) == 0;
}

/* (The stack is not looked at here: mg_host.h. The core moves the guest's handler itself.) */
bool mg_thread_interrupt_on(mg_thread *t, mg_addr stack_lo, mg_addr stack_hi)
{
    (void)stack_lo;
    (void)stack_hi;
    return mg_thread_interrupt(t);
}

mg_thread *mg_thread_start(mg_thread_fn fn, void *arg, size_t stack_size, const char *name)
{
    mg_thread *t = (mg_thread *)mg_alloc(sizeof(*t));
    pthread_attr_t a;

    t->fn = fn;
    t->arg = arg;
    if (name) mg_strlcpy(t->name, name, sizeof(t->name));
    pthread_attr_init(&a);
    /* iOS gives a new thread 512 KB; Android code expects about a megabyte. */
    if (!stack_size) stack_size = 1024 * 1024;
    pthread_attr_setstacksize(&a, MG_ALIGN_UP(stack_size < 65536 ? 65536 : stack_size, MG_PAGE));
    if (pthread_create(&t->t, &a, thread_main, t) != 0) {
        pthread_attr_destroy(&a);
        free(t);
        return NULL;
    }
    pthread_attr_destroy(&a);
    return t;
}

void mg_thread_join(mg_thread *t)
{
    WAIT_BEGIN_ON(MG_WAIT_JOIN, NULL, t, t);
    pthread_join(t->t, NULL);
    WAIT_END();
    free(t);
}

void mg_thread_detach(mg_thread *t)
{
    /* The thread's main still reads t; it is small and lives as long as the process. */
    pthread_detach(t->t);
}

void mg_thread_exit(void)
{
    if (g_end_hook) g_end_hook();
    list_leave(t_current);
    pthread_exit(NULL);
}

u32 mg_thread_self_id(void) { return (u32)pthread_mach_thread_np(pthread_self()); }
u32 mg_thread_id(const mg_thread *t) { return t ? (u32)t->port : 0; }

int mg_thread_snapshot_id(u32 id, mg_thread_regs *regs, mg_addr *words, int max_words)
{
    vm_size_t got = 0;
    memset(regs, 0, sizeof(*regs));
    if (!id || id == mg_thread_self_id() || !stop_and_read((mach_port_t)id, regs)) return -1;
    /* Read through the kernel: a word past the stack's end is refused, not a fault. */
    if (max_words > 0 && vm_read_overwrite(mach_task_self(), (vm_address_t)regs->sp, (vm_size_t)max_words * 4, (vm_address_t)words, &got) != KERN_SUCCESS) {
        int n;
        got = 0;
        for (n = 0; n < max_words; n++) {
            vm_size_t one = 0;
            if (vm_read_overwrite(mach_task_self(), (vm_address_t)(regs->sp + 4u * (u32)n), 4, (vm_address_t)&words[n], &one) != KERN_SUCCESS) break;
            got += one;
        }
    }
    thread_resume((mach_port_t)id);
    return (int)(got / 4);
}

void mg_thread_yield(void) { sched_yield(); }

void mg_host_timer_fine(bool want) { (void)want; }

void mg_sleep_ns(u64 ns)
{
    struct timespec ts;
    WAIT_BEGIN_ON(MG_WAIT_SLEEP, NULL, NULL, NULL);
    ts.tv_sec = (time_t)(ns / 1000000000ull);
    ts.tv_nsec = (long)(ns % 1000000000ull);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) { }
    WAIT_END();
}

/* iOS keeps the processor's number in the low two bits of TPIDRURO (the TSD base is the rest: the guest thread pointer). */
int mg_cpu_current(void)
{
    uintptr_t v;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(v));
    return (int)(v & 3);
}

int mg_cpu_count(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
}

/*
 * Divide instructions (sdiv, udiv): an armv7s processor's (Apple's A6 and A6X), not an armv7 one's (Cortex-A8, A9: the A4,
 * the A5). hw.cpusubtype says which.
 */
bool mg_cpu_arm_divide(void)
{
    static int known = -1;
    if (known < 0) {
        int sub = 0;
        size_t len = sizeof(sub);
        known = sysctlbyname("hw.cpusubtype", &sub, &len, NULL, 0) == 0 && sub == 11 /* CPU_SUBTYPE_ARM_V7S */ ? 1 : 0;
    }
    return known == 1;
}

void mg_lock_init(mg_lock *l) { pthread_mutex_init(&l->m, NULL); }

/* (A lock another thread holds is a wait, mg_thread_waiting; who takes it is written down, `owner`, the holder a wait names.) */
void mg_lock_acquire(mg_lock *l)
{
    if (pthread_mutex_trylock(&l->m) != 0) {
        WAIT_BEGIN_ON(MG_WAIT_LOCK, l->name, l, l->owner);
        pthread_mutex_lock(&l->m);
        WAIT_END();
    }
    l->owner = t_current;
}
bool mg_lock_try(mg_lock *l)
{
    if (pthread_mutex_trylock(&l->m) != 0) return false;
    l->owner = t_current;
    return true;
}
void mg_lock_release(mg_lock *l) { pthread_mutex_unlock(&l->m); }

/* iOS has no monotonic clock for conditions (pthread_condattr_setclock); it has relative waits, which need none. */
void mg_cond_init(mg_cond *c)
{
    pthread_cond_init(&c->c, NULL);
    c->monotonic = true;
}

void mg_cond_wait(mg_cond *c, mg_lock *l)
{
    WAIT_BEGIN_ON(MG_WAIT_COND, l->name, c, NULL);
    pthread_cond_wait(&c->c, &l->m);
    WAIT_END();
    l->owner = t_current;
}

bool mg_cond_wait_ns(mg_cond *c, mg_lock *l, u64 ns)
{
    struct timespec ts;
    int r;
    WAIT_BEGIN_ON(MG_WAIT_COND, l->name, c, NULL);
    ts.tv_sec = (time_t)(ns / 1000000000ull);
    ts.tv_nsec = (long)(ns % 1000000000ull);
    r = pthread_cond_timedwait_relative_np(&c->c, &l->m, &ts);
    WAIT_END();
    l->owner = t_current;
    return r == 0;
}

void mg_cond_signal(mg_cond *c) { pthread_cond_signal(&c->c); }
void mg_cond_broadcast(mg_cond *c) { pthread_cond_broadcast(&c->c); }

i32 mg_atomic_cas(volatile i32 *p, i32 expect, i32 value) { return __sync_val_compare_and_swap(p, expect, value); }
i32 mg_atomic_add(volatile i32 *p, i32 delta) { return __sync_add_and_fetch(p, delta); }
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST); }
void *mg_atomic_cas_ptr(void *volatile *p, void *expect, void *value) { return __sync_val_compare_and_swap(p, expect, value); }
i64 mg_atomic_cas64(volatile i64 *p, i64 expect, i64 value) { return __sync_val_compare_and_swap(p, expect, value); }

/*
 * Waiting on a word: iOS before 10 has no futex (__ulock_wait came with iOS 10), so waiters share 64 buckets, each a
 * mutex and a condition. A waiter checks the word under its bucket's mutex and sleeps on its condition, which releases
 * the mutex atomically; a waker takes the same mutex and wakes the whole bucket. Nothing is missed: the word is changed
 * before the wake, and either the waiter saw the change or it was asleep when the wake came. A waiter woken for another
 * word of its bucket sees its own unchanged and returns all the same, which callers take as the spurious wake a futex
 * may give too.
 */
#define FUTEX_BUCKETS 64
static struct futex_bucket {
    pthread_mutex_t m;
    pthread_cond_t c;
} g_futex[FUTEX_BUCKETS] = { [0 ... FUTEX_BUCKETS - 1] = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER } };

static struct futex_bucket *bucket_of(volatile i32 *addr) { return &g_futex[(((uintptr_t)addr >> 2) * 2654435761u) >> 26]; }

bool mg_futex_wait(volatile i32 *addr, i32 expect, u64 timeout_ns)
{
    struct futex_bucket *b = bucket_of(addr);
    bool in_time = true;
    WAIT_BEGIN_ON(MG_WAIT_FUTEX, NULL, (const void *)addr, NULL);
    pthread_mutex_lock(&b->m);
    if (*addr == expect) {
        if (timeout_ns) {
            struct timespec ts;
            ts.tv_sec = (time_t)(timeout_ns / 1000000000ull);
            ts.tv_nsec = (long)(timeout_ns % 1000000000ull);
            in_time = pthread_cond_timedwait_relative_np(&b->c, &b->m, &ts) != ETIMEDOUT;
        } else {
            pthread_cond_wait(&b->c, &b->m);
        }
    }
    pthread_mutex_unlock(&b->m);
    WAIT_END();
    return in_time;
}

void mg_futex_wake(volatile i32 *addr, bool all)
{
    struct futex_bucket *b = bucket_of(addr);
    (void)all;
    pthread_mutex_lock(&b->m);
    pthread_cond_broadcast(&b->c);
    pthread_mutex_unlock(&b->m);
}

/*
 * A stack for the thread's faults, of their own (sigaltstack), which the fault handler is taken on (SA_ONSTACK,
 * mg_fault_set_handler). On the thread's own stack the kernel lays the handler's frame below the stack pointer: a fault
 * at the first touch of a page of that stack which is not there -- a goroutine's stack is a piece of Go's heap, whose free
 * pages Go's runtime gives back with madvise (bionic/mg_libc_mem.c) -- has the frame due on that same page, which the
 * kernel cannot write, and the process ended at once, with no word of the core's (exit 139: a Go library's 1000
 * goroutines with 64 KB frames, in 3 of 10 runs). Its lowest page is a guard; it goes with the thread (the key's
 * destructor), or stays with the first one. (iOS 6 never takes a handler there: SA_ONSTACK is ignored, mg_mem_discard.
 * Kept for the iOS versions that honour it.)
 */
enum { FAULT_STACK = 128 * 1024, FAULT_STACK_GUARD = 4096 };
static pthread_key_t g_fault_stack_key;
static pthread_once_t g_fault_stack_once = PTHREAD_ONCE_INIT;
static MG_THREAD_LOCAL bool t_fault_stack;

static void fault_stack_gone(void *base)
{
    stack_t ss;
    memset(&ss, 0, sizeof(ss));
    ss.ss_flags = SS_DISABLE;
    sigaltstack(&ss, NULL);
    munmap(base, FAULT_STACK_GUARD + FAULT_STACK);
}

static void fault_stack_key(void) { pthread_key_create(&g_fault_stack_key, fault_stack_gone); }

static void fault_stack_take(void)
{
    stack_t ss;
    u8 *base;
    if (t_fault_stack) return;
    t_fault_stack = true;
    pthread_once(&g_fault_stack_once, fault_stack_key);
    base = (u8 *)mm(NULL, FAULT_STACK_GUARD + FAULT_STACK, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (base == (u8 *)MAP_FAILED) return;
    memset(&ss, 0, sizeof(ss));
    ss.ss_sp = base + FAULT_STACK_GUARD;
    ss.ss_size = FAULT_STACK;
    if (mprotect(ss.ss_sp, FAULT_STACK, PROT_READ | PROT_WRITE) != 0 || sigaltstack(&ss, NULL) != 0) {
        munmap(base, FAULT_STACK_GUARD + FAULT_STACK);
        return;
    }
    pthread_setspecific(g_fault_stack_key, base);
}

/* A thread's stack is all there from the start here (and the first thread's grows wherever it is touched); its faults get a stack of their own. */
void mg_thread_whole_stack(void) { fault_stack_take(); }

/* Nothing of the host's own goes by a thread's stack limits here. */
void mg_thread_stack_limits(void *lo, void *hi, void **was_lo, void **was_hi)
{
    (void)lo;
    (void)hi;
    if (was_lo) *was_lo = NULL;
    if (was_hi) *was_hi = NULL;
}

/* No stack of the core's is told here (mg_host.h): a thread runs on its own. */
bool mg_thread_stack_can_tell(void) { return false; }
void mg_thread_stack_tell(void *lo, void *limit, void *hi, mg_stack_told *was)
{
    (void)lo;
    (void)limit;
    (void)hi;
    if (was) was->lo = was->limit = was->hi = NULL;
}
void mg_thread_stack_untell(const mg_stack_told *was) { (void)was; }

void mg_thread_stack_bounds(void **lo, void **hi)
{
    /* pthread_get_stackaddr_np says the top: stacks grow down. */
    u8 *top = (u8 *)pthread_get_stackaddr_np(pthread_self());
    size_t size = pthread_get_stacksize_np(pthread_self());
    *hi = top;
    *lo = top - size;
}

u32 mg_tls_alloc(void)
{
    pthread_key_t k;
    if (pthread_key_create(&k, NULL) != 0) mg_fatal("out of thread-local slots");
    return (u32)k;
}
void *mg_tls_get(u32 key) { return pthread_getspecific((pthread_key_t)key); }
void mg_tls_set(u32 key, void *value) { pthread_setspecific((pthread_key_t)key, value); }

u32 mg_tls_alloc_ending(void (*end)(void *value))
{
    pthread_key_t k;
    if (pthread_key_create(&k, end) != 0) mg_fatal("out of thread-local slots");
    return (u32)k;
}
void mg_tls_set_ending(u32 key, void *value) { pthread_setspecific((pthread_key_t)key, value); }
const char *mg_heap_kind(void) { return "the C library's own heap"; }

/* ------------------------------------------------- the guest thread pointer
 *
 * On iOS TPIDRURO holds the thread's TSD base -- the array pthread_getspecific
 * reads -- with the processor's number in its low two bits. So the guest
 * thread pointer is kept in a pthread key of its own, and the code that stands
 * for a guest's `mrc p15, 0, rX, c13, c0, 3` (arm/mg_patch.c) reads the
 * register, clears those two bits and loads the key's word. The same offset is
 * what the entry stubs (mg_ios_asm.S) find the guest thread pointer by.
 */
extern u32 mg_thunk_tsd_off, mg_thunk_tp_reg;
static pthread_key_t g_tp_key;
static volatile i32 g_tp_state;        /* 0 not yet, 1 ready, -1 refused */
static u32 g_tp_opc2 = 3;

/* A word read through the kernel, so that an address that is not mapped gives 0 rather than a fault. */
static uintptr_t word_at(const void *p)
{
    uintptr_t v = 0;
    vm_size_t got = 0;
    if (vm_read_overwrite(mach_task_self(), (vm_address_t)p, sizeof(v), (vm_address_t)&v, &got) != KERN_SUCCESS || got != sizeof(v)) return 0;
    return v;
}

/* The TSD base as one of the two user thread registers holds it: opc2 3 is TPIDRURO, 2 TPIDRURW. */
static void **tsd_base(u32 opc2)
{
    uintptr_t v;
    if (opc2 == 2) __asm__ volatile("mrc p15, 0, %0, c13, c0, 2" : "=r"(v));
    else __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(v));
    return (void **)(v & ~(uintptr_t)3);
}

static bool tp_ready(void)
{
    if (g_tp_state) return g_tp_state > 0;
    if (pthread_key_create(&g_tp_key, NULL) != 0) {
        g_tp_state = -1;
        return false;
    }
    {
        /*
         * The key's word must be where pthread_getspecific finds it: checked, not assumed. TPIDRURO is where every iOS this
         * was written against keeps the TSD base; TPIDRURW is tried too, in case one does not. Neither: the guest's thread
         * pointer reads are not redirected, and the entry stubs pass every call on as it is (mg_thunk_tsd_off stays 0).
         */
        static int probe;
        void **ro = tsd_base(3), **rw = tsd_base(2);
        bool fits = (u32)g_tp_key * sizeof(void *) < 4096;
        pthread_setspecific(g_tp_key, &probe);
        if (fits && ro && word_at(&ro[g_tp_key]) == (uintptr_t)&probe) g_tp_opc2 = 3;
        else if (fits && rw && word_at(&rw[g_tp_key]) == (uintptr_t)&probe) g_tp_opc2 = 2;
        else fits = false;
        pthread_setspecific(g_tp_key, NULL);
        if (!fits) {
            mg_err("host: the guest thread pointer's slot (key %u) is at neither register's TSD base + %u (TPIDRURO %p, TPIDRURW %p): its reads cannot be redirected",
                   (unsigned)g_tp_key, (unsigned)g_tp_key * 4u, (void *)ro, (void *)rw);
            g_tp_state = -1;
            return false;
        }
        mg_info("host: the guest thread pointer is pthread key %u, read through %s + 0x%x", (unsigned)g_tp_key, g_tp_opc2 == 3 ? "TPIDRURO" : "TPIDRURW",
                (unsigned)g_tp_key * 4u);
    }
    mg_thunk_tp_reg = g_tp_opc2;
    __sync_synchronize();
    mg_thunk_tsd_off = (u32)g_tp_key * (u32)sizeof(void *);
    __sync_synchronize();
    g_tp_state = 1;
    return true;
}

void mg_guest_tp_set(void *tp)
{
    if (tp_ready()) pthread_setspecific(g_tp_key, tp);
}

void *mg_guest_tp_get(void) { return tp_ready() ? pthread_getspecific(g_tp_key) : NULL; }

bool mg_guest_tp_where(u32 *opc2, u32 *offset)
{
    if (!tp_ready()) return false;
    *opc2 = g_tp_opc2;
    *offset = (u32)g_tp_key * (u32)sizeof(void *);
    return true;
}

/* ------------------------------------------------ entries for guest code */

extern void *mg_thunk_table[];
extern const u8 mg_thunk_stubs[], mg_thunk_stubs_end[];
#define THUNKS 8192u
#define THUNK_HASH 16384u

static mg_lock g_thunk_lock = MG_LOCK_INIT;
static u32 g_nthunks;
static struct { void *fn; u32 index; } g_thunk_hash[THUNK_HASH];

/* Whether an address is in the code (a __text section) of a Mach-O image: a function of the program's or of iOS's. */
static bool is_host_code(const void *p)
{
    Dl_info info;
    const struct mach_header *h;
    const struct load_command *lc;
    uintptr_t at = (uintptr_t)p & ~(uintptr_t)1, slide = 0;
    u32 i, j;
    bool have_slide = false;
    if (!dladdr((const void *)at, &info) || !info.dli_fbase) return false;
    h = (const struct mach_header *)info.dli_fbase;
    if (h->magic != MH_MAGIC) return false;
    lc = (const struct load_command *)(h + 1);
    for (i = 0; i < h->ncmds; i++, lc = (const struct load_command *)((const u8 *)lc + lc->cmdsize)) {
        const struct segment_command *seg;
        const struct section *sect;
        if (lc->cmd != LC_SEGMENT) continue;
        seg = (const struct segment_command *)lc;
        if (!strcmp(seg->segname, "__TEXT")) {
            slide = (uintptr_t)h - seg->vmaddr;
            have_slide = true;
        }
        if (!have_slide) continue;
        sect = (const struct section *)(seg + 1);
        for (j = 0; j < seg->nsects; j++, sect++) {
            uintptr_t lo = sect->addr + slide;
            if (at < lo || at >= lo + sect->size) continue;
            return !strcmp(sect->sectname, "__text") && !strcmp(sect->segname, "__TEXT");
        }
    }
    return false;
}

static void *entry_of(void *fn);

void *mg_host_entry(void *fn)
{
    if (!fn || !is_host_code(fn)) return fn;
    return entry_of(fn);
}

void *mg_host_entry_made(void *fn) { return fn ? entry_of(fn) : fn; }

static void *entry_of(void *fn)
{
    u32 slot, index;
    /* One of the stubs already: as it is. */
    if ((const u8 *)((uintptr_t)fn & ~(uintptr_t)1) >= mg_thunk_stubs && (const u8 *)((uintptr_t)fn & ~(uintptr_t)1) < mg_thunk_stubs_end) return fn;
    mg_lock_acquire(&g_thunk_lock);
    slot = (u32)(((uintptr_t)fn >> 1) * 2654435761u) & (THUNK_HASH - 1);
    while (g_thunk_hash[slot].fn && g_thunk_hash[slot].fn != fn) slot = (slot + 1) & (THUNK_HASH - 1);
    if (g_thunk_hash[slot].fn) {
        index = g_thunk_hash[slot].index;
    } else {
        if (g_nthunks >= THUNKS) {
            mg_lock_release(&g_thunk_lock);
            mg_note_once("host: all %u entries for guest code are taken: a host function is given as it is, and Android code that keeps r9 across a call to it may break", THUNKS);
            return fn;
        }
        index = g_nthunks++;
        mg_thunk_table[index] = fn;
        __sync_synchronize();
        g_thunk_hash[slot].fn = fn;
        g_thunk_hash[slot].index = index;
    }
    mg_lock_release(&g_thunk_lock);
    return (void *)((uintptr_t)(mg_thunk_stubs + 8u * index) | 1u);
}

/* The host function an entry stands for, or the address itself. */
void *mg_host_entry_target(void *entry)
{
    uintptr_t at = (uintptr_t)entry & ~(uintptr_t)1;
    if ((const u8 *)at < mg_thunk_stubs || (const u8 *)at >= mg_thunk_stubs_end) return entry;
    return mg_thunk_table[((const u8 *)at - mg_thunk_stubs) / 8u];
}

u32 mg_host_entries_used(void) { return g_nthunks; }

/* (The pairs mg_thunk_common keeps: r9 and the guest's lr, the last pushed just below where the word at tp - 4 points.) */
const void *mg_host_caller(const void *ra)
{
    extern const u8 mg_thunk_return[];
    const u8 *tp;
    const u32 *top;
    if (((uintptr_t)ra & ~(uintptr_t)1) != ((uintptr_t)mg_thunk_return & ~(uintptr_t)1)) return ra;
    tp = (const u8 *)mg_guest_tp_get();
    if (!tp) return ra;
    top = *(const u32 *const *)(tp - 4);
    return top ? (const void *)(uintptr_t)top[-1] : ra;
}

/* (TPIDRURO is iOS's own here, the TSD base: the guest's thread pointer is a key's word read through it.) */
bool mg_guest_tp_native(void) { return false; }
/* (32-bit ARM's code reads its stack guard from a global: it has no slot of the thread's.) */
bool mg_guest_guard_where(u32 *opc2, u32 *offset)
{
    (void)opc2;
    (void)offset;
    return false;
}
void mg_guest_guard_set(mg_addr guard) { (void)guard; }
/* (The patcher's word for a register is x86's alone: mg_patch_x86.c.) */
bool mg_guest_scratch_where(u32 *opc2, u32 *offset)
{
    (void)opc2;
    (void)offset;
    return false;
}

/* ----------------------------------------------------------------- faults */

static mg_fault_handler g_fault_handler;

static void fault_body(void *p)
{
    sig_args *a = (sig_args *)p;
    int sig = a->sig;
    ucontext_t *uc = (ucontext_t *)a->ctx;
    mg_fault f;
    memset(&f, 0, sizeof(f));
    f.kind = sig == SIGILL ? MG_FAULT_ILLEGAL : (sig == SIGSEGV || sig == SIGBUS) ? MG_FAULT_ACCESS : MG_FAULT_OTHER;
    /* A trap (bkpt: a compiler's __builtin_trap) is given the number Windows gives a breakpoint, which the core's report names. */
    f.code = sig == SIGTRAP ? 0x80000003u : (u32)sig;
    f.address = (mg_addr)a->si->si_addr;
    /* r0..r12, sp, lr, pc and cpsr follow each other in iOS's thread state, as the core reads them. */
    f.regs = (mg_addr *)&uc->uc_mcontext->__ss.__r[0];
    f.cpsr = (u32 *)&uc->uc_mcontext->__ss.__cpsr;
    /* The fault status register: bit 11 says the access was a write. */
    f.write = (uc->uc_mcontext->__es.__fsr & (1u << 11)) != 0;
    /*
     * An instruction fetch: at the pc, or -- a 32-bit Thumb instruction across the end of a page, its second halfword on the
     * next -- at that page's first byte, the pc 2 bytes before it (mg_host_posix.c says what an app did with it).
     */
    {
        u32 pc = (u32)uc->uc_mcontext->__ss.__pc & ~1u;
        f.exec = (sig == SIGSEGV || sig == SIGBUS) &&
                 (f.address == pc || ((uc->uc_mcontext->__ss.__cpsr & 0x20) && f.address == pc + 2 && !(f.address & 0xFFF)));
    }
    if (g_fault_handler && g_fault_handler(&f)) return;
    /* Not ours: die the way the signal would have, so that iOS's crash report says where. */
    signal(sig, SIG_DFL);
    raise(sig);
}

static void on_signal(int sig, siginfo_t *si, void *ctx)
{
    sig_args a = { sig, si, ctx };
    mg_call_signal((void *)fault_body, &a);
}

void mg_fault_resume_at(mg_fault *f, mg_addr target)
{
    if (!f->regs) return;
#if defined(__arm__)
    f->regs[15] = (u32)(target & ~(mg_addr)1);
    if (f->cpsr) *f->cpsr = (target & 1) ? (*f->cpsr | 0x20u) : (*f->cpsr & ~0x20u);
#else
    f->regs[MG_REG_PC] = target;
#endif
}

void mg_fault_set_handler(mg_fault_handler h)
{
    struct sigaction sa;
    g_fault_handler = h;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_signal;
    /* ONSTACK: on the thread's stack for faults where it has one (mg_thread_whole_stack), this thread's from now on. */
    sa.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    fault_stack_take();
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    /* And a trap, which Android code ends with on purpose: reported where it was before the process goes. */
    sigaction(SIGTRAP, &sa, NULL);
}

/* ------------------------------------------------------------------- time */

static mach_timebase_info_data_t g_timebase;

u64 mg_time_ticks(void) { return mach_absolute_time(); }

u64 mg_ticks_ns(u64 ticks)
{
    if (!g_timebase.denom) mach_timebase_info(&g_timebase);
    if (g_timebase.numer == g_timebase.denom) return ticks;
    /* Split so that the product cannot overflow for any span a process lives. */
    return ticks / g_timebase.denom * g_timebase.numer + ticks % g_timebase.denom * g_timebase.numer / g_timebase.denom;
}

u64 mg_time_monotonic_ns(void) { return mg_ticks_ns(mach_absolute_time()); }

u64 mg_time_realtime_ns(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (u64)tv.tv_sec * 1000000000ull + (u64)tv.tv_usec * 1000ull;
}

i32 mg_time_utc_offset(i64 unix_seconds, bool *dst)
{
    time_t t = (time_t)unix_seconds;
    struct tm tm;
    localtime_r(&t, &tm);
    if (dst) *dst = tm.tm_isdst > 0;
    return (i32)tm.tm_gmtoff;
}

/* ------------------------------------------------------------------ files */

/* (`locks`: the handle has ranges in the table of locks (mg_file_lock); `dev`/`ino` its file's, once it has.) */
struct mg_file {
    int fd;
    bool locks;
    u32 dev;
    u64 ino;
};

void *mg_file_map(mg_file *f, u64 offset, size_t size, void **base, size_t *mapped)
{
    u64 aligned = offset & ~(u64)(MG_PAGE - 1);
    size_t delta = (size_t)(offset - aligned);
    void *v;
    if (!f || !size) return NULL;
    v = mm(NULL, size + delta, PROT_READ, MAP_SHARED, f->fd, aligned);
    if (v == MAP_FAILED) return NULL;
    views_count(size + delta, 1);
    *base = v;
    *mapped = size + delta;
    return (u8 *)v + delta;
}

void *mg_file_map_cow(mg_file *f, u64 offset, size_t size, void **base, size_t *mapped)
{
    u64 aligned = offset & ~(u64)(MG_PAGE - 1);
    size_t delta = (size_t)(offset - aligned);
    void *v;
    if (!f || !size) return NULL;
    v = mm(NULL, size + delta, PROT_READ, MAP_PRIVATE, f->fd, aligned);
    if (v == MAP_FAILED) return NULL;
    views_count(size + delta, 1);
    *base = v;
    *mapped = size + delta;
    return (u8 *)v + delta;
}

void *mg_file_map_shared(mg_file *f, u64 offset, size_t size, void **base, size_t *mapped)
{
    u64 aligned = offset & ~(u64)(MG_PAGE - 1);
    size_t delta = (size_t)(offset - aligned);
    void *v;
    if (!f || !size) return NULL;
    v = mm(NULL, size + delta, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd, aligned);
    if (v == MAP_FAILED) return NULL;
    views_count(size + delta, 1);
    *base = v;
    *mapped = size + delta;
    return (u8 *)v + delta;
}

/* (The whole range reserved, the two views put in it, and the stretch between them given back: nothing else can come between.) */
void *mg_file_map_holed(mg_file *f, u64 offset, size_t size, size_t *hole_lo, size_t *hole_hi, void *bases[2], size_t sizes[2])
{
    const size_t page = (size_t)sysconf(_SC_PAGESIZE);
    const u64 aligned = offset & ~(u64)(page - 1);
    const size_t delta = (size_t)(offset - aligned), whole = size + delta;
    size_t head, tail_at;
    u8 *r;
    if (!f || !size || *hole_lo >= *hole_hi || *hole_hi >= size) return NULL;
    head = (delta + *hole_lo + page - 1) & ~(page - 1);
    tail_at = (delta + *hole_hi) & ~(page - 1);
    if (tail_at <= head || tail_at >= whole) return NULL;
    r = (u8 *)mm(NULL, whole, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (r == (u8 *)MAP_FAILED) return NULL;
    if (mm(r, head, PROT_READ, MAP_SHARED | MAP_FIXED, f->fd, aligned) == MAP_FAILED
        || mm(r + tail_at, whole - tail_at, PROT_READ, MAP_SHARED | MAP_FIXED, f->fd, aligned + tail_at) == MAP_FAILED) {
        munmap(r, whole);
        return NULL;
    }
    munmap(r + head, tail_at - head);
    views_count(head, 1);
    views_count(whole - tail_at, 1);
    bases[0] = r;
    sizes[0] = head;
    bases[1] = r + tail_at;
    sizes[1] = whole - tail_at;
    *hole_lo = head - delta;
    *hole_hi = tail_at - delta;
    return r + delta;
}

/* (iOS's views of a file fault in cheaply: what is read whole is viewed, as on Linux.) */
void *mg_file_read_view(mg_file *f, u64 offset, size_t size, void **base, size_t *mapped) { return mg_file_map(f, offset, size, base, mapped); }
void *mg_file_read_view_holed(mg_file *f, u64 offset, size_t size, size_t *hole_lo, size_t *hole_hi, void *bases[2], size_t sizes[2])
{
    return mg_file_map_holed(f, offset, size, hole_lo, hole_hi, bases, sizes);
}

/*
 * No view of a file to be run here: iOS checks a file's executable pages against a code signature as they are touched, and
 * the JIT's cache files have none (a jailbreak lets anonymous memory be written and run, not that). The JIT's cache is
 * read into memory instead (dvm/mg_dvm_jit_cache.c), as where a host refuses the view.
 */
void *mg_file_map_code(const char *path, size_t *size)
{
    (void)path;
    (void)size;
    return NULL;
}

static int err_of(int e)
{
    switch (e) {
    case 0: return MG_E_OK;
    case ENOENT: return MG_E_NOENT;
    case EACCES: case EPERM: case EROFS: return MG_E_ACCESS;
    case EEXIST: return MG_E_EXIST;
    case ENOTDIR: return MG_E_NOTDIR;
    case EISDIR: return MG_E_ISDIR;
    case ENOSPC: return MG_E_NOSPC;
    case EINVAL: return MG_E_INVAL;
    case ENOTEMPTY: return MG_E_NOTEMPTY;
    case EBUSY: return MG_E_BUSY;
    case EXDEV: return MG_E_XDEV;
    default: return MG_E_IO;
    }
}
#define SET_ERR() do { if (err) *err = err_of(errno); } while (0)

static int foreign_fd(const char *path, int flags, int kind, int *err)
{
    void *h = mg_foreign_open(path, flags, kind, err);
    return h ? (int)(intptr_t)h - 1 : -1;
}

bool mg_file_by_handle(const char *path, void *(*open)(void *user), void *user)
{
    (void)path; (void)open; (void)user;
    return false;
}

mg_file *mg_file_open(const char *path, int flags, int *err)
{
    int o = 0, fd;
    mg_file *f;
    if (mg_path_is_foreign(path)) {
        fd = foreign_fd(path, flags, MG_FOREIGN_FILE, err);
        if (fd < 0) return NULL;
    } else {
        if ((flags & MG_O_READ) && (flags & MG_O_WRITE)) o = O_RDWR;
        else if (flags & MG_O_WRITE) o = O_WRONLY;
        else o = O_RDONLY;
        if (flags & MG_O_CREATE) o |= O_CREAT;
        if (flags & MG_O_TRUNC) o |= O_TRUNC;
        if (flags & MG_O_APPEND) o |= O_APPEND;
        if (flags & MG_O_EXCL) o |= O_EXCL;
        fd = open(path, o | O_CLOEXEC, 0666);
        if (fd < 0) { SET_ERR(); return NULL; }
    }
    {
        mg_sys_stat st;
        if (mg_sys_fstat(fd, &st) == 0 && (st.mode & S_IFMT_) == S_IFDIR_) {
            close(fd);
            if (err) *err = MG_E_ISDIR;
            return NULL;
        }
    }
    f = (mg_file *)mg_alloc(sizeof(*f));
    f->fd = fd;
    if (err) *err = MG_E_OK;
    return f;
}

static void ranges_closing(mg_file *f);

void mg_file_close(mg_file *f)
{
    if (!f) return;
    ranges_closing(f);
    free(f);
}

i64 mg_file_read(mg_file *f, void *buf, size_t n, int *err)
{
    ssize_t r;
    BEFORE_SYSTEM_WRITE(buf, n);
    do r = read(f->fd, buf, n); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_write(mg_file *f, const void *buf, size_t n, int *err)
{
    ssize_t r;
    BEFORE_SYSTEM_READ(buf, n);
    do r = write(f->fd, buf, n); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_pread(mg_file *f, void *buf, size_t n, u64 offset, int *err)
{
    i32 r;
    BEFORE_SYSTEM_WRITE(buf, n);
    do r = mg_sys_pread(f->fd, buf, (u32)n, (u32)offset, (u32)(offset >> 32)); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_pwrite(mg_file *f, const void *buf, size_t n, u64 offset, int *err)
{
    i32 r;
    BEFORE_SYSTEM_READ(buf, n);
    do r = mg_sys_pwrite(f->fd, buf, (u32)n, (u32)offset, (u32)(offset >> 32)); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_seek(mg_file *f, i64 offset, int whence, int *err)
{
    i64 r = mg_sys_lseek(f->fd, (u32)offset, (u32)((u64)offset >> 32), whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : SEEK_END);
    if (r < 0) SET_ERR();
    return r;
}

bool mg_file_truncate(mg_file *f, u64 size, int *err)
{
    if (mg_sys_ftruncate(f->fd, (u32)size, (u32)(size >> 32)) != 0) { SET_ERR(); return false; }
    return true;
}

bool mg_file_sync(mg_file *f) { return fsync(f->fd) == 0; }

/*
 * Locks of a range of a file, each a handle's own, as Linux's locks of an open file description are (F_OFD_SETLK) and
 * Windows' of a handle: one handle's lock binds every other handle, in this process too -- SQLite's connections to one
 * database, Google Play services' among them, each with its own handle. Darwin has only the per-process kind (F_SETLK),
 * which binds other processes alone, merges this process's locks of all its handles, and lets every one of them go when
 * any descriptor of the file is closed. So the handles' locks are kept here (g_ranges), and the process holds, through
 * F_SETLK, the union of them for the other processes: a range let go by one handle is taken again for the others that
 * still hold it, as are all of a file's once one of its descriptors is closed. A struct flock is laid out alike in both
 * calling conventions (its 64-bit members at 0 and 8).
 */
typedef struct file_range {
    struct file_range *next;
    const mg_file *owner;
    u32 dev;
    u64 ino;
    u64 start, end; /* [start, end); end UINT64_MAX: to the end of the file, whatever it grows to */
    bool exclusive;
} file_range;

static file_range *g_ranges;
static mg_lock g_ranges_lock = MG_LOCK_INIT;

/* F_SETLK or F_GETLK of [start, end): 0, or -1 with errno. */
static int process_lock(int fd, int cmd, short type, u64 start, u64 end, struct flock *out)
{
    struct flock l;
    memset(&l, 0, sizeof(l));
    l.l_type = type;
    l.l_whence = SEEK_SET;
    l.l_start = (off_t)start;
    l.l_len = end == UINT64_MAX ? 0 : (off_t)(end - start);
    if (fcntl(fd, cmd, &l) != 0) return -1;
    if (out) *out = l;
    return 0;
}

static bool file_identity(mg_file *f)
{
    mg_sys_stat st;
    if (f->locks) return true;
    if (mg_sys_fstat(f->fd, &st) != 0) return false;
    f->dev = st.dev;
    f->ino = st.ino;
    f->locks = true;
    return true;
}

static bool same_file(const file_range *r, const mg_file *f) { return r->dev == f->dev && r->ino == f->ino; }

/* Another handle's range of f's file over [start, end), exclusive or meeting `exclusive`: the first, or NULL. */
static file_range *range_conflict(const mg_file *f, u64 start, u64 end, bool exclusive)
{
    file_range *r;
    for (r = g_ranges; r; r = r->next)
        if (r->owner != f && same_file(r, f) && r->start < end && start < r->end && (exclusive || r->exclusive)) return r;
    return NULL;
}

/* f's own ranges of [start, end) taken out of the table (parts outside it kept). */
static void ranges_cut(const mg_file *f, u64 start, u64 end)
{
    file_range **at = &g_ranges, *r;
    while ((r = *at) != NULL) {
        if (r->owner != f || r->end <= start || end <= r->start) {
            at = &r->next;
            continue;
        }
        if (r->start < start && end < r->end) {
            /* The cut is inside it: the part after the cut a range of its own. */
            file_range *after = (file_range *)mg_alloc(sizeof(*after));
            *after = *r;
            after->start = end;
            r->end = start;
            after->next = r->next;
            r->next = after;
            at = &after->next;
        } else if (r->start < start) {
            r->end = start;
            at = &r->next;
        } else if (end < r->end) {
            r->start = end;
            at = &r->next;
        } else {
            *at = r->next;
            free(r);
        }
    }
}

/* The other handles' ranges of [start, end) of f's file taken again by the process, after the process let them go. */
static void ranges_retake(const mg_file *f, u64 start, u64 end)
{
    file_range *r;
    for (r = g_ranges; r; r = r->next) {
        u64 s0, e0;
        if (!same_file(r, f) || r->owner == f || r->end <= start || end <= r->start) continue;
        s0 = r->start > start ? r->start : start;
        e0 = r->end < end ? r->end : end;
        if (process_lock(r->owner->fd, F_SETLK, r->exclusive ? F_WRLCK : F_RDLCK, s0, e0, NULL) != 0)
            mg_warn("files: a lock of another handle of the file could not be taken again (errno %d): another process has it", errno);
    }
}

bool mg_file_lock(mg_file *f, u64 offset, u64 length, bool exclusive, int *err)
{
    u64 end = length ? offset + length : UINT64_MAX;
    bool ok;
    if (!file_identity(f)) {
        if (err) *err = MG_E_IO;
        return false;
    }
    mg_lock_acquire(&g_ranges_lock);
    if (range_conflict(f, offset, end, exclusive)) {
        mg_lock_release(&g_ranges_lock);
        if (err) *err = MG_E_BUSY;
        return false;
    }
    ok = process_lock(f->fd, F_SETLK, exclusive ? F_WRLCK : F_RDLCK, offset, end, NULL) == 0;
    /* (A file system without locks: as if granted, here and for the other handles.) */
    if (!ok && (errno == ENOLCK || errno == EOPNOTSUPP || errno == EINVAL)) ok = true;
    else if (!ok) {
        int e = errno;
        mg_lock_release(&g_ranges_lock);
        if (err) *err = e == EAGAIN || e == EACCES ? MG_E_BUSY : e == EBADF ? MG_E_ACCESS : MG_E_IO;
        return false;
    }
    {
        /* The handle's lock of the range is this one now, whatever it had of it. */
        file_range *r = (file_range *)mg_alloc(sizeof(*r));
        ranges_cut(f, offset, end);
        r->owner = f;
        r->dev = f->dev;
        r->ino = f->ino;
        r->start = offset;
        r->end = end;
        r->exclusive = exclusive;
        r->next = g_ranges;
        g_ranges = r;
    }
    mg_lock_release(&g_ranges_lock);
    return true;
}

void mg_file_unlock(mg_file *f, u64 offset, u64 length)
{
    u64 end = length ? offset + length : UINT64_MAX;
    if (!f->locks) {
        /* (A handle that never locked: nothing of its own to let go.) */
        return;
    }
    mg_lock_acquire(&g_ranges_lock);
    ranges_cut(f, offset, end);
    process_lock(f->fd, F_SETLK, F_UNLCK, offset, end, NULL);
    ranges_retake(f, offset, end);
    mg_lock_release(&g_ranges_lock);
}

bool mg_file_locked_elsewhere(mg_file *f, u64 offset, u64 length)
{
    u64 end = length ? offset + length : UINT64_MAX;
    struct flock l;
    bool here;
    if (!file_identity(f)) return false;
    mg_lock_acquire(&g_ranges_lock);
    here = range_conflict(f, offset, end, true) != NULL;
    mg_lock_release(&g_ranges_lock);
    if (here) return true;
    /* (F_GETLK says another process's lock: never this one's.) */
    if (process_lock(f->fd, F_GETLK, F_WRLCK, offset, end, &l) != 0) return false;
    return l.l_type != F_UNLCK;
}

/* A channel's file between two processes (mg_host.h): none on Darwin, whose locks are the process's (no OFD kind). */
mg_xfile *mg_xfile_open(const char *path, u64 size, int *err)
{
    (void)path;
    (void)size;
    if (err) *err = MG_E_INVAL;
    return NULL;
}
void mg_xfile_close(mg_xfile *f) { (void)f; }
bool mg_xfile_take(mg_xfile *f, u64 at, u32 timeout_ms) { (void)f; (void)at; (void)timeout_ms; return false; }
void mg_xfile_give(mg_xfile *f, u64 at) { (void)f; (void)at; }
void *mg_xfile_map(mg_xfile *f, size_t size) { (void)f; (void)size; return NULL; }
void mg_xfile_unmap(void *at, size_t size) { (void)at; (void)size; }

u32 mg_process_self_id(void) { return (u32)getpid(); }

/* A handle closed: its ranges gone, and the other handles' of the file taken again (the close let all of them go). */
static void ranges_closing(mg_file *f)
{
    bool others = false;
    file_range *r;
    /* (Under the table's lock, so that no other handle's lock is taken between the look and the close.) */
    mg_lock_acquire(&g_ranges_lock);
    if (!g_ranges) {
        close(f->fd);
        mg_lock_release(&g_ranges_lock);
        return;
    }
    if (!f->locks) {
        mg_sys_stat st;
        if (mg_sys_fstat(f->fd, &st) == 0) {
            f->dev = st.dev;
            f->ino = st.ino;
            f->locks = true;
        }
    }
    if (f->locks) {
        ranges_cut(f, 0, UINT64_MAX);
        for (r = g_ranges; r && !others; r = r->next) others = same_file(r, f);
    }
    close(f->fd);
    if (others) ranges_retake(f, 0, UINT64_MAX);
    mg_lock_release(&g_ranges_lock);
}

static void fill_stat(const mg_sys_stat *s, mg_stat *st)
{
    st->is_dir = (s->mode & S_IFMT_) == S_IFDIR_;
    st->read_only = !st->is_dir && !(s->mode & 0200);
    st->size = s->size;
    st->mtime_ns = s->mtime_ns;
    st->atime_ns = s->atime_ns;
    st->ctime_ns = s->ctime_ns;
    st->id = s->ino;
}

bool mg_file_stat(mg_file *f, mg_stat *st)
{
    mg_sys_stat s;
    if (mg_sys_fstat(f->fd, &s) != 0) return false;
    fill_stat(&s, st);
    return true;
}

bool mg_path_stat(const char *path, mg_stat *st, int *err)
{
    mg_sys_stat s;
    if (mg_path_is_foreign(path)) {
        int fd = foreign_fd(path, MG_O_READ, MG_FOREIGN_ANY, err), r;
        if (fd < 0) return false;
        r = mg_sys_fstat(fd, &s);
        if (r != 0) SET_ERR();
        close(fd);
        if (r != 0) return false;
    } else if (mg_sys_path_stat(path, &s, 1) != 0) {
        SET_ERR();
        return false;
    }
    fill_stat(&s, st);
    return true;
}

/*
 * iOS before 11 has neither utimensat nor futimens, nor UTIME_OMIT: utimes and futimes, to the microsecond, and a time to be
 * kept read and written back as it is. (A struct timeval is two 32-bit words here: alike in both conventions.)
 */
bool mg_path_set_times(const char *path, i64 atime_ns, i64 mtime_ns, int *err)
{
    struct timeval tv[2];
    i64 t[2] = { atime_ns, mtime_ns };
    bool foreign = mg_path_is_foreign(path);
    int i, r, fd = -1;
    if (foreign) {
        fd = foreign_fd(path, MG_O_WRITE, MG_FOREIGN_FILE, err);
        if (fd < 0) {
            if (err && *err == MG_E_ISDIR) {
                *err = 0;
                return true;
            }
            return false;
        }
    }
    if (t[0] == MG_TIME_KEEP || t[1] == MG_TIME_KEEP) {
        mg_sys_stat now;
        if ((foreign ? mg_sys_fstat(fd, &now) : mg_sys_path_stat(path, &now, 1)) != 0) {
            SET_ERR();
            if (fd >= 0) close(fd);
            return false;
        }
        if (t[0] == MG_TIME_KEEP) t[0] = now.atime_ns;
        if (t[1] == MG_TIME_KEEP) t[1] = now.mtime_ns;
    }
    for (i = 0; i < 2; i++) {
        i64 sec = t[i] / 1000000000ll, ns = t[i] % 1000000000ll;
        if (ns < 0) {
            ns += 1000000000ll;
            sec--;
        }
        tv[i].tv_sec = (time_t)sec;
        tv[i].tv_usec = (suseconds_t)(ns / 1000);
    }
    r = foreign ? futimes(fd, tv) : utimes(path, tv);
    if (r != 0) SET_ERR();
    if (fd >= 0) close(fd);
    return r == 0;
}

bool mg_path_mkdir(const char *path, int *err)
{
    if (mg_path_is_foreign(path)) return mg_foreign_mkdir(path, err);
    if (mkdir(path, 0777) != 0) { SET_ERR(); return false; }
    return true;
}

bool mg_path_remove(const char *path, int *err)
{
    if (mg_path_is_foreign(path)) return mg_foreign_remove(path, false, err);
    if (unlink(path) != 0) {
        /* A directory: Linux says EISDIR, Darwin EPERM, which would read as "not allowed". */
        mg_sys_stat s;
        int e = errno;
        if (e == EPERM && mg_sys_path_stat(path, &s, 0) == 0 && (s.mode & S_IFMT_) == S_IFDIR_) e = EISDIR;
        if (err) *err = err_of(e);
        return false;
    }
    return true;
}

/* (unlink takes a name away at once here, whoever has the file open.) */
void mg_path_add_trash(const char *dir) { (void)dir; }

bool mg_path_rmdir(const char *path, int *err)
{
    if (mg_path_is_foreign(path)) return mg_foreign_remove(path, true, err);
    if (rmdir(path) != 0) { SET_ERR(); return false; }
    return true;
}

bool mg_path_rename(const char *from, const char *to, int *err)
{
    if (mg_path_is_foreign(from) || mg_path_is_foreign(to)) return mg_foreign_rename(from, to, err);
    if (rename(from, to) != 0) { SET_ERR(); return false; }
    return true;
}

/* chmod's write bits as the owner's write bit (the other bits as they were). A foreign file keeps whatever its owner gives it. */
bool mg_path_set_writable(const char *path, bool writable, int *err)
{
    mg_sys_stat s;
    if (mg_path_is_foreign(path)) return true;
    if (mg_sys_path_stat(path, &s, 1) != 0) { SET_ERR(); return false; }
    if ((s.mode & S_IFMT_) == S_IFDIR_) return true;
    if (chmod(path, writable ? (mode_t)((s.mode & 07777) | 0200) : (mode_t)((s.mode & 07777) & ~0222u)) != 0) {
        SET_ERR();
        return false;
    }
    return true;
}

bool mg_path_list(const char *path, mg_dir_cb cb, void *user, int *err)
{
    void *d;
    int fd = -1, e = 0, type, r;
    char name[1024];
    bool foreign = mg_path_is_foreign(path);
    if (foreign) {
        /* A foreign directory is read through the descriptor its owner hands over, which the listing then owns. */
        fd = foreign_fd(path, MG_O_READ, MG_FOREIGN_DIR, err);
        if (fd < 0) return false;
        d = mg_sys_fdopendir(fd, &e);
        if (!d) {
            if (err) *err = err_of(e);
            close(fd);
            return false;
        }
    } else {
        d = mg_sys_opendir(path, &e);
        if (!d) {
            if (err) *err = err_of(e);
            return false;
        }
    }
    while ((r = mg_sys_readdir(d, name, sizeof(name), &type)) > 0) {
        bool is_dir;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        is_dir = type == DT_DIR;
        if ((type == DT_UNKNOWN || type == DT_LNK) && !foreign) {
            /* (iOS 6 has no fstatat: asked by the whole path.) */
            char *full = (char *)mg_alloc(strlen(path) + strlen(name) + 2);
            mg_sys_stat s;
            sprintf(full, "%s/%s", path, name);
            is_dir = mg_sys_path_stat(full, &s, 1) == 0 && (s.mode & S_IFMT_) == S_IFDIR_;
            free(full);
        }
        if (foreign) {
            char *copy = mg_strdup(name);
            mg_name_from_host(copy);
            cb(copy, is_dir, user);
            free(copy);
            continue;
        }
        cb(name, is_dir, user);
    }
    mg_sys_closedir(d);
    return true;
}

/*
 * (iOS 6 has no fstatat, and its struct stat is not the core's to read: mg_darwin_sys.c. A foreign folder is opened once,
 * through its owner, and Darwin says the folder's own path of the descriptor (F_GETPATH): the names and each entry's stat
 * by it, with no other call to the owner. An entry gone between the two is left out.)
 */
typedef struct list_stat_ctx {
    const char *path;
    bool foreign;
    mg_dir_stat_cb cb;
    void *user;
} list_stat_ctx;

static void list_stat_one(const char *name, bool is_dir, void *user)
{
    list_stat_ctx *c = (list_stat_ctx *)user;
    char *full = mg_sprintf("%s/%s", c->path, name);
    mg_sys_stat s;
    mg_stat st;
    (void)is_dir;
    if (full && mg_sys_path_stat(full, &s, 1) == 0) {
        memset(&st, 0, sizeof(st));
        fill_stat(&s, &st);
        if (st.is_dir) st.size = 0;
        if (c->foreign) {
            char *copy = mg_strdup(name);
            mg_name_from_host(copy);
            c->cb(copy, &st, c->user);
            free(copy);
        } else {
            c->cb(name, &st, c->user);
        }
    }
    free(full);
}

bool mg_path_list_stat(const char *path, mg_dir_stat_cb cb, void *user, int *err)
{
    list_stat_ctx c = { path, false, cb, user };
    char real[1024];
    mg_sys_stat s;
    mg_stat st;
    if (mg_path_is_foreign(path)) {
        int fd = foreign_fd(path, MG_O_READ, MG_FOREIGN_DIR, err);
        if (fd < 0) return false;
        if (fcntl(fd, F_GETPATH, real) != 0) {
            SET_ERR();
            close(fd);
            return false;
        }
        close(fd);
        c.path = real;
        c.foreign = true;
    }
    if (mg_sys_path_stat(c.path, &s, 1) != 0) {
        SET_ERR();
        return false;
    }
    if ((s.mode & S_IFMT_) != S_IFDIR_) {
        if (err) *err = MG_E_NOTDIR;
        return false;
    }
    /* The folder itself first. */
    memset(&st, 0, sizeof(st));
    fill_stat(&s, &st);
    st.size = 0;
    if (!st.id) st.id = 1;
    cb(".", &st, user);
    /* The names as the plain path's, without the owner (c.path is the host's own path now). */
    return mg_path_list(c.path, list_stat_one, &c, err);
}

bool mg_map_open(mg_map *m, const char *path)
{
    mg_sys_stat s;
    int fd = mg_path_is_foreign(path) ? foreign_fd(path, MG_O_READ, MG_FOREIGN_FILE, NULL) : open(path, O_RDONLY | O_CLOEXEC);
    void *p;
    memset(m, 0, sizeof(*m));
    if (fd < 0) return false;
    if (mg_sys_fstat(fd, &s) != 0 || !s.size) { close(fd); return false; }
    p = mm(NULL, (size_t)s.size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (p == MAP_FAILED) return false;
    m->data = (const u8 *)p;
    m->size = s.size;
    return true;
}

bool mg_path_space(const char *path, u64 *total, u64 *available)
{
    if (mg_path_is_foreign(path)) return false;
    return mg_sys_space(path, total, available) == 0;
}

void mg_map_close(mg_map *m)
{
    if (m->data) munmap((void *)m->data, (size_t)m->size);
    memset(m, 0, sizeof(*m));
}

/* ---------------------------------------------------------------- sockets
 *
 * Non-blocking BSD sockets. One thread of the host's waits on all of them at
 * once, edge-triggered (kqueue with EV_CLEAR): every change of any socket's
 * state wakes it, and it tells whoever mg_sock_set_notify named. What holds
 * at a given moment is poll()'s answer with no wait.
 */
struct mg_sock {
    int fd;
    int family, type;
    /* A connection's error, once mg_sock_ready has read it (SO_ERROR, which reading clears), until mg_sock_error says it. */
    volatile i32 pending;
    /*
     * A ping socket (SOCK_DGRAM with IPPROTO_ICMP), whose behaviour is Linux's here: the kernel there gives each one an
     * identifier, its "port", writes it and the checksum into every echo request sent, refuses anything else, and hands
     * back the ICMP message alone. Darwin's does none of it: `ping_id` stands for the port, and send and receive do the rest.
     */
    bool ping;
    u16 ping_id;
    /* SO_REUSEADDR and SO_REUSEPORT as the app set them, for a datagram socket's SO_REUSEPORT of Darwin's (mg_sock_set). */
    bool reuse_addr, reuse_port;
};

static int g_watch_fd = -1;
static pthread_once_t g_watch_once = PTHREAD_ONCE_INIT;
static void (*volatile g_sock_notify)(void);
void mg_sock_set_notify(void (*changed)(void)) { g_sock_notify = changed; }

static void watch_body(void *arg)
{
    struct kevent ev[32];
    sigset_t all;
    (void)arg;
    /* (The signals the layer sends are for the app's threads.) */
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, NULL);
    for (;;) {
        int n = kevent(g_watch_fd, NULL, 0, ev, 32, NULL);
        if (n < 0 && errno != EINTR) {
            mg_err("host: the wait on the sockets failed (errno %d): nobody waiting on a socket is told of a change any more", errno);
            return;
        }
        if (n > 0 && g_sock_notify) g_sock_notify();
    }
}

static void *watch_main(void *arg)
{
    mg_call_aligned((void *)watch_body, arg);
    return NULL;
}

static void watch_start(void)
{
    pthread_t t;
    pthread_attr_t a;
    g_watch_fd = kqueue();
    if (g_watch_fd < 0) {
        mg_err("host: kqueue failed (errno %d): nobody waiting on a socket is told of a change", errno);
        return;
    }
    fcntl(g_watch_fd, F_SETFD, FD_CLOEXEC);
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, watch_main, NULL) != 0) mg_err("host: the thread that waits on the sockets could not be started");
    pthread_attr_destroy(&a);
}

static int net_err(int e)
{
    switch (e) {
    case 0: return MG_NE_OK;
    case EAGAIN: return MG_NE_AGAIN;
    case EINPROGRESS: return MG_NE_INPROGRESS;
    case EALREADY: return MG_NE_ALREADY;
    case EISCONN: return MG_NE_ISCONN;
    case ENOTCONN: return MG_NE_NOTCONN;
    case ECONNREFUSED: return MG_NE_CONNREFUSED;
    case ECONNRESET: return MG_NE_CONNRESET;
    case ECONNABORTED: return MG_NE_CONNABORTED;
    case ETIMEDOUT: return MG_NE_TIMEDOUT;
    case ENETUNREACH: return MG_NE_NETUNREACH;
    case EHOSTUNREACH: case EHOSTDOWN: return MG_NE_HOSTUNREACH;
    case ENETDOWN: return MG_NE_NETDOWN;
    case ENETRESET: return MG_NE_NETRESET;
    case EADDRINUSE: return MG_NE_ADDRINUSE;
    case EADDRNOTAVAIL: return MG_NE_ADDRNOTAVAIL;
    case EAFNOSUPPORT: case EPFNOSUPPORT: return MG_NE_AFNOSUPPORT;
    case EPROTONOSUPPORT: case EPROTOTYPE: return MG_NE_PROTONOSUPPORT;
    case ESOCKTNOSUPPORT: return MG_NE_SOCKTNOSUPPORT;
    case EOPNOTSUPP: return MG_NE_OPNOTSUPP;
    case ENOPROTOOPT: return MG_NE_NOPROTOOPT;
    case EINVAL: return MG_NE_INVAL;
    case EACCES: case EPERM: return MG_NE_ACCES;
    case EMSGSIZE: return MG_NE_MSGSIZE;
    case ENOBUFS: case ENOMEM: return MG_NE_NOBUFS;
    case EMFILE: case ENFILE: return MG_NE_MFILE;
    case ESHUTDOWN: return MG_NE_SHUTDOWN;
    case EPIPE: return MG_NE_PIPE;
    case EDESTADDRREQ: return MG_NE_DESTADDRREQ;
    case EFAULT: return MG_NE_FAULT;
    default: return MG_NE_IO;
    }
}

static socklen_t addr_to_native(const mg_sockaddr *a, struct sockaddr_storage *ss)
{
    memset(ss, 0, sizeof(*ss));
    if (a->family == MG_AF_INET) {
        struct sockaddr_in *in = (struct sockaddr_in *)ss;
        in->sin_len = sizeof(*in);
        in->sin_family = AF_INET;
        in->sin_port = htons(a->port);
        memcpy(&in->sin_addr, a->addr, 4);
        return sizeof(*in);
    }
    if (a->family == MG_AF_INET6) {
        struct sockaddr_in6 *in6 = (struct sockaddr_in6 *)ss;
        in6->sin6_len = sizeof(*in6);
        in6->sin6_family = AF_INET6;
        in6->sin6_port = htons(a->port);
        in6->sin6_flowinfo = a->flowinfo;
        memcpy(&in6->sin6_addr, a->addr, 16);
        in6->sin6_scope_id = a->scope_id;
        return sizeof(*in6);
    }
    return 0;
}

static void addr_from_native(const struct sockaddr *sa, socklen_t len, mg_sockaddr *a)
{
    memset(a, 0, sizeof(*a));
    if (!sa) return;
    if (sa->sa_family == AF_INET && len >= sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)sa;
        a->family = MG_AF_INET;
        a->port = ntohs(in->sin_port);
        memcpy(a->addr, &in->sin_addr, 4);
    } else if (sa->sa_family == AF_INET6 && len >= sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)sa;
        a->family = MG_AF_INET6;
        a->port = ntohs(in6->sin6_port);
        a->flowinfo = in6->sin6_flowinfo;
        memcpy(a->addr, &in6->sin6_addr, 16);
        a->scope_id = in6->sin6_scope_id;
    }
}

/* What Linux gives a socket with flags of socket(2) and accept4, and MSG_NOSIGNAL: iOS needs each said separately. */
static void sock_setup(int fd)
{
    int one = 1;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
}

static mg_sock *sock_wrap(int fd, int family, int type)
{
    mg_sock *k = (mg_sock *)mg_alloc(sizeof(*k));
    struct kevent ev[2];
    pthread_once(&g_watch_once, watch_start);
    EV_SET(&ev[0], (uintptr_t)fd, EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0, NULL);
    EV_SET(&ev[1], (uintptr_t)fd, EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (g_watch_fd >= 0) kevent(g_watch_fd, ev, 2, NULL, 0, NULL);
    k->fd = fd;
    k->family = family;
    k->type = type;
    return k;
}

mg_sock *mg_sock_open(int family, int type, int protocol, int *err)
{
    int af = family == MG_AF_INET ? AF_INET : family == MG_AF_INET6 ? AF_INET6 : 0;
    int st = type == MG_SOCK_STREAM ? SOCK_STREAM : type == MG_SOCK_DGRAM ? SOCK_DGRAM : type == MG_SOCK_RAW ? SOCK_RAW : 0, fd;
    if (!af || !st) {
        *err = !af ? MG_NE_AFNOSUPPORT : MG_NE_SOCKTNOSUPPORT;
        return NULL;
    }
    fd = socket(af, st, protocol);
    if (fd < 0) {
        *err = net_err(errno);
        return NULL;
    }
    sock_setup(fd);
    if (af == AF_INET6) {
        int off = 0;
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
    }
    {
        mg_sock *k = sock_wrap(fd, family, type);
        if (af == AF_INET && st == SOCK_DGRAM && protocol == IPPROTO_ICMP) {
            static volatile i32 next_id;
            k->ping = true;
            k->ping_id = (u16)(0x4D00 + (mg_atomic_add(&next_id, 1) & 0xFF));
        }
        return k;
    }
}

void mg_sock_close(mg_sock *k)
{
    if (!k) return;
    /* (Closing the descriptor takes it out of the kqueue.) */
    close(k->fd);
    free(k);
}

bool mg_sock_bind(mg_sock *k, const mg_sockaddr *a, int *err)
{
    struct sockaddr_storage ss;
    socklen_t len = addr_to_native(a, &ss);
    if (!len) {
        *err = MG_NE_AFNOSUPPORT;
        return false;
    }
    if (bind(k->fd, (const struct sockaddr *)&ss, len) != 0) {
        *err = net_err(errno);
        return false;
    }
    return true;
}

bool mg_sock_listen(mg_sock *k, int backlog, int *err)
{
    if (listen(k->fd, backlog < 1 ? 1 : backlog) != 0) {
        *err = net_err(errno);
        return false;
    }
    return true;
}

mg_sock *mg_sock_accept(mg_sock *k, mg_sockaddr *peer, int *err)
{
    struct sockaddr_storage ss;
    socklen_t len = sizeof(ss);
    int fd = accept(k->fd, (struct sockaddr *)&ss, &len);
    if (fd < 0) {
        *err = net_err(errno == EWOULDBLOCK ? EAGAIN : errno);
        return NULL;
    }
    sock_setup(fd);
    if (peer) addr_from_native((const struct sockaddr *)&ss, len, peer);
    return sock_wrap(fd, k->family, k->type);
}

bool mg_sock_connect(mg_sock *k, const mg_sockaddr *a, int *err)
{
    struct sockaddr_storage ss;
    socklen_t len;
    if (!a->family) {
        memset(&ss, 0, sizeof(ss));
        ss.ss_family = AF_UNSPEC;
        len = sizeof(struct sockaddr);
    } else if (!(len = addr_to_native(a, &ss))) {
        *err = MG_NE_AFNOSUPPORT;
        return false;
    }
    if (connect(k->fd, (const struct sockaddr *)&ss, len) == 0) return true;
    *err = net_err(errno);
    return false;
}

static int native_flags(int flags)
{
    return ((flags & MG_MSG_PEEK) ? MSG_PEEK : 0) | ((flags & MG_MSG_OOB) ? MSG_OOB : 0) | ((flags & MG_MSG_DONTROUTE) ? MSG_DONTROUTE : 0);
}

static u16 icmp_sum(const u8 *p, u32 n)
{
    u32 sum = 0, i;
    for (i = 0; i + 1 < n; i += 2) sum += (u32)(p[i] << 8 | p[i + 1]);
    if (n & 1) sum += (u32)(p[n - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

i32 mg_sock_send(mg_sock *k, const void *buf, u32 n, int flags, const mg_sockaddr *to, int *err)
{
    struct sockaddr_storage ss;
    socklen_t len = 0;
    ssize_t r;
    u8 *ping = NULL;
    BEFORE_SYSTEM_READ(buf, n);
    if (to && !(len = addr_to_native(to, &ss))) {
        *err = MG_NE_AFNOSUPPORT;
        return -1;
    }
    if (k->ping) {
        /* An echo request only, with the socket's identifier and the checksum written in, as Linux sends it. */
        u16 sum;
        if (n < 8 || ((const u8 *)buf)[0] != 8 || ((const u8 *)buf)[1] != 0) {
            *err = MG_NE_INVAL;
            return -1;
        }
        ping = (u8 *)mg_alloc(n);
        memcpy(ping, buf, n);
        ping[2] = ping[3] = 0;
        ping[4] = (u8)(k->ping_id >> 8);
        ping[5] = (u8)k->ping_id;
        sum = icmp_sum(ping, n);
        ping[2] = (u8)(sum >> 8);
        ping[3] = (u8)sum;
        buf = ping;
    }
    r = sendto(k->fd, buf, n, native_flags(flags) | MSG_DONTWAIT, to ? (const struct sockaddr *)&ss : NULL, len);
    free(ping);
    if (r < 0) {
        *err = net_err(errno == EWOULDBLOCK ? EAGAIN : errno);
        return -1;
    }
    return (i32)r;
}

i32 mg_sock_recv(mg_sock *k, void *buf, u32 n, int flags, mg_sockaddr *from, int *said, int *err)
{
    struct sockaddr_storage ss;
    struct iovec iov;
    struct msghdr m;
    ssize_t r;
    memset(&m, 0, sizeof(m));
    memset(&ss, 0, sizeof(ss));
    BEFORE_SYSTEM_WRITE(buf, n);
    iov.iov_base = buf;
    iov.iov_len = n;
    m.msg_iov = &iov;
    m.msg_iovlen = 1;
    if (from) {
        m.msg_name = &ss;
        m.msg_namelen = sizeof(ss);
    }
    if (said) *said = 0;
    if (k->ping) {
        /* Darwin hands back the IP header too, and every ICMP message the host gets: only this socket's echo replies, without it. */
        u8 packet[2048];
        for (;;) {
            u32 ihl, body;
            iov.iov_base = packet;
            iov.iov_len = sizeof(packet);
            m.msg_namelen = from ? sizeof(ss) : 0;
            r = recvmsg(k->fd, &m, native_flags(flags & ~MG_MSG_PEEK) | MSG_DONTWAIT);
            if (r < 0) {
                *err = net_err(errno == EWOULDBLOCK ? EAGAIN : errno);
                return -1;
            }
            ihl = r >= 20 && (packet[0] >> 4) == 4 ? (u32)(packet[0] & 15) * 4 : 0;
            if ((u32)r < ihl + 8) continue;
            body = (u32)r - ihl;
            if (packet[ihl] != 0 || (u16)(packet[ihl + 4] << 8 | packet[ihl + 5]) != k->ping_id) continue;
            if (body > n) {
                if (said) *said = MG_MSG_TRUNCATED;
                body = n;
            }
            memcpy(buf, packet + ihl, body);
            if (from) addr_from_native((const struct sockaddr *)&ss, m.msg_namelen, from);
            return (i32)body;
        }
    }
    r = recvmsg(k->fd, &m, native_flags(flags) | MSG_DONTWAIT);
    if (r < 0) {
        *err = net_err(errno == EWOULDBLOCK ? EAGAIN : errno);
        return -1;
    }
    if (said && (m.msg_flags & MSG_TRUNC)) *said = MG_MSG_TRUNCATED;
    if (from) addr_from_native((const struct sockaddr *)&ss, m.msg_namelen, from);
    return (i32)r;
}

bool mg_sock_shutdown(mg_sock *k, int how, int *err)
{
    if (shutdown(k->fd, how == 0 ? SHUT_RD : how == 1 ? SHUT_WR : SHUT_RDWR) != 0) {
        *err = net_err(errno);
        return false;
    }
    return true;
}

bool mg_sock_name(mg_sock *k, bool peer, mg_sockaddr *a, int *err)
{
    struct sockaddr_storage ss;
    socklen_t len = sizeof(ss);
    int r = peer ? getpeername(k->fd, (struct sockaddr *)&ss, &len) : getsockname(k->fd, (struct sockaddr *)&ss, &len);
    if (r != 0) {
        *err = net_err(errno);
        return false;
    }
    addr_from_native((const struct sockaddr *)&ss, len, a);
    if (!a->family) a->family = k->family;
    if (k->ping && !peer) a->port = k->ping_id;
    return true;
}

int mg_sock_ready(mg_sock *k)
{
    struct pollfd p;
    int out = 0;
    p.fd = k->fd;
    p.events = POLLIN | POLLOUT | POLLPRI;
    p.revents = 0;
    if (poll(&p, 1, 0) <= 0) return 0;
    if (p.revents & (POLLIN | POLLPRI)) out |= MG_SOCK_IN;
    if (p.revents & POLLOUT) out |= MG_SOCK_OUT;
    if (p.revents & POLLERR) out |= MG_SOCK_ERR;
    if (p.revents & POLLHUP) out |= MG_SOCK_HUP | MG_SOCK_RDHUP;
    /*
     * A connection that failed (refused, unreachable): Linux's poll says POLLERR, Darwin's only POLLHUP (an iPad with iOS
     * 6.1.3: 0x13 for a refused one). Its error is read here, which clears it, and kept for mg_sock_error.
     */
    if ((p.revents & (POLLHUP | POLLERR)) && !k->pending) {
        int e = 0;
        socklen_t len = sizeof(e);
        if (getsockopt(k->fd, SOL_SOCKET, SO_ERROR, &e, &len) == 0 && e) mg_atomic_xchg(&k->pending, net_err(e));
    }
    if (k->pending) out |= MG_SOCK_ERR;
    /*
     * And writable, as Linux says of a stream whose sending side is done (tcp_poll: so that a writer finds the error) --
     * a connection refused among them, which is how a non-blocking connect is seen to have ended. Darwin's poll never says
     * POLLOUT with POLLHUP.
     */
    if (k->type == MG_SOCK_STREAM && (p.revents & (POLLHUP | POLLERR))) out |= MG_SOCK_OUT;
    /* iOS's poll has no POLLRDHUP: a stream that is readable with nothing to read has been closed by the other side. */
    if ((out & MG_SOCK_IN) && !(out & MG_SOCK_RDHUP) && k->type == MG_SOCK_STREAM) {
        char c;
        ssize_t r = recv(k->fd, &c, 1, MSG_PEEK | MSG_DONTWAIT);
        if (r == 0) out |= MG_SOCK_RDHUP;
    }
    return out;
}

int mg_sock_error(mg_sock *k)
{
    int e = 0;
    socklen_t len = sizeof(e);
    i32 kept = mg_atomic_xchg(&k->pending, 0);
    if (kept) return kept;
    if (getsockopt(k->fd, SOL_SOCKET, SO_ERROR, &e, &len) != 0) return MG_NE_OK;
    return net_err(e);
}

i32 mg_sock_pending(mg_sock *k)
{
    int n = 0;
    return ioctl(k->fd, FIONREAD, &n) == 0 ? n : 0;
}

bool mg_sock_at_mark(mg_sock *k)
{
    int at = 0;
    return ioctl(k->fd, SIOCATMARK, &at) == 0 && at;
}

static int option_of(int option, int *level)
{
    *level = SOL_SOCKET;
    switch (option) {
    case MG_SO_REUSEADDR: return SO_REUSEADDR;
    case MG_SO_KEEPALIVE: return SO_KEEPALIVE;
    case MG_SO_BROADCAST: return SO_BROADCAST;
    case MG_SO_OOBINLINE: return SO_OOBINLINE;
    case MG_SO_RCVBUF: return SO_RCVBUF;
    case MG_SO_SNDBUF: return SO_SNDBUF;
    case MG_SO_DONTROUTE: return SO_DONTROUTE;
    case MG_SO_LINGER: return SO_LINGER;
#ifdef SO_REUSEPORT
    case MG_SO_REUSEPORT: return SO_REUSEPORT;
#endif
    }
    *level = IPPROTO_TCP;
    switch (option) {
    case MG_TCP_NODELAY: return TCP_NODELAY;
    case MG_TCP_KEEPIDLE: return TCP_KEEPALIVE;      /* iOS's name for it */
#ifdef TCP_KEEPINTVL
    case MG_TCP_KEEPINTVL: return TCP_KEEPINTVL;
#endif
#ifdef TCP_KEEPCNT
    case MG_TCP_KEEPCNT: return TCP_KEEPCNT;
#endif
    case MG_TCP_MAXSEG: return TCP_MAXSEG;
    }
    *level = IPPROTO_IP;
    switch (option) {
    case MG_IP_TOS: return IP_TOS;
    case MG_IP_TTL: return IP_TTL;
    case MG_IP_MULTICAST_TTL: return IP_MULTICAST_TTL;
    case MG_IP_MULTICAST_LOOP: return IP_MULTICAST_LOOP;
    case MG_IP_MULTICAST_IF: return IP_MULTICAST_IF;
    }
    *level = IPPROTO_IPV6;
    switch (option) {
    case MG_IPV6_V6ONLY: return IPV6_V6ONLY;
    case MG_IPV6_UNICAST_HOPS: return IPV6_UNICAST_HOPS;
    case MG_IPV6_MULTICAST_HOPS: return IPV6_MULTICAST_HOPS;
    case MG_IPV6_MULTICAST_LOOP: return IPV6_MULTICAST_LOOP;
    case MG_IPV6_MULTICAST_IF: return IPV6_MULTICAST_IF;
#ifdef IPV6_TCLASS
    case MG_IPV6_TCLASS: return IPV6_TCLASS;
#endif
    }
    return -1;
}

bool mg_sock_set(mg_sock *k, int option, int value, int *err)
{
    int level, name = option_of(option, &level), r;
    if (name < 0) {
        *err = MG_NE_NOPROTOOPT;
        return false;
    }
    if (option == MG_SO_LINGER) {
        struct linger lg;
        lg.l_onoff = value >= 0;
        lg.l_linger = value < 0 ? 0 : value;
        r = setsockopt(k->fd, level, name, &lg, sizeof(lg));
    } else if (option == MG_IP_MULTICAST_IF) {
        struct in_addr a;
        memcpy(&a, &value, 4);
        r = setsockopt(k->fd, level, name, &a, sizeof(a));
    } else if (option == MG_IP_MULTICAST_TTL || option == MG_IP_MULTICAST_LOOP) {
        /* A byte on BSD. */
        u8 b = (u8)value;
        r = setsockopt(k->fd, level, name, &b, sizeof(b));
    } else if (k->type == MG_SOCK_DGRAM && (option == MG_SO_REUSEADDR || option == MG_SO_REUSEPORT)) {
        /*
         * Linux lets datagram sockets that all ask for SO_REUSEADDR share a port (mDNS receivers on 5353); BSD's
         * SO_REUSEADDR does that for multicast addresses alone, its SO_REUSEPORT for any. So a datagram socket's port is
         * shared, Darwin's way, while it asks for either: one that asked for neither still holds its port alone, and a later
         * one finds it taken, as on Linux. Each reads back as the app set it.
         */
        int on;
        r = setsockopt(k->fd, level, name, &value, sizeof(value));
        if (r == 0) {
            if (option == MG_SO_REUSEADDR) k->reuse_addr = value != 0;
            else k->reuse_port = value != 0;
            on = k->reuse_addr || k->reuse_port;
            r = setsockopt(k->fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof(on));
        }
    } else {
        r = setsockopt(k->fd, level, name, &value, sizeof(value));
    }
    if (r != 0) {
        *err = net_err(errno);
        return false;
    }
    return true;
}

bool mg_sock_get(mg_sock *k, int option, int *value, int *err)
{
    int level, name = option_of(option, &level), v = 0;
    socklen_t len = sizeof(v);
    if (name < 0) {
        *err = MG_NE_NOPROTOOPT;
        return false;
    }
    if (option == MG_SO_LINGER) {
        struct linger lg;
        len = sizeof(lg);
        memset(&lg, 0, sizeof(lg));
        if (getsockopt(k->fd, level, name, &lg, &len) != 0) {
            *err = net_err(errno);
            return false;
        }
        *value = lg.l_onoff ? lg.l_linger : -1;
        return true;
    }
    if (getsockopt(k->fd, level, name, &v, &len) != 0) {
        *err = net_err(errno);
        return false;
    }
    *value = len == 1 ? (v & 0xFF) : v;
    /* (BSD reads a flag of SOL_SOCKET's back as its bit, SO_REUSEPORT 0x200; Linux as 1.) */
    if (level == SOL_SOCKET && name != SO_RCVBUF && name != SO_SNDBUF) *value = *value != 0;
    if (k->type == MG_SOCK_DGRAM && option == MG_SO_REUSEPORT) *value = k->reuse_port;
    return true;
}

bool mg_sock_multicast(mg_sock *k, bool join, const mg_sockaddr *group, const mg_sockaddr *iface, u32 index, int *err)
{
    int r;
    if (group->family == MG_AF_INET) {
        /* BSD has no ip_mreqn: the interface by its address, or by its index through IP_MULTICAST_IFINDEX's absence, any. */
        struct ip_mreq m;
        memset(&m, 0, sizeof(m));
        memcpy(&m.imr_multiaddr, group->addr, 4);
        if (iface && iface->family == MG_AF_INET) memcpy(&m.imr_interface, iface->addr, 4);
        (void)index;
        r = setsockopt(k->fd, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof(m));
    } else if (group->family == MG_AF_INET6) {
        struct ipv6_mreq m;
        memset(&m, 0, sizeof(m));
        memcpy(&m.ipv6mr_multiaddr, group->addr, 16);
        m.ipv6mr_interface = index;
        r = setsockopt(k->fd, IPPROTO_IPV6, join ? IPV6_JOIN_GROUP : IPV6_LEAVE_GROUP, &m, sizeof(m));
    } else {
        *err = MG_NE_AFNOSUPPORT;
        return false;
    }
    if (r != 0) {
        *err = net_err(errno);
        return false;
    }
    return true;
}

/* ---------------------------------------------------- names and interfaces */

static int eai_of(int e)
{
    switch (e) {
    case EAI_NONAME: return MG_EAI_NONAME;
    case EAI_AGAIN: return MG_EAI_AGAIN;
    case EAI_FAIL: return MG_EAI_FAIL;
#ifdef EAI_NODATA
#if EAI_NODATA != EAI_NONAME
    case EAI_NODATA: return MG_EAI_NODATA;
#endif
#endif
    case EAI_FAMILY: return MG_EAI_FAMILY;
    case EAI_MEMORY: return MG_EAI_MEMORY;
    case EAI_SYSTEM: return MG_EAI_SYSTEM;
    default: return MG_EAI_FAIL;
    }
}

#ifdef __BIONIC__
/*
 * Linux's resolution where this host is a program of bionic's: the arm64 tests' (tools/build-tests.sh arm64 links them with
 * the NDK's static libc and runs them on Linux under qemu-aarch64). Bionic's getaddrinfo asks Android's netd
 * (/dev/socket/dnsproxyd) and then its own resolver, whose name servers netd would have given it; Linux has neither, and
 * every name -- "localhost" too, whose file bionic looks for at /system/etc/hosts -- came back EAI_NODATA (ECONNREFUSED):
 * the DnsResolver test's "localhost" had no A record under arm64 alone, from its first run. Here a name is looked for as
 * glibc does: /etc/hosts first, then the name servers of /etc/resolv.conf over UDP, an A and an AAAA question as the family
 * asks; NXDOMAIN is no such name, an answer without addresses no data, and no server that answered "could not tell".
 */
static void linux_add(mg_sockaddr **out, int *got, int *cap, int family, const void *addr)
{
    mg_sockaddr a;
    int i;
    memset(&a, 0, sizeof(a));
    a.family = family;
    memcpy(a.addr, addr, family == MG_AF_INET ? 4 : 16);
    for (i = 0; i < *got; i++)
        if ((*out)[i].family == a.family && !memcmp((*out)[i].addr, a.addr, sizeof(a.addr))) return;
    if (*got == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        *out = (mg_sockaddr *)mg_realloc(*out, sizeof(**out) * (size_t)*cap);
    }
    (*out)[(*got)++] = a;
}

/* The name without a dot at its end, for comparing. */
static void linux_bare_name(const char *name, char *out, size_t size)
{
    size_t n;
    mg_strlcpy(out, name, size);
    n = strlen(out);
    if (n > 1 && out[n - 1] == '.') out[n - 1] = 0;
}

/* /etc/hosts: every address of a line that names `name` (any letters' case), of the family asked; whether any line named it. */
static bool linux_hosts(const char *name, int family, mg_sockaddr **out, int *got, int *cap, char **canonical)
{
    char line[512], want[256];
    bool named = false;
    FILE *f = fopen("/etc/hosts", "r");
    if (!f) return false;
    linux_bare_name(name, want, sizeof(want));
    while (fgets(line, sizeof(line), f)) {
        char *save = NULL, *tok, *hash = strchr(line, '#'), *first = NULL;
        unsigned char bin[16];
        int fam;
        bool match = false;
        if (hash) *hash = 0;
        tok = strtok_r(line, " \t\r\n", &save);
        if (!tok) continue;
        if (inet_pton(AF_INET, tok, bin) == 1) fam = MG_AF_INET;
        else if (inet_pton(AF_INET6, tok, bin) == 1) fam = MG_AF_INET6;
        else continue;
        while ((tok = strtok_r(NULL, " \t\r\n", &save)) != NULL) {
            if (!first) first = tok;
            if (!strcasecmp(tok, want)) match = true;
        }
        if (!match) continue;
        named = true;
        if (canonical && !*canonical && first) *canonical = mg_strdup(first);
        if (!family || family == fam) linux_add(out, got, cap, fam, bin);
    }
    fclose(f);
    return named;
}

/* A question of `type` for `name` as a resolver sends it; its length, 0 for a name with no form on the wire. */
static int linux_dns_question(const char *name, u16 id, u16 type, u8 *q, int cap)
{
    int at = 12;
    const char *s = name;
    if (cap < 12 + 255 + 4) return 0;
    memset(q, 0, 12);
    q[0] = (u8)(id >> 8);
    q[1] = (u8)id;
    q[2] = 0x01;                                  /* recursion desired */
    q[5] = 1;                                     /* one question */
    while (*s) {
        const char *dot = strchr(s, '.');
        int len = dot ? (int)(dot - s) : (int)strlen(s);
        if (len < 1 || len > 63 || at + 1 + len > 12 + 254) return 0;
        q[at++] = (u8)len;
        memcpy(q + at, s, (size_t)len);
        at += len;
        s += len;
        if (*s == '.') s++;
    }
    q[at++] = 0;
    q[at++] = (u8)(type >> 8);
    q[at++] = (u8)type;
    q[at++] = 0;
    q[at++] = 1;                                  /* IN */
    return at;
}

/* Past a name in a message (labels, or a pointer that ends it); -1 when it runs off the end. */
static int linux_dns_skip_name(const u8 *m, int n, int at)
{
    while (at < n) {
        u8 len = m[at];
        if (!len) return at + 1;
        if ((len & 0xC0) == 0xC0) return at + 2 <= n ? at + 2 : -1;
        at += 1 + len;
    }
    return -1;
}

enum { LINUX_DNS_NONE, LINUX_DNS_FOUND, LINUX_DNS_NODATA, LINUX_DNS_NXDOMAIN };

/* One question to the name servers of /etc/resolv.conf in turn, two tries each, two seconds a try: what the first that answered said. */
static int linux_dns_ask(const char *name, u16 type, mg_sockaddr **out, int *got, int *cap)
{
    char servers[4][48];
    u8 q[300], m[1500];
    int nservers = mg_net_dns_servers(servers, 4), qlen, s, i, tries;
    u16 id = (u16)(mg_time_monotonic_ns() ^ (u64)type);
    qlen = linux_dns_question(name, id, type, q, (int)sizeof(q));
    if (!qlen) return LINUX_DNS_NXDOMAIN;
    for (s = 0; s < nservers; s++) {
        struct sockaddr_storage ss;
        socklen_t sl;
        int fd;
        memset(&ss, 0, sizeof(ss));
        if (inet_pton(AF_INET, servers[s], &((struct sockaddr_in *)&ss)->sin_addr) == 1) {
            ((struct sockaddr_in *)&ss)->sin_family = AF_INET;
            ((struct sockaddr_in *)&ss)->sin_port = htons(53);
            sl = sizeof(struct sockaddr_in);
        } else if (inet_pton(AF_INET6, servers[s], &((struct sockaddr_in6 *)&ss)->sin6_addr) == 1) {
            ((struct sockaddr_in6 *)&ss)->sin6_family = AF_INET6;
            ((struct sockaddr_in6 *)&ss)->sin6_port = htons(53);
            sl = sizeof(struct sockaddr_in6);
        } else {
            continue;
        }
        fd = socket(ss.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd < 0) continue;
        for (tries = 0; tries < 2; tries++) {
            struct pollfd p;
            int n, at, an, rcode;
            if (sendto(fd, q, (size_t)qlen, 0, (struct sockaddr *)&ss, sl) != qlen) break;
            p.fd = fd;
            p.events = POLLIN;
            if (poll(&p, 1, 2000) != 1) continue;
            n = (int)recv(fd, m, sizeof(m), 0);
            if (n < 12 || m[0] != q[0] || m[1] != q[1] || !(m[2] & 0x80)) continue;
            close(fd);
            rcode = m[3] & 0xF;
            if (rcode == 3) return LINUX_DNS_NXDOMAIN;
            if (rcode != 0) return LINUX_DNS_NONE;
            an = (m[6] << 8) | m[7];
            at = linux_dns_skip_name(m, n, 12);
            at = at < 0 ? -1 : at + 4;
            for (i = 0; i < an && at >= 0 && at <= n; i++) {
                int rtype, rlen;
                at = linux_dns_skip_name(m, n, at);
                if (at < 0 || at + 10 > n) break;
                rtype = (m[at] << 8) | m[at + 1];
                rlen = (m[at + 8] << 8) | m[at + 9];
                at += 10;
                if (at + rlen > n) break;
                if (rtype == 1 && rlen == 4) linux_add(out, got, cap, MG_AF_INET, m + at);
                else if (rtype == 28 && rlen == 16) linux_add(out, got, cap, MG_AF_INET6, m + at);
                at += rlen;
            }
            return *got ? LINUX_DNS_FOUND : LINUX_DNS_NODATA;
        }
        close(fd);
    }
    return LINUX_DNS_NONE;
}

static int linux_resolve(const char *name, int family, mg_sockaddr **addrs, int *count, char **canonical)
{
    mg_sockaddr *out = NULL;
    int got = 0, cap = 0, a = LINUX_DNS_NODATA, aaaa = LINUX_DNS_NODATA;
    char bare[256];
    if (!linux_hosts(name, family, &out, &got, &cap, canonical)) {
        linux_bare_name(name, bare, sizeof(bare));
        if (family != MG_AF_INET) aaaa = linux_dns_ask(bare, 28, &out, &got, &cap);
        if (family != MG_AF_INET6) a = linux_dns_ask(bare, 1, &out, &got, &cap);
        if (!got) {
            free(out);
            if (a == LINUX_DNS_NXDOMAIN || aaaa == LINUX_DNS_NXDOMAIN) return MG_EAI_NONAME;
            if (a == LINUX_DNS_NONE && aaaa == LINUX_DNS_NONE) return MG_EAI_AGAIN;
            return MG_EAI_NODATA;
        }
        if (canonical && !*canonical) *canonical = mg_strdup(bare);
    } else if (!got) {
        free(out);
        if (canonical) {
            free(*canonical);
            *canonical = NULL;
        }
        return MG_EAI_NODATA;
    }
    *addrs = out;
    *count = got;
    return MG_EAI_OK;
}
#endif

/* The host's resolver as the C library has it: getaddrinfo (glibc's, on Linux). */
static int libc_resolve(const char *name, int family, int flags, mg_sockaddr **addrs, int *count, char **canonical)
{
    struct addrinfo hints, *res = NULL, *ai;
    mg_sockaddr *out = NULL;
    int e, got = 0, cap = 0, i;
    *addrs = NULL;
    *count = 0;
    if (canonical) *canonical = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = family == MG_AF_INET ? AF_INET : family == MG_AF_INET6 ? AF_INET6 : AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = ((flags & MG_RESOLVE_CANONICAL) ? AI_CANONNAME : 0) | ((flags & MG_RESOLVE_ADDRCONFIG) ? AI_ADDRCONFIG : 0);
    e = getaddrinfo(name, NULL, &hints, &res);
    if (e) return eai_of(e);
    for (ai = res; ai; ai = ai->ai_next) {
        mg_sockaddr a;
        addr_from_native(ai->ai_addr, ai->ai_addrlen, &a);
        if (!a.family) continue;
        for (i = 0; i < got && memcmp(&out[i], &a, sizeof(a)); i++) { }
        if (i < got) continue;
        if (got == cap) {
            cap = cap ? cap * 2 : 8;
            out = (mg_sockaddr *)mg_realloc(out, sizeof(*out) * (size_t)cap);
        }
        out[got++] = a;
    }
    if (canonical && res && res->ai_canonname) *canonical = mg_strdup(res->ai_canonname);
    freeaddrinfo(res);
    if (!got) {
        free(out);
        if (canonical) {
            free(*canonical);
            *canonical = NULL;
        }
        return MG_EAI_NODATA;
    }
    *addrs = out;
    *count = got;
    return MG_EAI_OK;
}

int mg_net_resolve(const char *name, int family, int flags, mg_sockaddr **addrs, int *count, char **canonical)
{
    *addrs = NULL;
    *count = 0;
    if (canonical) *canonical = NULL;
#ifdef __BIONIC__
    (void)flags;
    (void)libc_resolve;
    return linux_resolve(name, family, addrs, count, canonical);
#else
    return libc_resolve(name, family, flags, addrs, count, canonical);
#endif
}

int mg_net_name_of(const mg_sockaddr *a, char *name, size_t size)
{
    struct sockaddr_storage ss;
    socklen_t len = addr_to_native(a, &ss);
    int e;
    if (!len) return MG_EAI_FAMILY;
    e = getnameinfo((const struct sockaddr *)&ss, len, name, (socklen_t)size, NULL, 0, NI_NAMEREQD);
    return e ? eai_of(e) : MG_EAI_OK;
}

static int prefix_of(const struct sockaddr *mask)
{
    const u8 *b;
    int n = 0, len, i;
    if (!mask) return 0;
    if (mask->sa_family == AF_INET) {
        b = (const u8 *)&((const struct sockaddr_in *)mask)->sin_addr;
        len = 4;
    } else if (mask->sa_family == AF_INET6) {
        b = (const u8 *)&((const struct sockaddr_in6 *)mask)->sin6_addr;
        len = 16;
    } else {
        return 0;
    }
    for (i = 0; i < len; i++)
        for (int bit = 7; bit >= 0 && ((b[i] >> bit) & 1); bit--) n++;
    return n;
}

/*
 * The name servers: iOS keeps them in configd, not in /etc/resolv.conf. libSystem's dns_configuration_copy hands them out
 * (what scutil --dns prints); it is not in the SDK's headers, so its structures are declared here as dnsinfo.h has them
 * since iOS 5, and it is looked up by name in case a version lacks it. dnsinfo.h wraps each pointer of these structures in
 * DNS_PTR, a union with a uint64_t that keeps them alike for 32- and 64-bit readers: eight bytes, at the 4-byte alignment
 * iOS's own ABI gives a uint64_t. Written out here as a pointer and a pad, since this file's ABI would align the union to 8
 * (without them every resolver read as having no servers).
 */
typedef struct dns_resolver {
    char *domain;
    uint32_t domain_pad;
    int32_t n_nameserver;
    struct sockaddr **nameserver;
    uint32_t nameserver_pad;
} dns_resolver;
typedef struct dns_config {
    int32_t n_resolver;
    dns_resolver **resolver;
    uint32_t resolver_pad;
} dns_config;

int mg_net_dns_servers(char (*out)[48], int max)
{
    dns_config *(*copy)(void) = (dns_config * (*)(void)) dlsym(RTLD_DEFAULT, "dns_configuration_copy");
    void (*release)(dns_config *) = (void (*)(dns_config *))dlsym(RTLD_DEFAULT, "dns_configuration_free");
    dns_config *c;
    int n = 0, i, j, k;
    if (!copy || !(c = copy())) return 0;
    for (i = 0; i < c->n_resolver && n < max; i++) {
        dns_resolver *r = c->resolver[i];
        /* The first resolver is the default one; the others answer for particular domains only. */
        if (!r || (i > 0 && r->domain)) continue;
        for (j = 0; j < r->n_nameserver && n < max; j++) {
            const struct sockaddr *sa = r->nameserver[j];
            char text[48];
            bool seen = false;
            if (!sa) continue;
            if (sa->sa_family == AF_INET) inet_ntop(AF_INET, &((const struct sockaddr_in *)sa)->sin_addr, text, sizeof(text));
            else if (sa->sa_family == AF_INET6) inet_ntop(AF_INET6, &((const struct sockaddr_in6 *)sa)->sin6_addr, text, sizeof(text));
            else continue;
            for (k = 0; k < n && !seen; k++) seen = !strcmp(out[k], text);
            if (!seen) mg_strlcpy(out[n++], text, sizeof(out[0]));
        }
    }
    if (release) release(c);
    return n;
}

int mg_net_interfaces(mg_netif *out, int max)
{
    struct ifaddrs *list = NULL, *ifa;
    char names[64][IF_NAMESIZE];
    int n = 0, i, probe;
    if (getifaddrs(&list) != 0) return -1;
    probe = socket(AF_INET, SOCK_DGRAM, 0);
    for (ifa = list; ifa; ifa = ifa->ifa_next) {
        mg_netif *f = NULL;
        if (!ifa->ifa_name) continue;
        for (i = 0; i < n && i < (int)MG_COUNT(names); i++)
            if (!strcmp(names[i], ifa->ifa_name)) break;
        if (i < n && i < max) f = &out[i];
        if (i == n) {
            if (n < (int)MG_COUNT(names)) mg_strlcpy(names[n], ifa->ifa_name, IF_NAMESIZE);
            if (n < max) {
                struct ifreq rq;
                f = &out[n];
                memset(f, 0, sizeof(*f));
                f->index = if_nametoindex(ifa->ifa_name);
                /* iOS's names: en0 is Wi-Fi on a phone or a tablet, pdp_ip the cellular data, utun and ipsec tunnels. */
                if (ifa->ifa_flags & IFF_LOOPBACK) f->kind = MG_IF_LOOPBACK;
                else if (!strncmp(ifa->ifa_name, "en", 2)) f->kind = MG_IF_WIFI;
                else if (!strncmp(ifa->ifa_name, "pdp_ip", 6)) f->kind = MG_IF_CELLULAR;
                else if (!strncmp(ifa->ifa_name, "utun", 4) || !strncmp(ifa->ifa_name, "ipsec", 5) || !strncmp(ifa->ifa_name, "ppp", 3))
                    f->kind = MG_IF_TUNNEL;
                else f->kind = MG_IF_OTHER;
                if (ifa->ifa_flags & IFF_UP) f->flags |= MG_IFF_UP;
                if (ifa->ifa_flags & IFF_RUNNING) f->flags |= MG_IFF_RUNNING;
                if (ifa->ifa_flags & IFF_MULTICAST) f->flags |= MG_IFF_MULTICAST;
                if (ifa->ifa_flags & IFF_BROADCAST) f->flags |= MG_IFF_BROADCAST;
                if (ifa->ifa_flags & IFF_POINTOPOINT) f->flags |= MG_IFF_POINTOPOINT;
                memset(&rq, 0, sizeof(rq));
                mg_strlcpy(rq.ifr_name, ifa->ifa_name, sizeof(rq.ifr_name));
                f->mtu = probe >= 0 && ioctl(probe, SIOCGIFMTU, &rq) == 0 ? (u32)rq.ifr_mtu : 1500;
            }
            n++;
        }
        if (!f || !ifa->ifa_addr) continue;
        if (ifa->ifa_addr->sa_family == AF_LINK) {
            const struct sockaddr_dl *dl = (const struct sockaddr_dl *)ifa->ifa_addr;
            if (dl->sdl_alen > 0 && dl->sdl_alen <= sizeof(f->hw)) {
                memcpy(f->hw, LLADDR(dl), dl->sdl_alen);
                f->hw_len = dl->sdl_alen;
            }
        } else if (f->naddrs < MG_NETIF_ADDRS) {
            mg_sockaddr a;
            addr_from_native(ifa->ifa_addr, ifa->ifa_addr->sa_family == AF_INET6 ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in), &a);
            if (!a.family) continue;
            f->addrs[f->naddrs].addr = a;
            f->addrs[f->naddrs].prefix = prefix_of(ifa->ifa_netmask);
            f->naddrs++;
        }
    }
    if (probe >= 0) close(probe);
    freeifaddrs(list);
    return n;
}

/* ------------------------------------------------------ host shared libraries */

void *mg_dl_open(const char *name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); }
void *mg_dl_sym(void *lib, const char *name) { return dlsym(lib, name); }
void *mg_dl_open_file(const char *path) { return dlopen(path, RTLD_NOW | RTLD_LOCAL); }
bool mg_host_setenv(const char *name, const char *value) { return setenv(name, value, 1) == 0; }
bool mg_host_getenv(const char *name, char *out, size_t size)
{
    const char *value = getenv(name);
    if (!value || !size) return false;
    mg_strlcpy(out, value, size);
    return true;
}
/* (No DLL of the host's own here has a C runtime of its own to give a standard error to.) */
bool mg_host_stderr_to_log_begin(const char *prefix) { (void)prefix; return false; }
void mg_host_stderr_to_log_end(void) {}
void mg_host_stderr_watch(void (*fn)(const char *line)) { (void)fn; }
void mg_host_exception_counts(u32 out[MG_EXC_KINDS]) { memset(out, 0, sizeof(u32) * MG_EXC_KINDS); }
bool mg_host_core_clocks(char *out, size_t size) { (void)out; (void)size; return false; }

bool mg_host_module_at(mg_addr address, char *name, size_t size, mg_addr *base)
{
    Dl_info info;
    const char *file;
    if (!dladdr((void *)address, &info) || !info.dli_fname) return false;
    file = strrchr(info.dli_fname, '/');
    snprintf(name, size, "%s", file ? file + 1 : info.dli_fname);
    if (base) *base = (mg_addr)info.dli_fbase;
    return true;
}

bool mg_host_export_near(mg_addr address, char *name, size_t size, mg_addr *at)
{
    Dl_info info;
    if (!size || !dladdr((void *)address, &info) || !info.dli_sname || !info.dli_saddr) return false;
    snprintf(name, size, "%s", info.dli_sname);
    if (at) *at = (mg_addr)info.dli_saddr;
    return true;
}

/*
 * A Mach-O image has no time stamp; its LC_UUID, which the linker makes anew for each build, stands in, folded to 32 bits
 * (FNV-1a): another build of Megler, another stamp.
 */
bool mg_host_module_stamp(mg_addr address, u32 *stamp)
{
    Dl_info info;
    const struct mach_header *h;
    const struct load_command *lc;
    u32 i;
    if (!dladdr((const void *)(address & ~(mg_addr)1), &info) || !info.dli_fbase) return false;
    h = (const struct mach_header *)info.dli_fbase;
    if (h->magic != MH_MAGIC) return false;
    lc = (const struct load_command *)(h + 1);
    for (i = 0; i < h->ncmds; i++, lc = (const struct load_command *)((const u8 *)lc + lc->cmdsize)) {
        if (lc->cmd == LC_UUID) {
            const u8 *uuid = ((const struct uuid_command *)lc)->uuid;
            u32 v = 2166136261u, k;
            for (k = 0; k < 16; k++) v = (v ^ uuid[k]) * 16777619u;
            *stamp = v;
            return true;
        }
    }
    return false;
}

bool mg_host_repair_known_fault(mg_fault *f)
{
    (void)f;
    return false;
}

bool mg_host_module_dump(const char *name, const char *path, mg_addr *base, size_t *size)
{
    (void)name; (void)path; (void)base; (void)size;
    return false;
}

bool mg_host_probe_breakpoints(char *out, size_t size)
{
    snprintf(out, size, "not probed on this host");
    return false;
}

/* ------------------------------------------------------------------- misc */

bool mg_host_address_space(u32 *free_mb, u32 *largest_free_mb, u32 *reserved_mb, u32 *committed_mb)
{
    /* Walked region by region, as Windows' VirtualQuery walk does: what lies between the regions is free. */
    vm_address_t at = 0x1000, prev_end = 0x1000;
    u64 free_b = 0, largest = 0, reserved = 0, committed = 0;
    for (;;) {
        vm_size_t size = 0;
        vm_region_basic_info_data_t info;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT;
        mach_port_t object = MACH_PORT_NULL;
        if (vm_region(mach_task_self(), &at, &size, VM_REGION_BASIC_INFO, (vm_region_info_t)&info, &count, &object) != KERN_SUCCESS) break;
        if (at > prev_end) {
            u64 gap = at - prev_end;
            free_b += gap;
            if (gap > largest) largest = gap;
        }
        if (info.protection == VM_PROT_NONE) reserved += size;
        else committed += size;
        prev_end = at + size;
        if (prev_end < at) break;
        at = prev_end;
    }
    if (free_mb) *free_mb = (u32)(free_b >> 20);
    if (largest_free_mb) *largest_free_mb = (u32)(largest >> 20);
    if (reserved_mb) *reserved_mb = (u32)(reserved >> 20);
    if (committed_mb) *committed_mb = (u32)(committed >> 20);
    return true;
}

/* (The addresses kept in reserve, mg_host.h: anywhere here, the tests' own -- the space is not walked -- reserved with no access.) */
#define RESERVES 4
static struct {
    void *at;
    u32 mb;
} g_reserves[RESERVES];
static u32 g_reserve_count, g_reserve_mb;
static pthread_mutex_t g_reserve_lock = PTHREAD_MUTEX_INITIALIZER;

static bool reserve_take_locked(u32 mb, bool again)
{
    void *p;
    int i;
    if (!mb || mb >= 1024) return false;
    for (i = 0; i < RESERVES && g_reserves[i].at; i++) { }
    if (i == RESERVES) return false;
    p = mm(NULL, (size_t)mb << 20, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) return false;
    g_reserves[i].at = p;
    g_reserves[i].mb = mb;
    mg_info("host: %u MB of addresses kept in reserve%s at %p: given to an allocation that finds no room, and it is tried again there",
            (unsigned)mb, again ? " again" : "", p);
    return true;
}

void mg_host_reserve_want(u32 count, u32 mb)
{
    pthread_mutex_lock(&g_reserve_lock);
    g_reserve_count = count > RESERVES ? RESERVES : count;
    g_reserve_mb = mb;
    pthread_mutex_unlock(&g_reserve_lock);
}

u32 mg_host_reserve_refill(void)
{
    static bool given_once;
    u32 held = 0, taken = 0;
    int i;
    pthread_mutex_lock(&g_reserve_lock);
    for (i = 0; i < RESERVES; i++) held += g_reserves[i].at != NULL;
    while (held + taken < g_reserve_count && reserve_take_locked(g_reserve_mb, given_once)) taken++;
    given_once = true;
    pthread_mutex_unlock(&g_reserve_lock);
    return taken;
}

bool mg_host_reserve_take(u32 mb)
{
    bool ok;
    pthread_mutex_lock(&g_reserve_lock);
    ok = reserve_take_locked(mb, false);
    pthread_mutex_unlock(&g_reserve_lock);
    return ok;
}

bool mg_host_reserve_free_for(u64 bytes, const char *why)
{
    const u32 want = (u32)((bytes + ((u64)8 << 20) + ((u64)8 << 20) - 1) >> 23) * 8;
    u32 mb = 0, left = 0;
    int i, pick = -1;
    void *p = NULL;
    pthread_mutex_lock(&g_reserve_lock);
    for (i = 0; i < RESERVES; i++)
        if (g_reserves[i].at && ((u64)g_reserves[i].mb << 20) >= bytes && (pick < 0 || g_reserves[i].mb < g_reserves[pick].mb)) pick = i;
    if (g_reserve_count && want > g_reserve_mb && want < 1024) g_reserve_mb = want;
    if (pick >= 0) {
        p = g_reserves[pick].at;
        mb = g_reserves[pick].mb;
        munmap(p, (size_t)mb << 20);
        g_reserves[pick].at = NULL;
        g_reserves[pick].mb = 0;
    }
    for (i = 0; i < RESERVES; i++) left += g_reserves[i].mb;
    pthread_mutex_unlock(&g_reserve_lock);
    if (!p) return false;
    mg_info("host: %u MB of addresses kept in reserve given back for %s (%llu KB); %u MB still kept", (unsigned)mb, why ? why : "an allocation",
            (unsigned long long)(bytes >> 10), (unsigned)left);
    return true;
}

/* (As Windows': the block at the reserve's top, made accessible where it lies; the whole megabytes below kept, the rest unmapped.) */
void *mg_host_reserve_carve(u64 bytes, const char *why)
{
    const u64 size = (bytes + 0xFFFF) & ~(u64)0xFFFF;
    const u32 want = (u32)((bytes + ((u64)8 << 20) + ((u64)8 << 20) - 1) >> 23) * 8;
    u32 mb = 0, rest_mb = 0, left = 0;
    int i, pick = -1;
    u8 *at = NULL, *p = NULL;
    if (!bytes) return NULL;
    pthread_mutex_lock(&g_reserve_lock);
    for (i = 0; i < RESERVES; i++)
        if (g_reserves[i].at && ((u64)g_reserves[i].mb << 20) >= size && (pick < 0 || g_reserves[i].mb < g_reserves[pick].mb)) pick = i;
    if (g_reserve_count && want > g_reserve_mb && want < 1024) g_reserve_mb = want;
    if (pick >= 0) {
        at = (u8 *)g_reserves[pick].at;
        mb = g_reserves[pick].mb;
        p = at + ((size_t)mb << 20) - (size_t)size;
        rest_mb = (u32)((((u64)mb << 20) - size) >> 20);
        if (mprotect(p, (size_t)size, PROT_READ | PROT_WRITE) != 0) {
            munmap(at, (size_t)mb << 20);
            p = NULL;
            rest_mb = 0;
        } else if ((u8 *)at + ((size_t)rest_mb << 20) < p) {
            munmap(at + ((size_t)rest_mb << 20), (size_t)(p - (at + ((size_t)rest_mb << 20))));
        }
        g_reserves[pick].at = rest_mb ? at : NULL;
        g_reserves[pick].mb = rest_mb;
    }
    for (i = 0; i < RESERVES; i++) left += g_reserves[i].mb;
    pthread_mutex_unlock(&g_reserve_lock);
    if (!at) return NULL;
    mg_info("host: %u MB of addresses kept in reserve given to %s (%llu KB), at its top: %u MB of it kept in reserve still, %u MB in all",
            (unsigned)mb, why ? why : "an allocation", (unsigned long long)(bytes >> 10), (unsigned)rest_mb, (unsigned)left);
    return p;
}

u32 mg_host_reserve_held(u32 *count)
{
    u32 mb = 0, n = 0;
    int i;
    pthread_mutex_lock(&g_reserve_lock);
    for (i = 0; i < RESERVES; i++)
        if (g_reserves[i].at) {
            mb += g_reserves[i].mb;
            n++;
        }
    pthread_mutex_unlock(&g_reserve_lock);
    if (count) *count = n;
    return mb;
}

u32 mg_thread_live_count(void) { return 0; }

bool mg_host_address_census(mg_host_address_kinds *k, mg_address_whose_fn whose)
{
    (void)k;
    (void)whose;
    return false;
}

u64 mg_host_reserved_in(const void *base, size_t size)
{
    (void)base;
    (void)size;
    return 0;
}

u64 mg_host_combined_bytes(u32 *count)
{
    if (count) *count = 0;
    return 0;
}

bool mg_host_gpu_memory(void *device, u32 *budget_mb, u32 *used_mb)
{
    (void)device; (void)budget_mb; (void)used_mb;
    return false;
}

bool mg_host_gpu_adapter(char *name, size_t size, u32 *vendor)
{
    if (size) name[0] = 0;
    *vendor = 0;
    return false;
}

bool mg_host_keyed_mutex(void *mutex, bool acquire, u32 ms)
{
    (void)mutex; (void)acquire; (void)ms;
    return false;
}

bool mg_host_free_stretches(u32 *mb, int n)
{
    (void)mb; (void)n;
    return false;
}

void mg_host_set_address_whose(mg_address_whose_fn whose) { (void)whose; }

void mg_host_address_map(const char *why, bool always)
{
    (void)why; (void)always;
}

u32 mg_host_d3d11_removed_reason(void *device)
{
    (void)device;
    return 0;
}

bool mg_host_d3d11_options(void *device, bool *constant_buffer_offsets, bool *constant_buffer_partial_updates)
{
    (void)device;
    *constant_buffer_offsets = *constant_buffer_partial_updates = false;
    return false;
}

int mg_host_d3d11_feature_level(void *device)
{
    (void)device;
    return 0;
}

void mg_random(void *buf, size_t n) { arc4random_buf(buf, n); }

/*
 * The compiler turns pow(10, x) into __exp10(x) for an iOS 7 target and later, which the core's triple says (iOS 9, for
 * its thread-locals: tools/ios-env.sh); iOS 6's libSystem has no __exp10, and a program that imports it does not load
 * there. So the core has its own, which the linker binds first. pow is reached through a pointer, so that the compiler
 * cannot make it __exp10 again here.
 */
double __exp10(double x);
float __exp10f(float x);
static double (*volatile g_pow)(double, double) = pow;
static float (*volatile g_powf)(float, float) = powf;
double __exp10(double x) { return g_pow(10.0, x); }
float __exp10f(float x) { return g_powf(10.0f, x); }

int mg_host_d3d11_hardware_level(void) { return 0; }

void mg_host_print(const char *line)
{
    fputs(line, stderr);
    fputc('\n', stderr);
}

const char *mg_host_name(void) { return "ios-arm"; }

/* A path's own descriptor plus one, as a foreign path's owner hands one out (mg_host.h): the tests' stand-in of the shell's storage. */
void *mg_host_open_handle(const char *path, int flags, int kind, int *err)
{
    int o = O_RDONLY, fd;
    if (kind == MG_FOREIGN_DIR) {
        o = O_RDONLY;
    } else if (kind == MG_FOREIGN_FILE) {
        if ((flags & MG_O_READ) && (flags & MG_O_WRITE)) o = O_RDWR;
        else if (flags & MG_O_WRITE) o = O_WRONLY;
        if (flags & MG_O_CREATE) o |= O_CREAT;
        if (flags & MG_O_TRUNC) o |= O_TRUNC;
        if (flags & MG_O_APPEND) o |= O_APPEND;
        if (flags & MG_O_EXCL) o |= O_EXCL;
    }
    fd = open(path, o | O_CLOEXEC, 0666);
    if (fd < 0) {
        switch (errno) {
        case ENOENT: *err = MG_E_NOENT; break;
        case EACCES: case EPERM: *err = MG_E_ACCESS; break;
        case EEXIST: *err = MG_E_EXIST; break;
        case ENOTDIR: *err = MG_E_NOTDIR; break;
        case EISDIR: *err = MG_E_ISDIR; break;
        default: *err = MG_E_IO; break;
        }
        return NULL;
    }
    /* The descriptor plus one, so that no descriptor is NULL. */
    return (void *)(intptr_t)(fd + 1);
}

#endif /* __APPLE__ */
