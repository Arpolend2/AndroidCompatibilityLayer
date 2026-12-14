/*
 * The host layer over POSIX: Linux, where the ARM32 build of the core runs
 * under qemu-arm so that the tests can execute guest code.
 */
#if !defined(_WIN32) && !defined(MG_CORE_ELF)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define _FILE_OFFSET_BITS 64
#include "mg_host.h"
#include "mg_fault_aarch64.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <resolv.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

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

void *mg_mem_reserve(size_t size)
{
    void *p = mmap(NULL, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

/* Sections: a memfd of that size, viewed with mmap(MAP_SHARED). */
struct mg_section {
    int fd;
};

static volatile i32 g_views_kb;

static void views_count(size_t size, int sign) { mg_atomic_add(&g_views_kb, sign * (i32)((size + 1023) >> 10)); }

u32 mg_views_kb(void) { return (u32)g_views_kb; }

mg_section *mg_section_create(u64 size)
{
    mg_section *s;
    int fd;
    if (!size) return NULL;
    fd = (int)syscall(SYS_memfd_create, "megler-section", 1u /* MFD_CLOEXEC */);
    if (fd < 0) return NULL;
    if (ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return NULL;
    }
    s = (mg_section *)calloc(1, sizeof(*s));
    if (!s) {
        close(fd);
        return NULL;
    }
    s->fd = fd;
    return s;
}

void *mg_section_map(mg_section *s, u64 offset, size_t size, bool writable, void **base)
{
    void *v;
    if (!s || !size) return NULL;
    v = mmap(NULL, size, PROT_READ | (writable ? PROT_WRITE : 0), MAP_SHARED, s->fd, (off_t)offset);
    if (v == MAP_FAILED) return NULL;
    views_count(size, 1);
    if (base) *base = v;
    return v;
}

void *mg_section_map_code(mg_section *s, u64 offset, size_t size, void **base)
{
    void *v;
    if (!s || !size) return NULL;
    v = mmap(NULL, size, PROT_READ | PROT_EXEC, MAP_SHARED, s->fd, (off_t)offset);
    if (v == MAP_FAILED) return NULL;
    views_count(size, 1);
    if (base) *base = v;
    return v;
}

void mg_section_unmap(void *base, size_t size)
{
    if (!base || !size) return;
    munmap(base, size);
    views_count(size, -1);
}

void mg_section_close(mg_section *s)
{
    if (!s) return;
    close(s->fd);
    free(s);
}

void *mg_mem_reserve_at(void *p, size_t size)
{
    /* A hint, which the kernel follows when the range is free; anything else is given back. */
    void *got = p ? mmap(p, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0) : MAP_FAILED;
    if (got == MAP_FAILED) return NULL;
    if (got != p) {
        munmap(got, size);
        return NULL;
    }
    return got;
}

bool mg_mem_commit(void *p, size_t size, int prot)
{
    return mprotect(p, size, prot_of(prot)) == 0;
}

bool mg_mem_rwx(void) { return true; }

bool mg_mem_protect(void *p, size_t size, int prot)
{
    return mprotect(p, size, prot_of(prot)) == 0;
}

bool mg_mem_decommit(void *p, size_t size)
{
    void *q = mmap(p, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
    return q != MAP_FAILED;
}

bool mg_mem_protect_committed(void *p, size_t size, int prot) { return mg_mem_protect(p, size, prot); }
i64 mg_mem_committed(const void *p, size_t size)
{
    (void)p;
    (void)size;
    return -1;
}

size_t mg_mem_discard(void *p, size_t size, void (*fn)(u8 *at, size_t n, void *user), void *user)
{
    /* Decommitted as on Windows (no access until committed again, zero then), which is what the layer above is tried by. */
    if (fn) fn((u8 *)p, size, user);
    return mg_mem_decommit(p, size) ? size : 0;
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
#define BEFORE_SYSTEM_WRITE(p, n) do { if (g_before_system_write && (n)) g_before_system_write((p), (n)); } while (0)

static int copy_small(void *dst, const void *src, size_t size, bool guest_destination)
{
    int fds[2], err = 0;
    ssize_t n;
    if (size > 16) return EINVAL;
    if (pipe2(fds, O_CLOEXEC) != 0) return errno;
    do {
        n = write(fds[1], src, size);
    } while (n < 0 && errno == EINTR);
    if (n < 0) err = errno;
    else if ((size_t)n != size) err = EIO;
    if (!err) {
        if (guest_destination) BEFORE_SYSTEM_WRITE(dst, size);
        do {
            n = read(fds[0], dst, size);
        } while (n < 0 && errno == EINTR);
        if (n < 0) err = errno;
        else if ((size_t)n != size) err = EFAULT;
    }
    close(fds[0]);
    close(fds[1]);
    return err;
}

bool mg_mem_read_small(void *dst, const void *src, size_t size)
{
    return copy_small(dst, src, size, false) == 0;
}

int mg_mem_copy_to_guest(void *dst, const void *src, size_t size)
{
    return copy_small(dst, src, size, true);
}

void mg_mem_release(void *p, size_t size) { munmap(p, size); }

void mg_icache_flush(void *p, size_t size)
{
#if defined(__arm__) || defined(__aarch64__)
    __builtin___clear_cache((char *)p, (char *)p + size);
#else
    (void)p; (void)size;
#endif
}

void *mg_mem_alloc(size_t size)
{
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

/* No protection-based write watch: callers use their existing conservative collection path. */
void *mg_mem_alloc_watched(size_t size)
{
    (void)size;
    return NULL;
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

static u64 (*g_limit)(void), (*g_usage)(void);
void mg_mem_set_probe(u64 (*limit)(void), u64 (*usage)(void)) { g_limit = limit; g_usage = usage; }
u64 mg_mem_limit(void) { return g_limit ? g_limit() : 0; }
u64 mg_mem_usage(void) { return g_usage ? g_usage() : 0; }

u64 mg_process_resident_bytes(void)
{
    unsigned long long mapped, resident;
    long page = sysconf(_SC_PAGESIZE);
    FILE *statm = fopen("/proc/self/statm", "r");
    int fields = statm ? fscanf(statm, "%llu %llu", &mapped, &resident) : 0;
    if (statm) fclose(statm);
    if (fields == 2 && page > 0 && resident <= UINT64_MAX / (u64)page)
        return (u64)resident * (u64)page;
    mg_note_once("host: cannot read the process's resident memory from /proc/self/statm");
    return 0;
}

/* Not known here (the tests run on whatever machine), but through a test's probe. */
static u64 (*g_available_probe)(void);
void mg_mem_set_available_probe(u64 (*available)(void)) { g_available_probe = available; }
u64 mg_mem_available(void) { return g_available_probe ? g_available_probe() : 0; }

u64 mg_mem_page_faults(void)
{
    struct rusage u;
    return getrusage(RUSAGE_SELF, &u) == 0 ? (u64)u.ru_minflt + (u64)u.ru_majflt : 0;
}

/* --------------------------------------------------------------- threads */

struct mg_thread {
    pthread_t t;
    mg_thread_fn fn;
    void *arg;
    /*
     * Stopped for the collector (mg_thread_suspend): its registers as the signal found them, whether it may go on, and
     * whether its handler is in its wait (1 from the registers' saving until it leaves the wait).
     */
    mg_thread_regs regs;
    volatile i32 go_on, stopped;
};

static MG_THREAD_LOCAL mg_thread *t_current;

static void (*volatile g_end_hook)(void);
void mg_thread_set_end_hook(void (*fn)(void)) { g_end_hook = fn; }

static void *thread_main(void *p)
{
    mg_thread *t = (mg_thread *)p;
    t_current = t;
    t->fn(t->arg);
    if (g_end_hook) g_end_hook();
    return NULL;
}

void mg_thread_runs_app_code(void) { }
bool mg_thread_set_priority(mg_thread *t, int level)
{
    (void)t;
    (void)level;
    return false;
}

int mg_thread_set_background(mg_thread *t, bool background)
{
    pthread_t thread = t ? t->t : pthread_self();
    struct sched_param param;
    int current, wanted = background ? SCHED_BATCH : SCHED_OTHER;
    int error = pthread_getschedparam(thread, &current, &param);
    if (error) return error;
    if (current == wanted) return 0;
    if (current != SCHED_OTHER && current != SCHED_BATCH) return ENOTSUP;
    return pthread_setschedparam(thread, wanted, &param);
}

u64 mg_thread_cpu_ns(mg_thread *t)
{
    clockid_t c = CLOCK_THREAD_CPUTIME_ID;
    struct timespec ts;
    if (t && pthread_getcpuclockid(t->t, &c) != 0) return 0;
    if (clock_gettime(c, &ts) != 0) return 0;
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
}

u64 mg_process_cpu_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return 0;
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
}

bool mg_thread_sched_read(mg_thread_sched *out)
{
#ifdef RUSAGE_THREAD
    struct rusage u;
    if (!out || getrusage(RUSAGE_THREAD, &u) != 0) return false;
    out->voluntary = (u64)u.ru_nvcsw;
    out->involuntary = (u64)u.ru_nivcsw;
    out->minor_faults = (u64)u.ru_minflt;
    out->major_faults = (u64)u.ru_majflt;
    return true;
#else
    (void)out;
    return false;
#endif
}

mg_thread *mg_thread_current(void)
{
    if (!t_current) {
        t_current = (mg_thread *)mg_alloc(sizeof(*t_current));
        t_current->t = pthread_self();
    }
    return t_current;
}

/* A signal of the host's own carries the interruption; its handler looks at where the thread was. */
#define INTERRUPT_SIGNAL (SIGRTMIN + 6)
static void (*g_interrupt_fn)(void);
static bool (*g_interrupt_in_guest)(mg_addr pc);

static volatile i32 g_interrupts_asked, g_interrupts_done;
/* The patcher's word for a register (mg_guest_scratch_where, below with the guest thread pointer), which on_interrupt keeps. */
static __thread mg_addr g_guest_scratch __attribute__((tls_model("initial-exec")));

void mg_thread_interrupt_report(char *out, size_t size)
{
    snprintf(out, size, "%d asked for, %d found the thread in guest code", (int)g_interrupts_asked, (int)g_interrupts_done);
}

static void on_interrupt(int sig, siginfo_t *si, void *ctx)
{
    int saved = errno;
    (void)sig; (void)si;
    /* (Where the thread was, in each processor's own context: the handler runs on its stack, below what it held.) */
#if defined(__arm__)
    mg_addr pc = (mg_addr)(((ucontext_t *)ctx)->uc_mcontext.arm_pc & ~1u);
#elif defined(__x86_64__)
    mg_addr pc = (mg_addr)((ucontext_t *)ctx)->uc_mcontext.gregs[REG_RIP];
#elif defined(__i386__)
    mg_addr pc = (mg_addr)((ucontext_t *)ctx)->uc_mcontext.gregs[REG_EIP];
#elif defined(__aarch64__)
    mg_addr pc = (mg_addr)((ucontext_t *)ctx)->uc_mcontext.pc;
#else
    mg_addr pc = 0;
    (void)ctx;
#endif
    if (pc && g_interrupt_fn && g_interrupt_in_guest && g_interrupt_in_guest(pc)) {
        /* (The patcher's word for a register: the thread may have been in the middle of a piece of island that keeps one
           there, and what runs here may use the word too.) */
        mg_addr scratch = g_guest_scratch;
        mg_atomic_add(&g_interrupts_done, 1);
        g_interrupt_fn();
        g_guest_scratch = scratch;
    }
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

/*
 * Stopping a thread for the collector: a signal whose handler saves the registers the thread was stopped with, says so in
 * the thread's own flag, and waits for the other signal (sigsuspend, which a handler may call) until it is told to go on,
 * and clears the flag as it goes on: mg_thread_resume returns only once the handler has left its wait, so that the next
 * mg_thread_suspend cannot find it still there. A flag of each thread's (they were two semaphores for all) lets the
 * collector's helpers stop and resume several threads at once.
 */
#define SUSPEND_SIGNAL (SIGRTMIN + 7)
#define RESUME_SIGNAL (SIGRTMIN + 8)
static pthread_once_t g_suspend_once = PTHREAD_ONCE_INIT;

static void on_resume(int sig) { (void)sig; }

static void on_suspend(int sig, siginfo_t *si, void *ctx)
{
    int saved = errno;
    mg_thread *t = t_current;
    sigset_t wait_for;
    (void)sig; (void)si;
    if (!t) {
        errno = saved;
        return;
    }
#if defined(__arm__)
    {
        const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
        t->regs.sp = m->arm_sp;
        t->regs.pc = m->arm_pc;
        t->regs.flags = (u32)m->arm_cpsr;
        t->regs.r[0] = m->arm_r0; t->regs.r[1] = m->arm_r1; t->regs.r[2] = m->arm_r2; t->regs.r[3] = m->arm_r3; t->regs.r[4] = m->arm_r4;
        t->regs.r[5] = m->arm_r5; t->regs.r[6] = m->arm_r6; t->regs.r[7] = m->arm_r7; t->regs.r[8] = m->arm_r8; t->regs.r[9] = m->arm_r9;
        t->regs.r[10] = m->arm_r10; t->regs.r[11] = m->arm_fp; t->regs.r[12] = m->arm_ip; t->regs.r[13] = m->arm_lr;
        t->regs.n = 14;
    }
#elif defined(__x86_64__)
    {
        const greg_t *g = ((ucontext_t *)ctx)->uc_mcontext.gregs;
        static const int which[] = { REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RBP, REG_RSI, REG_RDI, REG_R8, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13,
                                     REG_R14, REG_R15 };
        int i;
        t->regs.sp = (mg_addr)g[REG_RSP];
        t->regs.pc = (mg_addr)g[REG_RIP];
        t->regs.flags = (u32)g[REG_EFL];
        for (i = 0; i < (int)MG_COUNT(which); i++) t->regs.r[i] = (mg_addr)g[which[i]];
        t->regs.n = (int)MG_COUNT(which);
    }
#elif defined(__aarch64__)
    {
        /* (x0..x28, fp and lr: regs[] of the kernel's sigcontext, bionic's and glibc's alike.) */
        const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
        int i;
        t->regs.sp = (mg_addr)m->sp;
        t->regs.pc = (mg_addr)m->pc;
        t->regs.flags = (u32)m->pstate;
        for (i = 0; i < 31; i++) t->regs.r[i] = (mg_addr)m->regs[i];
        t->regs.n = 31;
    }
#else
    (void)ctx;
    t->regs.n = 0;
    t->regs.sp = (mg_addr)&wait_for;
#endif
    sigfillset(&wait_for);
    sigdelset(&wait_for, RESUME_SIGNAL);
    /* (clock_gettime may be called from a handler.) */
    t->regs.stopped_ns = mg_time_monotonic_ns();
    mg_atomic_xchg(&t->stopped, 1);
    while (!t->go_on) sigsuspend(&wait_for);
    mg_atomic_xchg(&t->stopped, 0);
    errno = saved;
}

static void suspend_setup(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_suspend;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigfillset(&sa.sa_mask);
    sigaction(SUSPEND_SIGNAL, &sa, NULL);
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_resume;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(RESUME_SIGNAL, &sa, NULL);
}

bool mg_thread_suspend_ask(mg_thread *t)
{
    if (!t || pthread_equal(t->t, pthread_self())) return false;
    pthread_once(&g_suspend_once, suspend_setup);
    t->go_on = 0;
    return pthread_kill(t->t, SUSPEND_SIGNAL) == 0;
}

bool mg_thread_suspend_wait(mg_thread *t, mg_thread_regs *out)
{
    /* (An interlocked read: the registers were saved before the flag was set.) */
    while (mg_atomic_cas(&t->stopped, 1, 1) != 1) sched_yield();
    *out = t->regs;
    return true;
}

bool mg_thread_suspend(mg_thread *t, mg_thread_regs *out)
{
    memset(out, 0, sizeof(*out));
    return mg_thread_suspend_ask(t) && mg_thread_suspend_wait(t, out);
}

bool mg_thread_resume_ask(mg_thread *t)
{
    if (!t) return false;
    mg_atomic_xchg(&t->go_on, 1);
    return pthread_kill(t->t, RESUME_SIGNAL) == 0;
}

void mg_thread_resume_wait(mg_thread *t)
{
    while (mg_atomic_cas(&t->stopped, 0, 0) != 0) sched_yield();
}

void mg_thread_resume(mg_thread *t)
{
    if (mg_thread_resume_ask(t)) mg_thread_resume_wait(t);
}

void mg_thread_suspend_report(char *out, size_t size) { snprintf(out, size, "registers as the signal's handler found them"); }

/* (x18 is nobody's here: mg_host.h.) */
void mg_thread_set_x18_report(void (*fn)(mg_addr pc, mg_addr x18, mg_addr teb, u32 thread, u32 stops)) { (void)fn; }

/* No hardware breakpoints here (ptrace's, another process's, are no use from inside): see mg_host.h. */
bool mg_breakpoints_available(void) { return false; }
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

/* (Whether it found the thread in guest code is not known here: true means only that it was asked.) */
bool mg_thread_interrupt(mg_thread *t)
{
    if (!t || !g_interrupt_fn) return false;
    mg_atomic_add(&g_interrupts_asked, 1);
    return pthread_kill(t->t, INTERRUPT_SIGNAL) == 0;
}

mg_thread *mg_thread_start(mg_thread_fn fn, void *arg, size_t stack_size, const char *name)
{
    mg_thread *t = (mg_thread *)mg_alloc(sizeof(*t));
    pthread_attr_t a;
    (void)name;
    t->fn = fn;
    t->arg = arg;
    pthread_attr_init(&a);
    if (stack_size) pthread_attr_setstacksize(&a, stack_size < 65536 ? 65536 : stack_size);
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
    pthread_join(t->t, NULL);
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
    pthread_exit(NULL);
}
u32 mg_thread_self_id(void) { return (u32)syscall(SYS_gettid); }
u32 mg_thread_id(const mg_thread *t) { (void)t; return 0; }

int mg_thread_snapshot_id(u32 id, mg_thread_regs *regs, mg_addr *words, int max_words)
{
    (void)id;
    (void)words;
    (void)max_words;
    memset(regs, 0, sizeof(*regs));
    return -1;
}
void mg_thread_yield(void) { sched_yield(); }

void mg_sleep_ns(u64 ns)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ns / 1000000000ull);
    ts.tv_nsec = (long)(ns % 1000000000ull);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) { }
}

int mg_cpu_current(void)
{
    int cpu = sched_getcpu();
    return cpu < 0 ? 0 : cpu;
}

int mg_cpu_count(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
}

#if defined(__arm__)
#include <sys/auxv.h>
/* HWCAP_IDIVT, which qemu-arm sets as the processor it plays has it: not for -cpu cortex-a9, a Surface RT's. */
bool mg_cpu_arm_divide(void) { return (getauxval(AT_HWCAP) & (1ul << 18)) != 0; }
#endif

void mg_lock_init(mg_lock *l) { pthread_mutex_init(&l->m, NULL); }
void mg_lock_acquire(mg_lock *l) { pthread_mutex_lock(&l->m); }
bool mg_lock_try(mg_lock *l) { return pthread_mutex_trylock(&l->m) == 0; }
void mg_lock_release(mg_lock *l) { pthread_mutex_unlock(&l->m); }

void mg_cond_init(mg_cond *c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&c->c, &a);
    pthread_condattr_destroy(&a);
    c->monotonic = true;
}

void mg_cond_wait(mg_cond *c, mg_lock *l) { pthread_cond_wait(&c->c, &l->m); }

bool mg_cond_wait_ns(mg_cond *c, mg_lock *l, u64 ns)
{
    /* A statically initialised condition waits on the realtime clock; one made by mg_cond_init on the monotonic one. */
    struct timespec ts;
    clock_gettime(c->monotonic ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
    ts.tv_sec += (time_t)(ns / 1000000000ull);
    ts.tv_nsec += (long)(ns % 1000000000ull);
    if (ts.tv_nsec >= 1000000000l) { ts.tv_nsec -= 1000000000l; ts.tv_sec++; }
    return pthread_cond_timedwait(&c->c, &l->m, &ts) == 0;
}

void mg_cond_signal(mg_cond *c) { pthread_cond_signal(&c->c); }
void mg_cond_broadcast(mg_cond *c) { pthread_cond_broadcast(&c->c); }

i32 mg_atomic_cas(volatile i32 *p, i32 expect, i32 value) { return __sync_val_compare_and_swap(p, expect, value); }
i32 mg_atomic_add(volatile i32 *p, i32 delta) { return __sync_add_and_fetch(p, delta); }
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST); }
void mg_atomic_fence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
void *mg_atomic_cas_ptr(void *volatile *p, void *expect, void *value) { return __sync_val_compare_and_swap(p, expect, value); }
i64 mg_atomic_cas64(volatile i64 *p, i64 expect, i64 value) { return __sync_val_compare_and_swap(p, expect, value); }

/*
 * SYS_futex takes the kernel's timespec of two longs (on 32-bit ARM its old one, seconds in 32 bits), not the C library's
 * struct timespec: where that has 64-bit seconds on 32-bit ARM (_TIME_BITS=64, which Ubuntu's armhf compiler defines by
 * default), the kernel read the low half of the seconds as the seconds and the high half as the nanoseconds, and every
 * wait shorter than a second ended at once. The seconds are kept to 31 bits.
 */
bool mg_futex_wait(volatile i32 *addr, i32 expect, u64 timeout_ns)
{
    struct { long tv_sec, tv_nsec; } ts;
    u64 sec = timeout_ns / 1000000000ull;
    long r;
    ts.tv_sec = (long)(sec > 0x7FFFFFFFull ? 0x7FFFFFFFull : sec);
    ts.tv_nsec = (long)(timeout_ns % 1000000000ull);
    r = syscall(SYS_futex, addr, 0 /* FUTEX_WAIT */, expect, timeout_ns ? &ts : NULL, NULL, 0);
    return !(r < 0 && errno == ETIMEDOUT);
}

void mg_futex_wake(volatile i32 *addr, bool all)
{
    syscall(SYS_futex, addr, 1 /* FUTEX_WAKE */, all ? 0x7FFFFFFF : 1, NULL, NULL, 0);
}

/*
 * A stack for the thread's faults, of their own (sigaltstack), which the fault handler is taken on (SA_ONSTACK,
 * mg_fault_set_handler). On the thread's own stack the kernel lays the handler's frame below the stack pointer: a fault
 * at the first touch of a page of that stack which is not there -- a goroutine's stack is a piece of Go's heap, whose free
 * pages Go's runtime gives back with madvise (bionic/mg_libc_mem.c) -- has the frame due on that same page, which the
 * kernel cannot write, and the process ended at once, with no word of the core's (exit 139: a Go library's 1000
 * goroutines with 64 KB frames, in 3 of 10 runs). Its lowest page is a guard; it goes with the thread (the key's
 * destructor), or stays with the first one.
 */
enum { FAULT_STACK = 128 * 1024, FAULT_STACK_GUARD = 4096 };
static pthread_key_t g_fault_stack_key;
static pthread_once_t g_fault_stack_once = PTHREAD_ONCE_INIT;
static __thread bool t_fault_stack;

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
    base = (u8 *)mmap(NULL, FAULT_STACK_GUARD + FAULT_STACK, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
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

void mg_thread_stack_bounds(void **lo, void **hi)
{
    pthread_attr_t a;
    void *base = NULL;
    size_t size = 0;
    *lo = *hi = NULL;
    if (pthread_getattr_np(pthread_self(), &a) != 0) return;
    if (pthread_attr_getstack(&a, &base, &size) == 0) {
        *lo = base;
        *hi = (u8 *)base + size;
    }
    pthread_attr_destroy(&a);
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

/* ------------------------------------------------- the guest thread pointer */

/*
 * initial-exec: a fixed offset from the thread pointer in every thread, which is what the emitted load relies on. On
 * x86_64, ARM64 and x86 the stack guard has one too (mg_host.h): the patched reads of the guest's canary load it from
 * there, as they load the thread pointer from g_guest_tp.
 */
static __thread void *g_guest_tp __attribute__((tls_model("initial-exec")));
static __thread mg_addr g_guest_guard __attribute__((tls_model("initial-exec")));

void mg_guest_tp_set(void *tp) { g_guest_tp = tp; }
void *mg_guest_tp_get(void) { return g_guest_tp; }

/* glibc's own thread pointer: where TLS of the initial-exec model is found from (below it on the x86s, above on ARM). */
static char *glibc_tp(void)
{
#if defined(__x86_64__)
    char *tp;
    __asm__ volatile("movq %%fs:0, %0" : "=r"(tp));
    return tp;
#elif defined(__i386__)
    char *tp;
    __asm__ volatile("movl %%gs:0, %0" : "=r"(tp));
    return tp;
#else
    return (char *)__builtin_thread_pointer();
#endif
}

/* The place of one of the two, as mg_host.h says it: glibc's segment (x86) or TPIDR_EL0 (ARM64), and the offset from it. */
static bool slot_where(void *var, u32 *opc2, u32 *offset)
{
    intptr_t off = (intptr_t)((char *)var - glibc_tp());
#if defined(__arm__)
    if (off < 0 || off > 4095) return false;
    *opc2 = 3;
#elif defined(__x86_64__)
    if (off < INT32_MIN || off > INT32_MAX) return false;
    *opc2 = 0x64;
#elif defined(__i386__)
    *opc2 = 0x65;
#elif defined(__aarch64__)
    /* (An ldr's unsigned offset, scaled by eight: what the patched load can reach.) */
    if (off < 0 || off > 32760 || (off & 7)) return false;
    *opc2 = 0;
#else
    (void)off; (void)opc2; (void)offset;
    return false;
#endif
    *offset = (u32)off;
    return true;
}

bool mg_guest_tp_where(u32 *opc2, u32 *offset) { return slot_where(&g_guest_tp, opc2, offset); }

bool mg_guest_guard_where(u32 *opc2, u32 *offset)
{
#if defined(__arm__)
    (void)opc2; (void)offset;
    return false;
#else
    return slot_where(&g_guest_guard, opc2, offset);
#endif
}

void mg_guest_guard_set(mg_addr guard) { g_guest_guard = guard; }

bool mg_guest_scratch_where(u32 *opc2, u32 *offset) { return slot_where(&g_guest_scratch, opc2, offset); }

/* ----------------------------------------------------------------- faults */

static mg_fault_handler g_fault_handler;

static void on_signal(int sig, siginfo_t *si, void *ctx)
{
    mg_fault f;
    memset(&f, 0, sizeof(f));
    f.kind = sig == SIGILL ? MG_FAULT_ILLEGAL : (sig == SIGSEGV || sig == SIGBUS) ? MG_FAULT_ACCESS : MG_FAULT_OTHER;
    /* A trap (bkpt: a compiler's __builtin_trap, Chromium's CHECK) is given the number Windows gives a breakpoint, which the
       core's report names; the other signals keep their own. */
    f.code = sig == SIGTRAP ? 0x80000003u : (u32)sig;
    f.address = (mg_addr)si->si_addr;
    if (sig == SIGSEGV) {
        f.diagnostic_segv_code = si->si_code;
        f.diagnostic_segv_reason = si->si_code == SEGV_MAPERR ? MG_FAULT_SEGV_MAPERR :
                                   si->si_code == SEGV_ACCERR ? MG_FAULT_SEGV_ACCERR : MG_FAULT_SEGV_OTHER;
    }
#if defined(__arm__)
    {
        ucontext_t *uc = (ucontext_t *)ctx;
        f.regs = (mg_addr *)&uc->uc_mcontext.arm_r0;
        f.cpsr = (u32 *)&uc->uc_mcontext.arm_cpsr;
        /* error_code is the fault status register: bit 11 says the access was a write. */
        f.write = (uc->uc_mcontext.error_code & (1u << 11)) != 0;
        f.exec = sig == SIGSEGV && f.address == (uc->uc_mcontext.arm_pc & ~1u);
    }
    if (g_fault_handler && g_fault_handler(&f)) return;
#elif defined(__x86_64__) || defined(__i386__)
    {
        /* The general registers in the instructions' order (mg_host.h), copied out of glibc's and back. */
        ucontext_t *uc = (ucontext_t *)ctx;
        greg_t *g = uc->uc_mcontext.gregs;
#if defined(__x86_64__)
        static const int which[MG_REG_COUNT] = { REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI, REG_R8, REG_R9,
                                                 REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15, REG_RIP };
#else
        static const int which[MG_REG_COUNT] = { REG_EAX, REG_ECX, REG_EDX, REG_EBX, REG_ESP, REG_EBP, REG_ESI, REG_EDI, REG_EIP };
#endif
        mg_addr regs[MG_REG_COUNT];
        u32 flags = (u32)g[REG_EFL];
        int i;
        bool resume;
        for (i = 0; i < MG_REG_COUNT; i++) regs[i] = (mg_addr)g[which[i]];
        f.regs = regs;
        f.cpsr = &flags;
        /* The page fault's error code: bit 1 a write, bit 4 an instruction's fetch. */
        f.write = (g[REG_ERR] & 2) != 0;
        f.exec = sig == SIGSEGV && (g[REG_ERR] & 16) != 0;
        resume = g_fault_handler && g_fault_handler(&f);
        if (resume) {
            for (i = 0; i < MG_REG_COUNT; i++) g[which[i]] = (greg_t)regs[i];
            g[REG_EFL] = (greg_t)flags;
            return;
        }
    }
#elif defined(__aarch64__)
    {
        /* x0..x30, sp and pc are consecutive in the kernel's sigcontext; pstate is a word of its own. */
        ucontext_t *uc = (ucontext_t *)ctx;
        u32 flags = (u32)uc->uc_mcontext.pstate;
        f.regs = (mg_addr *)uc->uc_mcontext.regs;
        f.cpsr = &flags;
        f.exec = sig == SIGSEGV && f.address == (mg_addr)uc->uc_mcontext.pc;
        if (f.kind == MG_FAULT_ACCESS) {
            f.diagnostic_access = si->si_code > 0
                ? mg_aarch64_fault_access(uc->uc_mcontext.__reserved, sizeof(uc->uc_mcontext.__reserved))
                : MG_FAULT_DIAG_UNKNOWN;
        }
        if (g_fault_handler && g_fault_handler(&f)) {
            uc->uc_mcontext.pstate = (uc->uc_mcontext.pstate & ~(u64)0xffffffffu) | flags;
            return;
        }
    }
#else
    (void)ctx;
    if (g_fault_handler && g_fault_handler(&f)) return;
#endif
    /* Not ours: die the way the signal would have. */
    signal(sig, SIG_DFL);
    raise(sig);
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
    /* And a trap, which Android code ends with on purpose: reported where it was, as on the phone, before the process goes. */
    sigaction(SIGTRAP, &sa, NULL);
}

/* ------------------------------------------------------------------- time */

u64 mg_time_monotonic_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
}

u64 mg_time_ticks(void) { return mg_time_monotonic_ns(); }
u64 mg_ticks_ns(u64 ticks) { return ticks; }

u64 mg_time_realtime_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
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

struct mg_file { int fd; };

void *mg_file_map(mg_file *f, u64 offset, size_t size, void **base, size_t *mapped)
{
    u64 aligned = offset & ~(u64)(sysconf(_SC_PAGESIZE) - 1);
    size_t delta = (size_t)(offset - aligned);
    void *v;
    if (!f || !size) return NULL;
    v = mmap(NULL, size + delta, PROT_READ, MAP_SHARED, f->fd, (off_t)aligned);
    if (v == MAP_FAILED) return NULL;
    views_count(size + delta, 1);
    *base = v;
    *mapped = size + delta;
    return (u8 *)v + delta;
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

/* A foreign path's descriptor (mg_host.h: its owner hands over the descriptor plus one); -1 with *err set. */
static int foreign_fd(const char *path, int flags, int kind, int *err)
{
    void *h = mg_foreign_open(path, flags, kind, err);
    return h ? (int)(intptr_t)h - 1 : -1;
}

/* (Files by handle are Windows' alone: an app container's picked files.) */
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
        struct stat st;
        if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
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

void mg_file_close(mg_file *f)
{
    if (!f) return;
    close(f->fd);
    free(f);
}

static int dup_regular(int fd, int *flags, int *error)
{
    struct stat st;
    int status, copy;
    if (fstat(fd, &st) != 0) { *error = errno; return -1; }
    if (!S_ISREG(st.st_mode)) { *error = EOPNOTSUPP; return -1; }
    status = fcntl(fd, F_GETFL);
    if (status < 0) { *error = errno; return -1; }
    if (status & O_PATH) { *error = EOPNOTSUPP; return -1; }
    if (flags) *flags = status;
    copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy < 0) *error = errno;
    return copy;
}

int mg_file_dup_native_regular(mg_file *f, int *error)
{
    if (!f) { *error = EBADF; return -1; }
    return dup_regular(f->fd, NULL, error);
}

mg_file *mg_file_from_native_regular(int fd, int *flags, int *error)
{
    int status, duplicate = dup_regular(fd, &status, error);
    mg_file *f;
    if (duplicate < 0) return NULL;
    f = (mg_file *)mg_alloc(sizeof(*f));
    f->fd = duplicate;
    if (flags) {
        *flags = (status & O_ACCMODE) == O_RDONLY ? MG_O_READ :
                 (status & O_ACCMODE) == O_WRONLY ? MG_O_WRITE : MG_O_READ | MG_O_WRITE;
        if (status & O_APPEND) *flags |= MG_O_APPEND;
    }
    return f;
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
    do r = write(f->fd, buf, n); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_pread(mg_file *f, void *buf, size_t n, u64 offset, int *err)
{
    ssize_t r;
    BEFORE_SYSTEM_WRITE(buf, n);
    do r = pread(f->fd, buf, n, (off_t)offset); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_pwrite(mg_file *f, const void *buf, size_t n, u64 offset, int *err)
{
    ssize_t r;
    do r = pwrite(f->fd, buf, n, (off_t)offset); while (r < 0 && errno == EINTR);
    if (r < 0) SET_ERR();
    return r;
}

i64 mg_file_seek(mg_file *f, i64 offset, int whence, int *err)
{
    off_t r = lseek(f->fd, (off_t)offset, whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : SEEK_END);
    if (r < 0) SET_ERR();
    return (i64)r;
}

bool mg_file_truncate(mg_file *f, u64 size, int *err)
{
    if (ftruncate(f->fd, (off_t)size) != 0) { SET_ERR(); return false; }
    return true;
}

bool mg_file_sync(mg_file *f) { return fsync(f->fd) == 0; }

/*
 * Linux's locks of an open file description (F_OFD_SETLK): each open's own and binding every other, of this process too,
 * as Windows' handles' locks are -- and not let go when another descriptor of the file is closed, as POSIX's per-process
 * locks are. A kernel or emulator without them gets the per-process kind (F_SETLK), which binds other processes only.
 */
#ifndef F_OFD_SETLK
#define F_OFD_GETLK 36
#define F_OFD_SETLK 37
#endif
static int g_ofd = 1;                  /* 1 the OFD kind, 0 the per-process kind once the first was refused */

static int range_lock(int fd, int cmd_ofd, int cmd_process, struct flock *l)
{
    if (g_ofd) {
        l->l_pid = 0;
        if (fcntl(fd, cmd_ofd, l) == 0) return 0;
        if (errno != EINVAL) return -1;
        g_ofd = 0;
    }
    return fcntl(fd, cmd_process, l);
}

static bool file_lock(mg_file *f, u64 offset, u64 length, bool exclusive, bool required, int *err)
{
    struct flock l;
    memset(&l, 0, sizeof(l));
    l.l_type = exclusive ? F_WRLCK : F_RDLCK;
    l.l_whence = SEEK_SET;
    l.l_start = (off_t)offset;
    l.l_len = (off_t)length;
    if ((required ? fcntl(f->fd, F_OFD_SETLK, &l) : range_lock(f->fd, F_OFD_SETLK, F_SETLK, &l)) == 0) return true;
    if (errno == EAGAIN || errno == EACCES) {
        if (err) *err = MG_E_BUSY;
        return false;
    }
    /* (A file system without locks: as if granted.) */
    if (!required && (errno == ENOLCK || errno == EOPNOTSUPP || errno == EINVAL)) return true;
    if (err) *err = errno == EBADF ? MG_E_ACCESS : MG_E_IO;
    return false;
}

bool mg_file_lock(mg_file *f, u64 offset, u64 length, bool exclusive, int *err)
{
    return file_lock(f, offset, length, exclusive, false, err);
}

bool mg_file_lock_required(mg_file *f, int *err)
{
    return file_lock(f, 0, 1, true, true, err);
}

void mg_file_unlock(mg_file *f, u64 offset, u64 length)
{
    struct flock l;
    memset(&l, 0, sizeof(l));
    l.l_type = F_UNLCK;
    l.l_whence = SEEK_SET;
    l.l_start = (off_t)offset;
    l.l_len = (off_t)length;
    range_lock(f->fd, F_OFD_SETLK, F_SETLK, &l);
}

bool mg_file_locked_elsewhere(mg_file *f, u64 offset, u64 length)
{
    struct flock l;
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    l.l_start = (off_t)offset;
    l.l_len = (off_t)length;
    if (range_lock(f->fd, F_OFD_GETLK, F_GETLK, &l) != 0) return false;
    return l.l_type != F_UNLCK;
}

static void fill_stat(const struct stat *s, mg_stat *st)
{
    st->is_dir = S_ISDIR(s->st_mode);
    st->read_only = !st->is_dir && !(s->st_mode & S_IWUSR);
    st->size = (u64)s->st_size;
    st->mtime_ns = (i64)s->st_mtim.tv_sec * 1000000000ll + s->st_mtim.tv_nsec;
    st->atime_ns = (i64)s->st_atim.tv_sec * 1000000000ll + s->st_atim.tv_nsec;
    st->ctime_ns = (i64)s->st_ctim.tv_sec * 1000000000ll + s->st_ctim.tv_nsec;
    st->id = (u64)s->st_ino;
}

static bool regular_id(const struct stat *st, u64 *device, u64 *id)
{
    if (!S_ISREG(st->st_mode)) return false;
    *device = (u64)st->st_dev;
    *id = (u64)st->st_ino;
    return true;
}

bool mg_file_id(mg_file *file, u64 *device, u64 *id)
{
    struct stat st;
    return fstat(file->fd, &st) == 0 && regular_id(&st, device, id);
}

bool mg_path_file_id(const char *path, u64 *device, u64 *id)
{
    struct stat st;
    return !mg_path_is_foreign(path) && lstat(path, &st) == 0 && regular_id(&st, device, id);
}

bool mg_file_same(mg_file *a, mg_file *b)
{
    struct stat x, y;
    return fstat(a->fd, &x) == 0 && fstat(b->fd, &y) == 0 &&
           x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

bool mg_file_stat(mg_file *f, mg_stat *st)
{
    struct stat s;
    if (fstat(f->fd, &s) != 0) return false;
    fill_stat(&s, st);
    return true;
}

bool mg_path_stat(const char *path, mg_stat *st, int *err)
{
    struct stat s;
    if (mg_path_is_foreign(path)) {
        int fd = foreign_fd(path, MG_O_READ, MG_FOREIGN_ANY, err), r;
        if (fd < 0) return false;
        r = fstat(fd, &s);
        if (r != 0) SET_ERR();
        close(fd);
        if (r != 0) return false;
    } else if (stat(path, &s) != 0) {
        SET_ERR();
        return false;
    }
    fill_stat(&s, st);
    return true;
}

bool mg_path_set_times(const char *path, i64 atime_ns, i64 mtime_ns, int *err)
{
    struct timespec ts[2];
    i64 t[2] = { atime_ns, mtime_ns };
    int i, r;
    for (i = 0; i < 2; i++) {
        if (t[i] == MG_TIME_KEEP) {
            ts[i].tv_sec = 0;
            ts[i].tv_nsec = UTIME_OMIT;
        } else {
            ts[i].tv_sec = (time_t)(t[i] / 1000000000ll);
            ts[i].tv_nsec = (long)(t[i] % 1000000000ll);
            if (ts[i].tv_nsec < 0) {
                ts[i].tv_nsec += 1000000000l;
                ts[i].tv_sec--;
            }
        }
    }
    if (mg_path_is_foreign(path)) {
        int fd = foreign_fd(path, MG_O_WRITE, MG_FOREIGN_FILE, err);
        if (fd < 0) {
            if (err && *err == MG_E_ISDIR) {
                *err = 0;
                return true;
            }
            return false;
        }
        r = futimens(fd, ts);
        if (r != 0) SET_ERR();
        close(fd);
        return r == 0;
    }
    if (utimensat(AT_FDCWD, path, ts, 0) != 0) {
        SET_ERR();
        return false;
    }
    return true;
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
    if (unlink(path) != 0) { SET_ERR(); return false; }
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
    struct stat s;
    if (mg_path_is_foreign(path)) return true;
    if (stat(path, &s) != 0) { SET_ERR(); return false; }
    if (S_ISDIR(s.st_mode)) return true;
    if (chmod(path, writable ? (s.st_mode & 07777) | S_IWUSR : (s.st_mode & 07777) & ~(mode_t)(S_IWUSR | S_IWGRP | S_IWOTH)) != 0) {
        SET_ERR();
        return false;
    }
    return true;
}

bool mg_path_list(const char *path, mg_dir_cb cb, void *user, int *err)
{
    DIR *d;
    struct dirent *e;
    bool foreign = mg_path_is_foreign(path);
    if (foreign) {
        /* A foreign directory is read through the descriptor its owner hands over, which the DIR then owns. */
        int fd = foreign_fd(path, MG_O_READ, MG_FOREIGN_DIR, err);
        if (fd < 0) return false;
        d = fdopendir(fd);
        if (!d) {
            SET_ERR();
            close(fd);
            return false;
        }
    } else {
        d = opendir(path);
        if (!d) { SET_ERR(); return false; }
    }
    while ((e = readdir(d)) != NULL) {
        bool is_dir;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        is_dir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) {
            /* (Asked of the directory itself, not by path: a foreign one has no path to ask by.) */
            struct stat s;
            is_dir = fstatat(dirfd(d), e->d_name, &s, 0) == 0 && S_ISDIR(s.st_mode);
        }
        if (foreign) {
            /* Its names were given to its owner as Windows takes them (mg_host.h); the app has them back as it named them. */
            char *name = mg_strdup(e->d_name);
            mg_name_from_host(name);
            cb(name, is_dir, user);
            free(name);
            continue;
        }
        cb(e->d_name, is_dir, user);
    }
    closedir(d);
    return true;
}

/* (Here each entry is asked of the directory, fstatat: what Linux's listing gives is the names alone, and a stat by the
   directory's descriptor costs no lookup of the path.) An entry gone between the two is left out. */
bool mg_path_list_stat(const char *path, mg_dir_stat_cb cb, void *user, int *err)
{
    DIR *d;
    struct dirent *e;
    bool foreign = mg_path_is_foreign(path);
    if (foreign) {
        int fd = foreign_fd(path, MG_O_READ, MG_FOREIGN_DIR, err);
        if (fd < 0) return false;
        d = fdopendir(fd);
        if (!d) {
            SET_ERR();
            close(fd);
            return false;
        }
    } else {
        d = opendir(path);
        if (!d) { SET_ERR(); return false; }
    }
    {
        /* The directory itself first, its id its device's and its inode's. */
        struct stat s;
        mg_stat st;
        if (fstat(dirfd(d), &s) == 0) {
            memset(&st, 0, sizeof(st));
            fill_stat(&s, &st);
            st.size = 0;
            st.id = (u64)s.st_ino ^ ((u64)s.st_dev << 40);
            if (!st.id) st.id = 1;
            cb(".", &st, user);
        }
    }
    while ((e = readdir(d)) != NULL) {
        struct stat s;
        mg_stat st;
        char *name;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (fstatat(dirfd(d), e->d_name, &s, 0) != 0) continue;
        memset(&st, 0, sizeof(st));
        fill_stat(&s, &st);
        if (st.is_dir) st.size = 0;
        name = mg_strdup(e->d_name);
        if (foreign) mg_name_from_host(name);
        cb(name, &st, user);
        free(name);
    }
    closedir(d);
    return true;
}

bool mg_map_open(mg_map *m, const char *path)
{
    struct stat s;
    int fd = mg_path_is_foreign(path) ? foreign_fd(path, MG_O_READ, MG_FOREIGN_FILE, NULL) : open(path, O_RDONLY | O_CLOEXEC);
    void *p;
    memset(m, 0, sizeof(*m));
    if (fd < 0) return false;
    if (fstat(fd, &s) != 0 || s.st_size <= 0) { close(fd); return false; }
    p = mmap(NULL, (size_t)s.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (p == MAP_FAILED) return false;
    m->data = (const u8 *)p;
    m->size = (u64)s.st_size;
    return true;
}

bool mg_path_space(const char *path, u64 *total, u64 *available)
{
    struct statvfs s;
    if (mg_path_is_foreign(path) || statvfs(path, &s) != 0) return false;
    *total = (u64)s.f_blocks * s.f_frsize;
    *available = (u64)s.f_bavail * s.f_frsize;
    return true;
}

void mg_map_close(mg_map *m)
{
    if (m->data) munmap((void *)m->data, (size_t)m->size);
    memset(m, 0, sizeof(*m));
}

/* ---------------------------------------------------------------- sockets
 *
 * Non-blocking BSD sockets. One thread of the host's waits on all of them at
 * once, edge-triggered (epoll with EPOLLET): every change of any socket's
 * state wakes it, and it tells whoever mg_sock_set_notify named. What holds
 * at a given moment is poll()'s answer with no wait.
 */
struct mg_sock {
    int fd;
    int family, type;
};

static int g_watch_fd = -1;
static pthread_once_t g_watch_once = PTHREAD_ONCE_INIT;
static void (*volatile g_sock_notify)(void);
void mg_sock_set_notify(void (*changed)(void)) { g_sock_notify = changed; }

static void *watch_main(void *arg)
{
    struct epoll_event ev[32];
    sigset_t all;
    (void)arg;
    /* (The signals the layer sends are for the app's threads.) */
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, NULL);
    for (;;) {
        int n = epoll_wait(g_watch_fd, ev, 32, -1);
        if (n < 0 && errno != EINTR) {
            mg_err("host: the wait on the sockets failed (errno %d): nobody waiting on a socket is told of a change any more", errno);
            return NULL;
        }
        if (n > 0 && g_sock_notify) g_sock_notify();
    }
}

static void watch_start(void)
{
    pthread_t t;
    pthread_attr_t a;
    g_watch_fd = epoll_create1(EPOLL_CLOEXEC);
    if (g_watch_fd < 0) {
        mg_err("host: epoll_create1 failed (errno %d): nobody waiting on a socket is told of a change", errno);
        return;
    }
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, watch_main, NULL) != 0) mg_err("host: the thread that waits on the sockets could not be started");
    pthread_attr_destroy(&a);
}

static int net_err(int e)
{
    switch (e) {
    case 0: return MG_NE_OK;
    case EBADF: return MG_NE_BADF;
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
        in->sin_family = AF_INET;
        in->sin_port = htons(a->port);
        memcpy(&in->sin_addr, a->addr, 4);
        return sizeof(*in);
    }
    if (a->family == MG_AF_INET6) {
        struct sockaddr_in6 *in6 = (struct sockaddr_in6 *)ss;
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

static mg_sock *sock_wrap(int fd, int family, int type)
{
    mg_sock *k = (mg_sock *)mg_alloc(sizeof(*k));
    struct epoll_event ev;
    pthread_once(&g_watch_once, watch_start);
    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN | EPOLLOUT | EPOLLPRI | EPOLLRDHUP | EPOLLET;
    if (g_watch_fd >= 0) epoll_ctl(g_watch_fd, EPOLL_CTL_ADD, fd, &ev);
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
    fd = socket(af, st | SOCK_NONBLOCK | SOCK_CLOEXEC, protocol);
    if (fd < 0) {
        *err = net_err(errno);
        return NULL;
    }
    if (af == AF_INET6) {
        int off = 0;
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
    }
    return sock_wrap(fd, family, type);
}

static mg_sock *dup_unix_connected(int fd, int expected, int *err)
{
    struct sockaddr_storage local, peer;
    socklen_t local_len = sizeof(local), peer_len = sizeof(peer), type_len;
    struct epoll_event ev;
    mg_sock *k;
    int copy, type;

    copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy < 0) {
        *err = net_err(errno);
        return NULL;
    }
    type_len = sizeof(type);
    if (getsockopt(copy, SOL_SOCKET, SO_TYPE, &type, &type_len) != 0 ||
        getsockname(copy, (struct sockaddr *)&local, &local_len) != 0 ||
        getpeername(copy, (struct sockaddr *)&peer, &peer_len) != 0 ||
        type != expected || local.ss_family != AF_UNIX || peer.ss_family != AF_UNIX) {
        close(copy);
        *err = MG_NE_INVAL;
        return NULL;
    }
    pthread_once(&g_watch_once, watch_start);
    if (g_watch_fd < 0) {
        close(copy);
        *err = MG_NE_IO;
        return NULL;
    }
    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN | EPOLLOUT | EPOLLPRI | EPOLLRDHUP | EPOLLET;
    if (epoll_ctl(g_watch_fd, EPOLL_CTL_ADD, copy, &ev) != 0) {
        *err = net_err(errno);
        close(copy);
        return NULL;
    }
    k = (mg_sock *)mg_alloc(sizeof(*k));
    k->fd = copy;
    k->family = 0;
    k->type = expected == SOCK_STREAM ? MG_SOCK_STREAM : MG_SOCK_SEQPACKET;
    return k;
}

mg_sock *mg_sock_dup_unix_stream(int fd, int *err) { return dup_unix_connected(fd, SOCK_STREAM, err); }
mg_sock *mg_sock_dup_unix_seqpacket(int fd, int *err) { return dup_unix_connected(fd, SOCK_SEQPACKET, err); }

int mg_sock_dup_native_unix_socket(mg_sock *sock, int *error)
{
    int copy;
    if (!sock || sock->family != 0 ||
        (sock->type != MG_SOCK_STREAM && sock->type != MG_SOCK_SEQPACKET)) {
        *error = EOPNOTSUPP;
        return -1;
    }
    copy = fcntl(sock->fd, F_DUPFD_CLOEXEC, 0);
    if (copy < 0) *error = errno;
    return copy;
}

int mg_sock_dup_native_unix_stream(mg_sock *sock, int *error)
{
    if (!sock || sock->family != 0 || sock->type != MG_SOCK_STREAM) {
        *error = EOPNOTSUPP;
        return -1;
    }
    return mg_sock_dup_native_unix_socket(sock, error);
}

void mg_sock_close(mg_sock *k)
{
    if (!k) return;
    if (g_watch_fd >= 0) epoll_ctl(g_watch_fd, EPOLL_CTL_DEL, k->fd, NULL);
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
    int fd = accept4(k->fd, (struct sockaddr *)&ss, &len, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) {
        *err = net_err(errno == EWOULDBLOCK ? EAGAIN : errno);
        return NULL;
    }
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

i32 mg_sock_send(mg_sock *k, const void *buf, u32 n, int flags, const mg_sockaddr *to, int *err)
{
    struct sockaddr_storage ss;
    socklen_t len = 0;
    ssize_t r;
    if (to && !(len = addr_to_native(to, &ss))) {
        *err = MG_NE_AFNOSUPPORT;
        return -1;
    }
    r = sendto(k->fd, buf, n, native_flags(flags) | MSG_NOSIGNAL | MSG_DONTWAIT, to ? (const struct sockaddr *)&ss : NULL, len);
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
    return true;
}

int mg_sock_ready(mg_sock *k)
{
    struct pollfd p;
    int out = 0;
    p.fd = k->fd;
    p.events = POLLIN | POLLOUT | POLLPRI | POLLRDHUP;
    p.revents = 0;
    if (poll(&p, 1, 0) <= 0) return 0;
    if (p.revents & (POLLIN | POLLPRI)) out |= MG_SOCK_IN;
    if (p.revents & POLLOUT) out |= MG_SOCK_OUT;
    if (p.revents & POLLERR) out |= MG_SOCK_ERR;
    if (p.revents & POLLHUP) out |= MG_SOCK_HUP;
    if (p.revents & POLLRDHUP) out |= MG_SOCK_RDHUP;
    return out;
}

int mg_sock_error(mg_sock *k)
{
    int e = 0;
    socklen_t len = sizeof(e);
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
#ifdef SO_REUSEPORT
    case MG_SO_REUSEPORT: return SO_REUSEPORT;
#endif
    case MG_SO_KEEPALIVE: return SO_KEEPALIVE;
    case MG_SO_BROADCAST: return SO_BROADCAST;
    case MG_SO_OOBINLINE: return SO_OOBINLINE;
    case MG_SO_RCVBUF: return SO_RCVBUF;
    case MG_SO_SNDBUF: return SO_SNDBUF;
    case MG_SO_DONTROUTE: return SO_DONTROUTE;
    case MG_SO_LINGER: return SO_LINGER;
    }
    *level = IPPROTO_TCP;
    switch (option) {
    case MG_TCP_NODELAY: return TCP_NODELAY;
    case MG_TCP_KEEPIDLE: return TCP_KEEPIDLE;
    case MG_TCP_KEEPINTVL: return TCP_KEEPINTVL;
    case MG_TCP_KEEPCNT: return TCP_KEEPCNT;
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
    case MG_IPV6_TCLASS: return IPV6_TCLASS;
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
    return true;
}

bool mg_sock_multicast(mg_sock *k, bool join, const mg_sockaddr *group, const mg_sockaddr *iface, u32 index, int *err)
{
    int r;
    if (group->family == MG_AF_INET) {
        struct ip_mreqn m;
        memset(&m, 0, sizeof(m));
        memcpy(&m.imr_multiaddr, group->addr, 4);
        if (iface && iface->family == MG_AF_INET) memcpy(&m.imr_address, iface->addr, 4);
        m.imr_ifindex = (int)index;
        r = setsockopt(k->fd, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof(m));
    } else if (group->family == MG_AF_INET6) {
        struct ipv6_mreq m;
        memset(&m, 0, sizeof(m));
        memcpy(&m.ipv6mr_multiaddr, group->addr, 16);
        m.ipv6mr_interface = index;
        r = setsockopt(k->fd, IPPROTO_IPV6, join ? IPV6_ADD_MEMBERSHIP : IPV6_DROP_MEMBERSHIP, &m, sizeof(m));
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
    case EAI_NODATA: return MG_EAI_NODATA;
#endif
    case EAI_FAMILY: return MG_EAI_FAMILY;
    case EAI_MEMORY: return MG_EAI_MEMORY;
    case EAI_SYSTEM: return MG_EAI_SYSTEM;
    default: return MG_EAI_FAIL;
    }
}

int mg_net_resolve(const char *name, int family, int flags, mg_sockaddr **addrs, int *count, char **canonical)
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

/* The name servers of /etc/resolv.conf, in its order, each once. */
int mg_net_dns_servers(char (*out)[48], int max)
{
    char line[256];
    int n = 0, i;
    FILE *f = fopen("/etc/resolv.conf", "r");
    if (!f) return 0;
    while (n < max && fgets(line, sizeof(line), f)) {
        char addr[64];
        unsigned char probe[16];
        bool seen = false;
        if (sscanf(line, " nameserver %63s", addr) != 1) continue;
        if (inet_pton(AF_INET, addr, probe) != 1 && inet_pton(AF_INET6, addr, probe) != 1) continue;
        for (i = 0; i < n && !seen; i++) seen = !strcmp(out[i], addr);
        if (!seen) mg_strlcpy(out[n++], addr, sizeof(out[0]));
    }
    fclose(f);
    return n;
}

#if defined(__linux__)
int mg_net_dns_exchange(const char *name, int klass, int type, const u8 *query, int length,
                        u8 *answer, int capacity, bool no_retry, int *error)
{
    struct __res_state state = { 0 };
    u8 packet[512];
    int n = -1;
    void *lib = dlopen("libresolv.so.2", RTLD_NOW | RTLD_LOCAL);
    int (*init)(res_state);
    void (*close_state)(res_state);
    int (*make_query)(res_state, int, const char *, int, int, const u8 *, int, const u8 *, u8 *, int);
    int (*send_query)(res_state, const u8 *, int, u8 *, int);
    *error = MG_NE_OPNOTSUPP;
    if (!lib) {
        mg_note_once("network: could not load the host's raw DNS resolver");
        return -1;
    }
    init = dlsym(lib, "__res_ninit");
    close_state = dlsym(lib, "__res_nclose");
    make_query = dlsym(lib, "res_nmkquery");
    if (!make_query) make_query = dlsym(lib, "__res_nmkquery");
    send_query = dlsym(lib, "res_nsend");
    if (!send_query) send_query = dlsym(lib, "__res_nsend");
    if (!init || !close_state || !make_query || !send_query) {
        mg_note_once("network: the host's raw DNS resolver symbols are unavailable");
        goto out;
    }
    *error = MG_NE_IO;
    if (init(&state) != 0) goto out;
    if (no_retry) state.retry = 1;
    if (!query) {
        length = make_query(&state, QUERY, name, klass, type, NULL, 0, NULL, packet, sizeof(packet));
        if (length < 0) {
            *error = MG_NE_MSGSIZE;
            goto close;
        }
        query = packet;
    }
    errno = 0;
    n = send_query(&state, query, length, answer, capacity);
    *error = n < 0 ? (errno ? net_err(errno) : MG_NE_IO) : n > capacity ? MG_NE_MSGSIZE : n < 12 ? MG_NE_IO : MG_NE_OK;
    if (*error != MG_NE_OK) n = -1;
close:
    close_state(&state);
out:
    dlclose(lib);
    return n;
}
#endif

int mg_net_interfaces(mg_netif *out, int max)
{
    struct ifaddrs *list = NULL, *ifa;
    char names[64][IF_NAMESIZE];
    int n = 0, i, probe;
    if (getifaddrs(&list) != 0) return -1;
    probe = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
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
                if (ifa->ifa_flags & IFF_LOOPBACK) f->kind = MG_IF_LOOPBACK;
                else if (!strncmp(ifa->ifa_name, "wl", 2)) f->kind = MG_IF_WIFI;
                else if (!strncmp(ifa->ifa_name, "eth", 3) || !strncmp(ifa->ifa_name, "en", 2)) f->kind = MG_IF_ETHERNET;
                else if (!strncmp(ifa->ifa_name, "rmnet", 5) || !strncmp(ifa->ifa_name, "wwan", 4)) f->kind = MG_IF_CELLULAR;
                else if (!strncmp(ifa->ifa_name, "tun", 3) || !strncmp(ifa->ifa_name, "tap", 3) || !strncmp(ifa->ifa_name, "sit", 3)) f->kind = MG_IF_TUNNEL;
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
        if (ifa->ifa_addr->sa_family == AF_PACKET) {
            const struct sockaddr_ll *ll = (const struct sockaddr_ll *)ifa->ifa_addr;
            if (ll->sll_halen > 0 && ll->sll_halen <= sizeof(f->hw)) {
                memcpy(f->hw, ll->sll_addr, ll->sll_halen);
                f->hw_len = ll->sll_halen;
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

bool mg_host_module_stamp(mg_addr address, u32 *stamp)
{
    (void)address;
    (void)stamp;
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
    (void)free_mb; (void)largest_free_mb; (void)reserved_mb; (void)committed_mb;
    return false;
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

bool mg_host_gpu_memory(void *device, u32 *budget_mb, u32 *used_mb)
{
    (void)device; (void)budget_mb; (void)used_mb;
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

int mg_host_d3d11_hardware_level(void) { return 0; }

void mg_random(void *buf, size_t n)
{
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    size_t got = 0;
    if (fd >= 0) {
        while (got < n) {
            ssize_t r = read(fd, (u8 *)buf + got, n - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        close(fd);
    }
    for (; got < n; got++) ((u8 *)buf)[got] = (u8)rand();
}

void mg_host_print(const char *line)
{
    fputs(line, stderr);
    fputc('\n', stderr);
}

const char *mg_host_name(void)
{
#if defined(__arm__)
    return "linux-arm";
#else
    return "linux";
#endif
}

/* A path's own descriptor plus one, as a foreign path's owner hands one out (mg_host.h): the tests' stand-in of the shell's storage. */
void *mg_host_open_handle(const char *path, int flags, int kind, int *err)
{
    int o = O_RDONLY, fd;
    if (kind == MG_FOREIGN_DIR) {
        o = O_RDONLY | O_DIRECTORY;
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

#endif /* !_WIN32 */
