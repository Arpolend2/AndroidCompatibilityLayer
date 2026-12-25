/*
 * A guest library for the loader's tests: Android code, built with clang for
 * each ABI (tools/build-guest.sh): for armv7a-linux-androideabi once as Thumb
 * and once as ARM, for the others once as it is and once with packed
 * relocations. No NDK is needed -- everything it uses from Android is declared
 * here (and in t_abi.h, what differs between the ABIs) and bound by name when
 * the library is loaded.
 */
#include "t_abi.h"

int printf(const char *, ...);
int snprintf(char *, size_t, const char *, ...);
int sscanf(const char *, const char *, ...);
void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void *memalign(size_t, size_t);
void free(void *);
size_t strlen(const char *);
char *strcpy(char *, const char *);
int strcmp(const char *, const char *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
char *strdup(const char *);
double sin(double);
double pow(double, double);
float sqrtf(float);
double strtod(const char *, char **);
double modf(double, double *);
long lround(double);
float floorf(float);
float ceilf(float);
float truncf(float);
float roundf(float);
float rintf(float);
long lroundf(float);
long lrintf(float);
long long llroundf(float);
double floor(double);
double ceil(double);
double round(double);
long lrint(double);
long long llround(double);
int *__errno(void);
int __android_log_print(int, const char *, const char *, ...);
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
int setjmp(jmp_buf);
void longjmp(jmp_buf, int) __attribute__((noreturn));
int pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
int pthread_mutex_lock(pthread_mutex_t *);
int pthread_mutex_unlock(pthread_mutex_t *);
int pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *);
int pthread_cond_broadcast(pthread_cond_t *);
int pthread_key_create(pthread_key_t *, void (*)(void *));
void *pthread_getspecific(pthread_key_t);
int pthread_setspecific(pthread_key_t, const void *);
int pthread_key_delete(pthread_key_t);
char *initstate(unsigned, char *, size_t);
char *setstate(char *);
long random(void);
int pthread_once(pthread_once_t *, void (*)(void));
int gettid(void);
int open(const char *, int, ...);
int close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int pipe(int[2]);
void *fopen(const char *, const char *);
int fclose(void *);
size_t fwrite(const void *, size_t, size_t, void *);
size_t fread(void *, size_t, size_t, void *);
int fseek(void *, long, int);
long ftell(void *);
char *fgets(char *, int, void *);
int fprintf(void *, const char *, ...);
int unlink(const char *);
char *getenv(const char *);
int __system_property_get(const char *, char *);
void *dlopen(const char *, int);
void *dlsym(void *, const char *);

/* ------------------------------------------------- data and relocations */

static int g_counter = 5;
static const char *const g_names[] = { "zero", "one", "two" };
int t_exported_value = 0x1234;
static int g_ctor_ran;

__attribute__((constructor)) static void ctor(void) { g_ctor_ran = 1234; }

int t_add(int a, int b) { return a + b; }
int *t_counter_ptr(void) { return &g_counter; }
const char *t_name(int i) { return g_names[i]; }
int t_ctor_ran(void) { return g_ctor_ran; }
const char *t_hello(void) { return "hello from guest"; }

/*
 * r9 across calls into the system: AAPCS has a function keep it for its caller, and Android code keeps values there. On
 * iOS every function may change it, so the layer saves it around each call into the host (docs/IOS-ABI.md): a
 * value is put in r9, malloc and free are called through the PLT, and r9 must hold the value after. 1 when it does.
 * 32-bit ARM's alone (r9 is no such register on the other ABIs this library is built for: core/tests/mg_tests.c asks it
 * there only).
 */
#if defined(__arm__)
__attribute__((naked)) int t_r9_kept(void)
{
    __asm__ volatile(
        "push {r4, r5, r9, lr}\n"
        "movw r9, #0x5a5a\n"
        "movt r9, #0xa5c3\n"
        "movs r0, #64\n"
        "bl malloc\n"
        "mov r4, r0\n"
        "bl free\n"
        "movw r1, #0x5a5a\n"
        "movt r1, #0xa5c3\n"
        "movs r0, #0\n"
        "cmp r9, r1\n"
        "it eq\n"
        "moveq r0, #1\n"
        "pop {r4, r5, r9, pc}\n");
}
#endif

/* --------------------------------------------------------- floating point */

/* Arguments and results cross in integer registers (softfp). */
double t_fmul(double a, float b) { return a * b; }
float t_mixed(int a, float b, double c, float d, int e, double f) { return (float)(a + b + c + d + e + f); }
float t_sqrt(float x) { return sqrtf(x); }
double t_sin(double x) { return sin(x); }
double t_pow(double x, double y) { return pow(x, y); }
long t_lround(double x) { return lround(x); }
/*
 * libm's rounding through the PLT, as an app's picture code calls it: Geekbench 5's Hough transform (Horizon Detection)
 * calls lroundf and roundf for 21 angles at every edge pixel. A sum of every result over n values with halves among them
 * (each a multiple of 1/256: the products are exact, whatever the compiler makes of them).
 */
long long t_round_sum(int n)
{
    long long sum = 0;
    int i;
    for (i = 0; i < n; i++) {
        float x = (float)(i - n / 2) * 0.37109375f + 0.25f;
        double d = (double)x * 1.5;
        sum += lroundf(x) * 3 + lrintf(x) * 5 + (long)roundf(x) * 7 + (long)floorf(x) * 11 + (long)ceilf(x) * 13 + (long)truncf(x) * 17
               + (long)rintf(x) * 19 + lround(d) * 23 + lrint(d) * 29 + (long)floor(d) * 31 + (long)ceil(d) * 37 + (long)round(d) * 41
               + llroundf(x) * 43 + llround(d) * 47;
    }
    return sum;
}
double t_modf(double x, double *ip) { return modf(x, ip); }
double t_strtod(const char *s) { return strtod(s, 0); }
/* The host's function pointer, called with softfp arguments. */
double t_call_d(double (*fn)(double, double), double a, double b) { return fn(a, b); }

/* ------------------------------------------------------------- variadics */

int t_format(char *buf, int n) { return snprintf(buf, (size_t)n, "%d %s %.3f %lld %c %x", 42, "str", 3.14159, 1234567890123LL, 'z', 0xBEEF); }

int t_scan(const char *s, int *a, float *f, char *word)
{
    return sscanf(s, "%d %f %15s", a, f, word);
}

static int sum_va(int n, ...)
{
    __builtin_va_list ap;
    int total = 0;
    __builtin_va_start(ap, n);
    while (n--) total += __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return total;
}
int t_sum(void) { return sum_va(6, 1, 2, 3, 4, 5, 6); }

void t_log(void) { __android_log_print(4, "t_basic", "logging %d and %s and %.2f", 7, "text", 2.5); }

/* ---------------------------------------------------- integer arithmetic */

long long t_div64(long long a, long long b) { return a / b; }
long long t_mod64(long long a, long long b) { return a % b; }
unsigned long long t_udiv64(unsigned long long a, unsigned long long b) { return a / b; }
unsigned t_udiv(unsigned a, unsigned b) { return a / b; }
int t_mod(int a, int b) { return a % b; }

/* ---------------------------------------------------------------- memory */

int t_heap(void)
{
    char *a = malloc(100), *b, *c;
    int ok = 1;
    if (!a) return 0;
    memset(a, 0x5A, 100);
    a = realloc(a, 5000);
    if (!a || a[99] != 0x5A) ok = 0;
    b = memalign(64, 300);
    if (!b || ((size_t)b & 63)) ok = 0;
    c = calloc(10, 10);
    if (!c || c[50]) ok = 0;
    free(a);
    free(b);
    free(c);
    a = strdup("duplicate");
    if (!a || strcmp(a, "duplicate")) ok = 0;
    free(a);
    return ok;
}

/* ------------------------------------------------------------- callbacks */

static int by_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int t_sort(void)
{
    int v[64], i;
    unsigned x = 12345;
    for (i = 0; i < 64; i++) {
        x = x * 1103515245u + 12345u;
        v[i] = (int)(x >> 16) % 1000;
    }
    qsort(v, 64, sizeof(int), by_int);
    for (i = 1; i < 64; i++)
        if (v[i - 1] > v[i]) return 0;
    return 1;
}

int t_callback(int (*fn)(int), int v) { return fn(v) + 1; }

/* -------------------------------------------------------- setjmp, errno */

static void jumper(jmp_buf env, int v) { longjmp(env, v); }

int t_setjmp(void)
{
    jmp_buf env;
    volatile int stage = 0;
    int r = setjmp(env);
    if (r == 0) {
        stage = 1;
        jumper(env, 77);
        return -1;
    }
    return stage == 1 ? r : -2;
}

int t_errno(void)
{
    int fd = open("/data/data/does-not-exist/file", 0);
    return fd < 0 ? *__errno() : 0;
}

/* --------------------------------------------------------------- threads */

static pthread_mutex_t g_lock;                 /* PTHREAD_MUTEX_INITIALIZER is all zeros */
static pthread_mutex_t g_rlock = T_RECURSIVE_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static int g_shared, g_go;
static pthread_key_t g_key;
static pthread_once_t g_once;
static int g_once_runs;
static __thread int tls_counter = 100;         /* ELF TLS: read through the thread pointer */
static __thread char tls_text[16] = "tls";

static void once_fn(void) { g_once_runs++; }

static void *worker(void *arg)
{
    int i, n = (int)(long)arg;
    pthread_once(&g_once, once_fn);
    pthread_setspecific(g_key, (void *)(long)(gettid() + 1));
    pthread_mutex_lock(&g_lock);
    while (!g_go) pthread_cond_wait(&g_cond, &g_lock);
    pthread_mutex_unlock(&g_lock);
    for (i = 0; i < n; i++) {
        pthread_mutex_lock(&g_rlock);
        pthread_mutex_lock(&g_rlock);
        g_shared++;
        tls_counter++;
        pthread_mutex_unlock(&g_rlock);
        pthread_mutex_unlock(&g_rlock);
    }
    /* Each thread has its own copies, starting from the initial values. */
    if (tls_counter != 100 + n || tls_text[0] != 't') return (void *)-1L;
    if (pthread_getspecific(g_key) != (void *)(long)(gettid() + 1)) return (void *)-2L;
    return (void *)(long)tls_counter;
}

int t_threads(int threads, int n)
{
    pthread_t t[16];
    int i, bad = 0;
    void *ret;
    if (threads > 16) threads = 16;
    g_shared = 0;
    g_go = 0;
    pthread_key_create(&g_key, 0);
    for (i = 0; i < threads; i++)
        if (pthread_create(&t[i], 0, worker, (void *)(long)n) != 0) return -1;
    pthread_mutex_lock(&g_lock);
    g_go = 1;
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    for (i = 0; i < threads; i++) {
        pthread_join(t[i], &ret);
        if ((long)ret != 100 + n) bad++;
    }
    if (bad || g_once_runs != 1) return -100 - bad;
    return g_shared;
}

/*
 * initstate and setstate (XMEye's libFunSDK.so imports them): an array seeded gives random()'s sequence from that seed,
 * each call answers the array in use before, and an array taken up again goes on where it was left. 0 when so; otherwise
 * which step found it otherwise.
 */
int t_initstate(void)
{
    static char a[64], b[64];
    long x1, x2;
    char *was;
    if (initstate(5, a, 4) != 0) return 1;
    if (!initstate(5, a, sizeof(a))) return 2;
    x1 = random();
    x2 = random();
    initstate(5, a, sizeof(a));
    if (random() != x1) return 3;
    was = initstate(5, b, sizeof(b));
    if (was != a || random() != x1) return 4;
    if (setstate(a) != b || random() != x2) return 5;
    return 0;
}

/*
 * fdsan as Android 10's libc.so has it, found by dlsym as QQ Music's libfd_scan_setter.so finds it: the error level set and
 * told back, a descriptor's owner tag taken only from the tag expected, the tag's parts, and a close with the tag. 0 when
 * so; otherwise which step found it otherwise.
 */
int t_fdsan(void)
{
    void *libc = dlopen("libc.so", 0);
    int (*set_level)(int), (*get_level)(void), (*close_tagged)(int, unsigned long long);
    unsigned long long (*make)(unsigned, unsigned long long), (*owner)(int), (*value)(unsigned long long);
    void (*exchange)(int, unsigned long long, unsigned long long);
    const char *(*type)(unsigned long long);
    unsigned long long tag;
    int was, p[2];
    if (!libc) return 1;
    set_level = (int (*)(int))dlsym(libc, "android_fdsan_set_error_level");
    get_level = (int (*)(void))dlsym(libc, "android_fdsan_get_error_level");
    close_tagged = (int (*)(int, unsigned long long))dlsym(libc, "android_fdsan_close_with_tag");
    make = (unsigned long long (*)(unsigned, unsigned long long))dlsym(libc, "android_fdsan_create_owner_tag");
    owner = (unsigned long long (*)(int))dlsym(libc, "android_fdsan_get_owner_tag");
    value = (unsigned long long (*)(unsigned long long))dlsym(libc, "android_fdsan_get_tag_value");
    exchange = (void (*)(int, unsigned long long, unsigned long long))dlsym(libc, "android_fdsan_exchange_owner_tag");
    type = (const char *(*)(unsigned long long))dlsym(libc, "android_fdsan_get_tag_type");
    if (!set_level || !get_level || !close_tagged || !make || !owner || !value || !exchange || !type) return 2;
    was = set_level(0);
    if (get_level() != 0 || set_level(was) != 0 || get_level() != was) return 3;
    tag = make(3, 0x1234);
    if (tag != ((3ull << 56) | 0x1234) || value(tag) != 0x1234 || type(tag)[0] != 'u') return 4;
    if (pipe(p) != 0) return 5;
    if (owner(p[0]) != 0) return 6;
    exchange(p[0], 0, tag);
    exchange(p[0], 99, 7);
    if (owner(p[0]) != tag) return 7;
    if (close_tagged(p[0], tag) != 0 || owner(p[0]) != 0) return 8;
    close(p[1]);
    return 0;
}

/*
 * A key as bionic makes it: its top bit set, and a value without it -- 0, the index alone -- no key, which
 * pthread_setspecific and pthread_key_delete refuse with EINVAL (22) and pthread_getspecific answers NULL to, the made
 * key's value untouched. 0 when so; otherwise which step found it otherwise.
 */
int t_key_flag(void)
{
    pthread_key_t k;
    int bare, v = 7, w = 9;
    if (pthread_key_create(&k, 0) != 0) return 1;
    if (!((unsigned)k & 0x80000000u)) return 2;
    bare = (int)((unsigned)k & 0x7FFFFFFFu);
    if (pthread_setspecific(k, &v) != 0) return 3;
    if (pthread_setspecific(bare, &w) != 22 || pthread_setspecific(0, &w) != 22) return 4;
    if (pthread_getspecific(bare) != 0 || pthread_getspecific(0) != 0) return 5;
    if (pthread_getspecific(k) != &v) return 6;
    if (pthread_key_delete(bare) != 22) return 7;
    if (pthread_key_delete(k) != 0) return 8;
    return 0;
}

/*
 * TLS_SLOT_APP, slot 2 of the thread pointer's block: the app's own from Android 10 on. Go's runtime keeps its g there,
 * through `mrc p15, 0, rX, c13, c0, 3` as below, when the device says API 29 or later (WhatsApp's libgojni.so). Empty on
 * a thread that has not set it, this one and a new one alike, kept as set, and left alone by what sets errno. 0 when so;
 * otherwise which step found it otherwise. (The thread pointer as each processor's bionic reads it: slot 0 of the block
 * is the block's own address on the x86s, where the segment's base is not to be read otherwise.)
 */
static void **tp_get(void)
{
    void **tp;
#if defined(__arm__)
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
#elif defined(__aarch64__)
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
#elif defined(__x86_64__)
    __asm__ volatile("mov %%fs:0, %0" : "=r"(tp));
#else
    __asm__ volatile("mov %%gs:0, %0" : "=r"(tp));
#endif
    return tp;
}

static int app_slot_steps(int base)
{
    void **tp = tp_get();
    if (tp[2] != 0) return base + 1;
    tp[2] = (void *)(long)(0x51525354 + base);
    if (close(-1) != -1 || *__errno() != 9 /* EBADF */) {
        tp[2] = 0;
        return base + 2;
    }
    if (tp[2] != (void *)(long)(0x51525354 + base)) return base + 3;
    tp[2] = 0;
    return 0;
}

static void *app_slot_thread(void *arg) { return (void *)(long)app_slot_steps((int)(long)arg); }

int t_tls_app_slot(void)
{
    pthread_t t;
    void *ret = (void *)-1L;
    int r = app_slot_steps(10);
    if (r) return r;
    if (pthread_create(&t, 0, app_slot_thread, (void *)20L) != 0) return 30;
    pthread_join(t, &ret);
    return (int)(long)ret;
}

/*
 * What a library's init functions are given, looked at as Go's runtime looks at it when it is loaded as a library:
 * argv, envp right after argv's NULL, and past envp's NULL the auxiliary vector, with the page size and the address of
 * 16 random bytes in it.
 */
static int g_init_argc = -1, g_init_env_after_argv, g_init_pagesz, g_init_random;
static t_word g_init_vdso;

__attribute__((constructor)) static void auxv_probe(int argc, char **argv, char **envp)
{
    const t_word *auxv;
    int n = argc + 1, i;
    g_init_argc = argc;
    g_init_env_after_argv = envp == argv + argc + 1;
    if (!g_init_env_after_argv) return;
    while (argv[n] && n < 16) n++;
    n++;
    auxv = (const t_word *)&argv[n];
    for (i = 0; auxv[i] && i < 64; i += 2) {
        if (auxv[i] == 6) g_init_pagesz = (int)auxv[i + 1];
        if (auxv[i] == 33) g_init_vdso = auxv[i + 1];
        if (auxv[i] == 25 && auxv[i + 1]) {
            const unsigned char *r = (const unsigned char *)(size_t)auxv[i + 1];
            int k, any = 0;
            for (k = 0; k < 16; k++) any |= r[k];
            g_init_random = 1 + (any != 0);
        }
    }
}

int t_init_auxv(void) { return g_init_argc == 1 && g_init_env_after_argv && g_init_pagesz == 4096 && g_init_random == 2; }

int t_tls_get(void) { return tls_counter; }
void t_tls_set(int v) { tls_counter = v; }
int *t_tls_addr(void) { return &tls_counter; }

/* ----------------------------------------------------------------- files */

/*
 * Stopping the world, the way a garbage collector does it: a signal to every
 * thread, whose handler says "stopped" and waits in sigsuspend for the signal
 * that lets it go on. One thread is in a loop that never calls anything, one
 * waits on a semaphore, one sleeps: the three places a thread can be found.
 * (bionic's struct sigaction: the kernel's on the 32-bit ABIs, the flags first
 * on the 64-bit ones; its sem_t, 16 bytes there.)
 */
#if defined(__LP64__)
typedef struct {
    int flags;
    void (*handler)(int, void *, void *);
    t_word mask;
    void (*restorer)(void);
} t_sigaction;
#define T_SIGACTION(handler, mask, flags) { flags, handler, mask, 0 }
typedef struct { unsigned count; int reserved[3]; } t_sem;
#else
typedef struct {
    void (*handler)(int, void *, void *);
    unsigned mask;
    int flags;
    void (*restorer)(void);
} t_sigaction;
#define T_SIGACTION(handler, mask, flags) { handler, mask, flags, 0 }
typedef struct { unsigned count; } t_sem;
#endif
int sigaction(int, const t_sigaction *, t_sigaction *);
int sigsuspend(const t_word *);
int pthread_kill(pthread_t, int);
int sem_init(t_sem *, int, unsigned);
int sem_post(t_sem *);
int sem_wait(t_sem *);
int usleep(unsigned);
struct t_timespec { long tv_sec, tv_nsec; };
int clock_gettime(int, struct t_timespec *);

/* Milliseconds on the monotonic clock: a wait is bounded by this, not by counting sleeps, which may each take a timer tick. */
static long now_ms(void)
{
    struct t_timespec ts;
    clock_gettime(1, &ts);
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

enum { SIG_STOP = 30, SIG_GO = 24 };              /* SIGPWR and SIGXCPU, the two a collector on Android uses */
static t_sem g_idle;
static volatile int g_released, g_spins, g_quit;
/* For each of the three threads: the round it last stopped in, the round it was last let go from, and whether it has ended. */
static volatile int g_stopped_in[3], g_left[3], g_ended[3];
static __thread int tls_stops, tls_index;

static void on_stop(int sig, void *info, void *context)
{
    t_word all_but_go = ~((t_word)1 << (SIG_GO - 1));
    int seen = g_released;
    (void)sig; (void)info; (void)context;
    tls_stops++;
    g_stopped_in[tls_index] = seen + 1;
    while (g_released == seen) sigsuspend(&all_but_go);
    g_left[tls_index] = seen + 1;
}
static void on_go(int sig, void *info, void *context) { (void)sig; (void)info; (void)context; }

static void *spinner(void *arg)
{
    tls_index = (int)(long)arg;
    while (!g_quit) g_spins++;
    g_ended[tls_index] = 1;
    return (void *)(long)tls_stops;
}
static void *waiter(void *arg)
{
    tls_index = (int)(long)arg;
    sem_wait(&g_idle);
    g_ended[tls_index] = 1;
    return (void *)(long)tls_stops;
}
static void *sleeper(void *arg)
{
    tls_index = (int)(long)arg;
    while (!g_quit) usleep(200000);
    g_ended[tls_index] = 1;
    return (void *)(long)tls_stops;
}

/* Which of the three have not reached `value` in `what` after three seconds: bit 0 the running one, bit 1 the waiting one, bit 2 the sleeping one. */
static int laggards(volatile int *what, int value)
{
    long until = now_ms() + 3000;
    int i, mask = 7;
    for (;;) {
        for (i = 0; i < 3; i++)
            if (what[i] == value) mask &= ~(1 << i);
        if (!mask || now_ms() > until) return mask;
        usleep(1000);
    }
}

/*
 * 0, or where it went wrong: 100 + which threads did not stop, 200 + which
 * did not go on, 300 + which did not end (bits as in laggards), 4 the running
 * thread ran on while stopped, 6 it did not run again, 10 + the thread that
 * did not handle every stop itself.
 */
int t_signals(int rounds)
{
    t_sigaction stop = T_SIGACTION(on_stop, ~((t_word)1 << (SIG_GO - 1)), 4 | 0x10000000), go = T_SIGACTION(on_go, ~(t_word)0, 4 | 0x10000000);
    pthread_t t[3];
    void *result;
    int round, i, spins, late;
    sem_init(&g_idle, 0, 0);
    g_quit = g_spins = g_released = 0;
    for (i = 0; i < 3; i++) g_stopped_in[i] = g_left[i] = g_ended[i] = 0;
    if (sigaction(SIG_STOP, &stop, 0) || sigaction(SIG_GO, &go, 0)) return 1;
    if (pthread_create(&t[0], 0, spinner, (void *)0) || pthread_create(&t[1], 0, waiter, (void *)1) || pthread_create(&t[2], 0, sleeper, (void *)2)) return 2;
    for (i = (int)now_ms() + 3000; g_spins < 1000 && (int)now_ms() < i;) usleep(1000);
    if (g_spins < 1000) return 3;
    usleep(20000);                                 /* the other two have reached their waits */
    for (round = 1; round <= rounds; round++) {
        for (i = 0; i < 3; i++)
            if (pthread_kill(t[i], SIG_STOP)) return 5;
        late = laggards(g_stopped_in, round);
        if (late) return 100 + late;
        /* All three have said so; the one that was running must not be. */
        spins = g_spins;
        usleep(3000);
        if (g_spins != spins) return 4;
        g_released++;
        for (i = 0; i < 3; i++)
            if (pthread_kill(t[i], SIG_GO)) return 5;
        late = laggards(g_left, round);
        if (late) return 200 + late;
        for (i = (int)now_ms() + 2000; g_spins == spins && (int)now_ms() < i;) usleep(500);
        if (g_spins == spins) return 6;
    }
    g_quit = 1;
    sem_post(&g_idle);
    late = laggards(g_ended, 1);
    if (late) return 300 + late;
    for (i = 0; i < 3; i++) {
        pthread_join(t[i], &result);
        /* Each handled every stop itself, on its own thread. */
        if ((long)result != rounds) return 10 + i;
    }
    return 0;
}

/*
 * pause: a thread waits in it, with the mask it has, until a handler has run on it, and is told -1 and EINTR (Microsoft
 * OneDrive's libQt.so imports it). A signal the thread has blocked does not end the wait; the next one, which it has
 * not, does. 0, or: 1 nothing was set up, 2 the thread did not reach pause, 3 the blocked signal ended it, 4 the other
 * did not (the thread is left there), 5 its answer was not -1 and EINTR, 6 the handler did not run once, on that thread.
 */
int pause(void);
int sigprocmask(int, const t_word *, t_word *);
static volatile int g_pause_at, g_pause_said, g_pause_errno, g_pause_handled;
static void on_pause_signal(int sig, void *info, void *context)
{
    (void)info; (void)context;
    g_pause_handled += tls_index == 9 && sig == SIG_GO ? 1 : 100;
}
static void *pauser(void *arg)
{
    t_word stop = (t_word)1 << (SIG_STOP - 1);
    tls_index = 9;
    sigprocmask(0 /* SIG_BLOCK */, &stop, 0);
    g_pause_at = 1;
    g_pause_said = pause();
    g_pause_errno = *__errno();
    g_pause_at = 2;
    return arg;
}
int t_pause(void)
{
    t_sigaction on = T_SIGACTION(on_pause_signal, 0, 4 | 0x10000000), was_stop, was_go;
    pthread_t t;
    long until;
    int r = 0;
    g_pause_at = g_pause_handled = g_pause_said = g_pause_errno = 0;
    if (sigaction(SIG_STOP, &on, &was_stop) || sigaction(SIG_GO, &on, &was_go) || pthread_create(&t, 0, pauser, 0)) return 1;
    for (until = now_ms() + 3000; !g_pause_at && now_ms() < until;) usleep(1000);
    if (!g_pause_at) return 2;
    usleep(20000);                                 /* it is in pause */
    if (pthread_kill(t, SIG_STOP)) return 1;
    usleep(50000);
    if (g_pause_at != 1 || g_pause_handled) r = 3;
    if (pthread_kill(t, SIG_GO)) return 1;
    for (until = now_ms() + 3000; g_pause_at != 2 && now_ms() < until;) usleep(1000);
    if (g_pause_at != 2) return r ? r : 4;
    pthread_join(t, 0);
    sigaction(SIG_STOP, &was_stop, 0);
    sigaction(SIG_GO, &was_go, 0);
    if (r) return r;
    if (g_pause_said != -1 || g_pause_errno != 4 /* EINTR */) return 5;
    return g_pause_handled == 1 ? 0 : 6;
}

/*
 * tkill and tgkill by a thread's id, as Mono stops a thread for its collector (Unity's libmono.so: tkill(tid, SIGPWR)): the
 * handler runs on that thread, not on the caller's. 0, or: 1 nothing was set up, 2 the thread did not start, 3 tkill's
 * handler ran on the wrong thread or not at all, 4 tgkill's, 5 tkill by its system call's number, 6 an id no thread has
 * was not ESRCH.
 */
int tkill(int, int);
int tgkill(int, int, int);
int getpid(void);
long syscall(long, ...);
static volatile int g_tk_tid, g_tk_quit, g_tk_handled_on, g_tk_count;
static void on_tk(int sig, void *info, void *context)
{
    (void)sig; (void)info; (void)context;
    g_tk_handled_on = gettid();
    g_tk_count++;
}
static void *tk_thread(void *arg)
{
    g_tk_tid = gettid();
    while (!g_tk_quit) usleep(1000);
    return arg;
}
static int tk_wait(int count)
{
    long until = now_ms() + 3000;
    while (g_tk_count < count && now_ms() < until) usleep(1000);
    return g_tk_count == count && g_tk_handled_on == g_tk_tid;
}
int t_tkill(void)
{
#if defined(__arm__) || defined(__i386__)
    enum { NR_tkill = 238 };
#elif defined(__x86_64__)
    enum { NR_tkill = 200 };
#else
    enum { NR_tkill = 130 };
#endif
    t_sigaction on = T_SIGACTION(on_tk, 0, 4 | 0x10000000), was;
    pthread_t t;
    long until;
    int r = 0;
    g_tk_tid = g_tk_quit = g_tk_handled_on = g_tk_count = 0;
    if (sigaction(SIG_GO, &on, &was) || pthread_create(&t, 0, tk_thread, 0)) return 1;
    for (until = now_ms() + 3000; !g_tk_tid && now_ms() < until;) usleep(1000);
    if (!g_tk_tid) return 2;
    if (tkill(g_tk_tid, SIG_GO) || !tk_wait(1)) r = 3;
    else if (tgkill(getpid(), g_tk_tid, SIG_GO) || !tk_wait(2)) r = 4;
    else if (syscall(NR_tkill, g_tk_tid, SIG_GO) || !tk_wait(3)) r = 5;
    g_tk_quit = 1;
    pthread_join(t, 0);
    sigaction(SIG_GO, &was, 0);
    if (!r && (tkill(g_tk_tid == 32700 ? 32701 : 32700, 0) != -1 || *__errno() != 3)) r = 6;
    return r;
}

/*
 * A wait on a condition ends when the condition is signalled or broadcast, as bionic's does, not before: two threads wait
 * on one condition once each, with no predicate around the wait (as TikTok Lite's libavmdlv2.so waits for its download
 * task's run to end before it releases what the task uses), and the second is sent a signal whose handler runs on it.
 * Neither wait ends for that -- Megler woke every waiter of the condition's word for the signal, and the signalled one's
 * wait ended after its handler (0.1.0.942) -- and both end at the broadcast. 0, or: 1 nothing was set up, 2 the two did
 * not reach their waits, 3 the handler did not run on the signalled thread, 10 + the waits that ended before the broadcast
 * (bit 0 the other one's, bit 1 the signalled one's), 4 a wait that did not end at the broadcast (the threads are left).
 */
static pthread_mutex_t g_cw_lock;
static pthread_cond_t g_cw_cond;
static volatile int g_cw_waiting, g_cw_ended[2], g_cw_tid[2], g_cw_handled, g_cw_handled_on;
static void on_cw(int sig, void *info, void *context)
{
    (void)sig; (void)info; (void)context;
    g_cw_handled_on = gettid();
    g_cw_handled++;
}
static void *cw_waiter(void *arg)
{
    int i = (int)(long)arg;
    g_cw_tid[i] = gettid();
    pthread_mutex_lock(&g_cw_lock);
    g_cw_waiting++;
    pthread_cond_wait(&g_cw_cond, &g_cw_lock);
    g_cw_ended[i] = 1;
    pthread_mutex_unlock(&g_cw_lock);
    return arg;
}
int t_cond_waits_kept(void)
{
    t_sigaction on = T_SIGACTION(on_cw, 0, 4 | 0x10000000), was;
    pthread_t t[2];
    long until;
    int r = 0, early;
    g_cw_waiting = g_cw_handled = g_cw_handled_on = 0;
    g_cw_ended[0] = g_cw_ended[1] = g_cw_tid[0] = g_cw_tid[1] = 0;
    if (sigaction(SIG_GO, &on, &was)) return 1;
    if (pthread_create(&t[0], 0, cw_waiter, (void *)0) || pthread_create(&t[1], 0, cw_waiter, (void *)1)) return 1;
    for (until = now_ms() + 3000; g_cw_waiting < 2 && now_ms() < until;) usleep(1000);
    if (g_cw_waiting < 2) return 2;
    /* (Each let the lock go only in its wait: taken here, both are in it, or a moment from it.) */
    pthread_mutex_lock(&g_cw_lock);
    pthread_mutex_unlock(&g_cw_lock);
    usleep(20000);
    if (pthread_kill(t[1], SIG_GO)) return 1;
    for (until = now_ms() + 2000; !g_cw_handled && now_ms() < until;) usleep(1000);
    if (g_cw_handled != 1 || g_cw_handled_on != g_cw_tid[1]) r = 3;
    usleep(100000);
    early = (g_cw_ended[0] ? 1 : 0) | (g_cw_ended[1] ? 2 : 0);
    if (!r && early) r = 10 + early;
    pthread_mutex_lock(&g_cw_lock);
    pthread_cond_broadcast(&g_cw_cond);
    pthread_mutex_unlock(&g_cw_lock);
    for (until = now_ms() + 3000; !(g_cw_ended[0] && g_cw_ended[1]) && now_ms() < until;) usleep(1000);
    if (!(g_cw_ended[0] && g_cw_ended[1])) return r ? r : 4;
    pthread_join(t[0], 0);
    pthread_join(t[1], 0);
    sigaction(SIG_GO, &was, 0);
    return r;
}

int t_files(const char *dir)
{
    char path[256], line[64];
    void *f;
    int ok = 1, fds[2];
    long size;
    snprintf(path, sizeof(path), "%s/t_basic.txt", dir);
    f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "line %d\n", 1);
    fwrite("second\n", 1, 7, f);
    fclose(f);
    f = fopen(path, "r");
    if (!f) return -2;
    if (!fgets(line, sizeof(line), f) || strcmp(line, "line 1\n")) ok = 0;
    if (!fgets(line, sizeof(line), f) || strcmp(line, "second\n")) ok = 0;
    if (fgets(line, sizeof(line), f)) ok = 0;
    fseek(f, 0, 2);
    size = ftell(f);
    fclose(f);
    if (size != 14) ok = 0;
    unlink(path);
    if (fopen(path, "r")) ok = 0;
    if (pipe(fds) != 0) return -3;
    if (write(fds[1], "pipe", 4) != 4 || read(fds[0], line, 4) != 4 || line[0] != 'p' || line[3] != 'e') ok = 0;
    close(fds[0]);
    close(fds[1]);
    return ok;
}

/*
 * mmap(MAP_FIXED) over this library's own image, as Linux takes one over any mapping (NetEase's libnesec.so maps its own
 * file over its code so): a page of its .bss mapped anonymous comes back zero and writable, and mapped from a file, with
 * the file's bytes. 2, or the negated step that failed.
 */
void *mmap(void *, size_t, int, int, int, long);
int memcmp(const void *, const void *, size_t);
static unsigned char t_image_pages[3 * 4096];

int t_mmap_over_image(const char *dir)
{
    unsigned char *page = (unsigned char *)(((unsigned long)t_image_pages + 4095) & ~4095ul), bytes[4096];
    char path[256];
    int fd, i;
    page[0] = 0x55;
    page[4095] = 0x66;
    if (mmap(page, 4096, 3, 0x32, -1, 0) != page) return -1;                 /* MAP_PRIVATE | MAP_FIXED | MAP_ANONYMOUS */
    if (page[0] || page[4095]) return -2;
    page[1] = 7;
    for (i = 0; i < 4096; i++) bytes[i] = (unsigned char)(i * 7 + 3);
    snprintf(path, sizeof(path), "%s/t_image.bin", dir);
    fd = open(path, 0x241, 0600);                                              /* O_WRONLY | O_CREAT | O_TRUNC */
    if (fd < 0 || write(fd, bytes, sizeof(bytes)) != (long)sizeof(bytes)) return -3;
    close(fd);
    fd = open(path, 0);
    if (fd < 0) return -4;
    if (mmap(page, 4096, 3, 0x12, fd, 0) != page) return -5;                  /* MAP_PRIVATE | MAP_FIXED, the file */
    close(fd);
    unlink(path);
    if (memcmp(page, bytes, sizeof(bytes))) return -6;
    page[2] = 9;                                                               /* a private copy: writable */
    return page[2] == 9 ? 2 : -7;
}

/* /proc/cpuinfo says what the processor has that the ABI's code looks for: NEON on ARM, ASIMD on ARM64, SSE4.2 and SSSE3
   on x86_64 and x86 (what their ABIs promise). 1 when it does. */
#if defined(__aarch64__)
#define CPU_FEATURE "asimd"
#elif defined(__x86_64__)
#define CPU_FEATURE "sse4_2"
#elif defined(__i386__)
#define CPU_FEATURE "ssse3"
#endif

int t_proc(void)
{
    char line[256];
    void *f = fopen("/proc/cpuinfo", "r");
    int found = 0;
    if (!f) return -1;
    while (fgets(line, sizeof(line), f)) {
        int i;
        for (i = 0; line[i]; i++) {
#if defined(__arm__)
            if (line[i] == 'n' && line[i + 1] == 'e' && line[i + 2] == 'o' && line[i + 3] == 'n') found = 1;
#else
            int k;
            for (k = 0; CPU_FEATURE[k] && line[i + k] == CPU_FEATURE[k]; k++) {}
            if (!CPU_FEATURE[k]) found = 1;
#endif
        }
    }
    fclose(f);
    return found;
}

/* The first line of a file, or "" (Facebook reads the kernel's boot UUID). */
static void first_line(const char *path, char *line, int n)
{
    void *f = fopen(path, "r");
    line[0] = 0;
    if (!f) return;
    if (!fgets(line, n, f)) line[0] = 0;
    fclose(f);
}

static int uuid_shaped(const char *s)
{
    int i;
    for (i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return 0;
        } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) {
            return 0;
        }
    }
    return s[36] == '\n';
}

/* The kernel's UUIDs: boot_id the same at every read, uuid another at every read, both shaped as UUIDs. 1 when so. */
int t_boot_id(void)
{
    char a[64], b[64], u1[64], u2[64];
    int i, same = 1, differ = 0;
    first_line("/proc/sys/kernel/random/boot_id", a, sizeof(a));
    first_line("/proc/sys/kernel/random/boot_id", b, sizeof(b));
    first_line("/proc/sys/kernel/random/uuid", u1, sizeof(u1));
    first_line("/proc/sys/kernel/random/uuid", u2, sizeof(u2));
    for (i = 0; i < 37; i++) {
        if (a[i] != b[i]) same = 0;
        if (u1[i] != u2[i]) differ = 1;
    }
    return uuid_shaped(a) && uuid_shaped(u1) && uuid_shaped(u2) && same && differ;
}

/* How many bits a line of hexadecimal groups ("ff", "0000000f,ffffffff") has set, or -1 when it is not one. */
static int mask_bits(const char *s)
{
    int i, bits = 0;
    for (i = 0; s[i] && s[i] != '\n'; i++) {
        int d = s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : s[i] >= 'a' && s[i] <= 'f' ? s[i] - 'a' + 10 : s[i] == ',' ? 0 : -1;
        if (d < 0) return -1;
        for (; d; d >>= 1) bits += d & 1;
    }
    return i && s[i] == '\n' ? bits : -1;
}

/* A processor's place among the others (/sys/devices/system/cpu/cpu<N>/topology, cpu_capacity), which code that spreads
   its threads over the cores reads: the package of the first and of the last processor is every processor there is, as
   a list and as a mask; a core is its one processor; the capacity is the kernel's whole 1024; and the processor after
   the last has no such files. 1 when so. */
int t_cpu_topology(void)
{
    char all[128], line[128], path[96];
    int i, last = 0;
    first_line("/sys/devices/system/cpu/possible", all, sizeof(all));
    if (all[0] != '0') return -1;
    for (i = 0; all[i] && all[i] != '-'; i++) {}
    if (all[i] == '-') {
        for (i++; all[i] >= '0' && all[i] <= '9'; i++) last = last * 10 + (all[i] - '0');
    }
    first_line("/sys/devices/system/cpu/cpu0/topology/core_siblings_list", line, sizeof(line));
    if (strcmp(line, all)) return -2;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/package_cpus_list", last);
    first_line(path, line, sizeof(line));
    if (strcmp(line, all)) return -3;
    first_line("/sys/devices/system/cpu/cpu0/topology/core_siblings", line, sizeof(line));
    if (mask_bits(line) != last + 1) return -4;
    first_line("/sys/devices/system/cpu/cpu0/topology/thread_siblings", line, sizeof(line));
    if (mask_bits(line) != 1) return -5;
    for (i = 0; line[i] != '\n'; i++) {}
    if (line[i - 1] != '1') return -6;
    first_line("/sys/devices/system/cpu/cpu0/topology/thread_siblings_list", line, sizeof(line));
    if (strcmp(line, "0\n")) return -7;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/core_id", last);
    first_line(path, line, sizeof(line));
    snprintf(all, sizeof(all), "%d\n", last);
    if (strcmp(line, all)) return -8;
    first_line("/sys/devices/system/cpu/cpu0/topology/physical_package_id", line, sizeof(line));
    if (strcmp(line, "0\n")) return -9;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpu_capacity", last);
    first_line(path, line, sizeof(line));
    if (strcmp(line, "1024\n")) return -10;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/core_siblings_list", last + 1);
    if (fopen(path, "r")) return -11;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpu_capacity", last + 1);
    if (fopen(path, "r")) return -12;
    if (fopen("/sys/devices/system/cpu/cpu0/topology/no_such_file", "r")) return -13;
    return 1;
}

/* The number a file's first line is, or -1 when the line is not one. */
static long first_number(const char *path)
{
    char line[64];
    int i;
    long n = 0;
    first_line(path, line, sizeof(line));
    for (i = 0; line[i] >= '0' && line[i] <= '9'; i++) n = n * 10 + (line[i] - '0');
    return i && line[i] == '\n' ? n : -1;
}

/* A processor's frequency files (/sys/devices/system/cpu/cpu<N>/cpufreq), as CPU-Z reads them: the lowest and the highest
   frequency of the processor and of its policy, the frequency now within them, and the governor, a word that agrees with
   them -- "performance" is the kernel's name for a frequency kept at the policy's highest -- the same for the first and
   the last processor; the processor after the last has no such files, and no processor a leaf that is not one of these.
   1 when so. */
int t_cpu_freq(void)
{
    char all[128], line[64], path[96];
    int i, last = 0, cpu;
    first_line("/sys/devices/system/cpu/possible", all, sizeof(all));
    for (i = 0; all[i] && all[i] != '-'; i++) {}
    if (all[i] == '-') {
        for (i++; all[i] >= '0' && all[i] <= '9'; i++) last = last * 10 + (all[i] - '0');
    }
    for (cpu = 0; cpu <= last; cpu += last ? last : 1) {
        long lowest, highest, low, high, now;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_min_freq", cpu);
        lowest = first_number(path);
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", cpu);
        highest = first_number(path);
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_min_freq", cpu);
        low = first_number(path);
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", cpu);
        high = first_number(path);
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", cpu);
        now = first_number(path);
        if (lowest <= 0 || lowest > low || low > now || now > high || high > highest) return -1;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_governor", cpu);
        first_line(path, line, sizeof(line));
        if (strcmp(line, "performance\n")) return -2;
        if (now != high) return -3;
    }
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_governor", last + 1);
    if (fopen(path, "r")) return -4;
    if (fopen("/sys/devices/system/cpu/cpu0/cpufreq/no_such_file", "r")) return -5;
    return 1;
}

/* A line of /proc/self/status that starts with `key`, as the kernel writes it ("VmHWM:\t    1234 kB"): its number of
   kB, or -1. */
static long status_kb(const char *key)
{
    char line[256];
    void *f = fopen("/proc/self/status", "r");
    long kb = -1;
    if (!f) return -1;
    while (kb < 0 && fgets(line, sizeof(line), f)) {
        int i = 0;
        long n = 0;
        while (key[i] && line[i] == key[i]) i++;
        if (key[i] || line[i] != ':') continue;
        i++;
        while (line[i] == ' ' || line[i] == '\t') i++;
        if (line[i] < '0' || line[i] > '9') continue;
        while (line[i] >= '0' && line[i] <= '9') n = n * 10 + (line[i++] - '0');
        if (line[i] == ' ' && line[i + 1] == 'k' && line[i + 2] == 'B') kb = n;
    }
    fclose(f);
    return kb;
}

/* /proc/self/status's memory lines, as Google Play services' memory metric reads them: VmHWM, VmRSS, VmPeak, VmSize
   and VmSwap there, the high-water mark not below the resident size, the peak not below the size. 1 when so. */
int t_proc_status(void)
{
    long hwm = status_kb("VmHWM"), rss = status_kb("VmRSS"), peak = status_kb("VmPeak"), size = status_kb("VmSize");
    return hwm >= 0 && rss >= 0 && hwm >= rss && peak >= size && size >= 0 && status_kb("VmSwap") == 0;
}

/* /proc/self/statm, the process's sizes in pages, as 2GIS's updater reads it: seven numbers on one line, the resident
   size not above the size (0 on a host that does not say its memory, as status's are). 1 when so. */
int t_proc_statm(void)
{
    char text[160];
    unsigned long v[7];
    int fd = open("/proc/self/statm", 0), got, n = 0, i = 0;
    if (fd < 0) return 0;
    got = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (got <= 0) return 0;
    text[got] = 0;
    while (n < 7 && text[i] >= '0' && text[i] <= '9') {
        unsigned long x = 0;
        while (text[i] >= '0' && text[i] <= '9') x = x * 10 + (unsigned long)(text[i++] - '0');
        v[n++] = x;
        if (text[i] == ' ') i++;
    }
    return n == 7 && text[i] == '\n' && v[1] <= v[0];
}

/* /proc/<its own pid>/status and /proc/thread-self/status, which are /proc/self's on Linux (Tuya's security library reads
   the first): 1 when both open and say the process's pid on their Pid line. */
int getpid(void);
int strncmp(const char *, const char *, size_t);
int t_proc_pid(void)
{
    static const char *const formats[2] = { "/proc/%d/status", "/proc/thread-self/status" };
    char path[64], line[256];
    int pid = getpid(), found = 0, k;
    for (k = 0; k < 2; k++) {
        void *f;
        snprintf(path, sizeof(path), formats[k], pid);
        f = fopen(path, "r");
        if (!f) return 0;
        while (fgets(line, sizeof(line), f)) {
            int i = 5, n = 0;
            if (strncmp(line, "Pid:\t", 5)) continue;
            while (line[i] >= '0' && line[i] <= '9') n = n * 10 + (line[i++] - '0');
            if (n == pid) found++;
        }
        fclose(f);
    }
    return found == 2;
}

/* /proc/self/smaps, as Instagram reads it for the page size: the first "KernelPageSize:" line's number of kB (4), or -1. */
int t_smaps(void)
{
    char line[256];
    void *f = fopen("/proc/self/smaps", "r");
    int size = -1;
    if (!f) return -1;
    while (size < 0 && fgets(line, sizeof(line), f)) {
        const char *key = "KernelPageSize:";
        int i = 0, n = 0;
        while (key[i] && line[i] == key[i]) i++;
        if (key[i]) continue;
        while (line[i] == ' ') i++;
        while (line[i] >= '0' && line[i] <= '9') n = n * 10 + (line[i++] - '0');
        if (line[i] == ' ' && line[i + 1] == 'k' && line[i + 2] == 'B') size = n;
    }
    fclose(f);
    return size;
}

int t_props(void)
{
    char value[92];
    return __system_property_get("ro.build.version.sdk", value) > 0 && getenv("HOME") != 0 ? (value[0] - '0') * 10 + (value[1] - '0') : -1;
}

int t_dl(void)
{
    void *self = dlopen("libc.so", 0);
    int (*len)(const char *) = self ? dlsym(self, "strlen") : 0;
    return len ? len("four") : -1;
}

/*
 * The system's libraries that are not here, opened by name as an app asks whether they are: not found, as on a phone without
 * them -- Vulkan, and the Neural Networks API, which TensorFlow Lite took to be there once its library opened and called a
 * function of it that was not (Transit, 0.1.0.677). 0, or which was opened.
 */
int t_dl_absent(void)
{
    if (dlopen("libneuralnetworks.so", 0)) return 1;
    if (dlopen("libvulkan.so", 0)) return 2;
    return dlopen("libandroid.so", 0) ? 0 : 3;
}

/*
 * The linker's entry points that Android 8's libdl.so calls, looked up in libdl.so as Facebook's apps look them up (Instagram's
 * __loader_dlopen): a library opened and a function found with a caller's address, and a library that is not there refused
 * with an error to read.
 */
int t_loader_dl(void)
{
    void *dl = dlopen("libdl.so", 0), *libc;
    void *(*open_as)(const char *, int, const void *) = dl ? dlsym(dl, "__loader_dlopen") : 0;
    void *(*sym_as)(void *, const char *, const void *) = dl ? dlsym(dl, "__loader_dlsym") : 0;
    char *(*error)(void) = dl ? dlsym(dl, "__loader_dlerror") : 0;
    int (*len)(const char *);
    if (!open_as || !sym_as || !error) return -1;
    libc = open_as("libc.so", 0, (const void *)t_loader_dl);
    len = libc ? sym_as(libc, "strlen", (const void *)t_loader_dl) : 0;
    if (!len) return -2;
    if (open_as("libno-such-thing.so", 0, (const void *)t_loader_dl) || !error()) return -3;
    return len("seven");
}

/*
 * A frame far bigger than a page, written at its far end first. Nothing in
 * Android code feels its way down a stack, and a host that hands a stack out
 * page by page (Windows) must have handed all of it out beforehand. (The
 * array's address is given to an empty asm, which makes the array the frame's,
 * whole: without it clang -O2 splits it into the three bytes written, a frame
 * of a few bytes -- none on x86_64, where they sit below the stack pointer.)
 */
__attribute__((noinline)) static int big_frame(int seed)
{
    volatile unsigned char buf[300 * 1024];
    __asm__ volatile("" : : "r"((const void *)buf) : "memory");
    buf[0] = (unsigned char)seed;
    buf[sizeof(buf) - 1] = (unsigned char)(seed + 1);
    buf[150000] = 7;
    return buf[0] + buf[sizeof(buf) - 1] + buf[150000];
}

static void *big_frame_thread(void *arg) { return (void *)(long)big_frame((int)(long)arg); }

/* 2 * (seed + seed + 1 + 7): once on the calling thread and once on a new one. */
int t_big_frame(int seed)
{
    pthread_t t;
    void *result = 0;
    int here = big_frame(seed);
    if (pthread_create(&t, 0, big_frame_thread, (void *)(long)seed) != 0) return -1;
    pthread_join(t, &result);
    return here + (int)(long)result;
}

/*
 * Memory mapped and unmapped the way an allocator does it: a megabyte and a
 * bit, the end unmapped first to line the block up, the rest when it is done
 * with. Four thousand times is more than a 32-bit process has addresses for
 * unless each block's addresses really come back. 0, or the round it failed at.
 */
void *mmap(void *, size_t, int, int, int, long);
int munmap(void *, size_t);

int t_map_pieces(int rounds)
{
    const size_t want = 1024 * 1024, extra = 15 * 4096;
    int i;
    for (i = 1; i <= rounds; i++) {
        unsigned char *p = mmap(0, want + extra, 3, 0x22, -1, 0);
        if (p == (unsigned char *)-1) return i;
        if (munmap(p + want, extra) != 0) return -i;
        p[0] = (unsigned char)i;
        p[want - 1] = (unsigned char)(i + 1);
        if (p[0] != (unsigned char)i || munmap(p, want) != 0) return -i;
    }
    return 0;
}

/*
 * libt_dep.so loaded where this asks, as Chromium's linker has its library loaded (android_dlopen_ext,
 * ANDROID_DLEXT_RESERVED_ADDRESS): into a range it reserved, the image at the range's start. A range too small is refused
 * with a reason that says so, and nothing is loaded; the whole range unmapped afterwards leaves the library, as Chromium
 * unmaps what its library did not use; asked for again, the library is given as it is. 7, or the negated step that failed.
 * Run before anything else loads libt_dep.so.
 */
typedef struct {
    unsigned long long flags;
    void *reserved_addr;
    size_t reserved_size;
    int relro_fd, library_fd;
    long long library_fd_offset;
    void *library_namespace;
} android_dlextinfo;
void *android_dlopen_ext(const char *, int, const android_dlextinfo *);
char *dlerror(void);
char *strstr(const char *, const char *);
int memcmp(const void *, const void *, size_t);

int t_dlext(void)
{
    const size_t size = 4 << 20;
    unsigned char *range = mmap(0, size, 0, 0x22, -1, 0);
    android_dlextinfo x;
    void *lib;
    int (*twice)(int, int);
    const char *err;
    if (range == (unsigned char *)-1) return -1;
    memset(&x, 0, sizeof(x));
    x.flags = 1;                                     /* ANDROID_DLEXT_RESERVED_ADDRESS */
    x.reserved_addr = range;
    x.reserved_size = 4096;
    x.relro_fd = x.library_fd = -1;
    if (android_dlopen_ext("libt_dep.so", 0, &x) != 0) return -2;
    err = dlerror();
    if (!err || !strstr(err, "reserved space")) return -3;
    x.reserved_size = size;
    lib = android_dlopen_ext("libt_dep.so", 0, &x);
    if (!lib) return -4;
    twice = (int (*)(int, int))dlsym(lib, "d_add_twice");
    if (!twice || (unsigned char *)twice < range || (unsigned char *)twice >= range + size || memcmp(range, "\177ELF", 4) != 0) return -5;
    if (munmap(range, size) != 0 || twice(1, 2) != 5) return -6;
    x.flags = 2;                                     /* ANDROID_DLEXT_RESERVED_ADDRESS_HINT, somewhere else */
    x.reserved_addr = range + size;
    if (android_dlopen_ext("libt_dep.so", 0, &x) != lib) return -7;
    return 7;
}

/*
 * What Chromium's and Firefox's libraries take of bionic besides functions, and the small functions its headers make
 * calls of: a time past 2038 through time64.h, the IPv6 constants, CPU_COUNT, CMSG_NXTHDR, sysinfo, getopt's globals.
 * 6, or the negated step that failed. (time64.h is the 32-bit ABIs' alone: on the 64-bit ones time_t is 64 bits, and
 * the time is gmtime_r's and timegm's. A cmsghdr's length is a size_t: 12 bytes of header on the 32-bit ABIs, 16 on the
 * 64-bit ones.)
 */
typedef struct { int sec, min, hour, mday, mon, year, wday, yday, isdst; long gmtoff; const char *zone; } t_tm;
typedef struct { void *name; unsigned namelen; void *iov; size_t iovlen; void *control; size_t controllen; int flags; } t_msghdr;
#if defined(__LP64__)
t_tm *gmtime_r(const long *, t_tm *);
long timegm(t_tm *);
#define gmtime64_r gmtime_r
#define timegm64 timegm
#else
t_tm *gmtime64_r(const long long *, t_tm *);
long long timegm64(t_tm *);
#endif
int __sched_cpucount(size_t, const void *);
unsigned char *__cmsg_nxthdr(t_msghdr *, unsigned char *);
int sysinfo(t_word *);
extern const unsigned char in6addr_any[16], in6addr_loopback[16];
extern int optind;

int t_libc_more(void)
{
#if defined(__LP64__)
    long t = 4102444800L;                            /* 2100-01-01 00:00:00 UTC */
#else
    long long t = 4102444800LL;                      /* 2100-01-01 00:00:00 UTC */
#endif
    t_tm tm;
    unsigned char set[8] = { 0xB1, 0, 0, 0, 0, 0, 0, 0x80 };
#if defined(__LP64__)
    unsigned control[8] = { 16, 0, 1, 1, 16, 0, 1, 1 };
#else
    unsigned control[8] = { 16, 1, 1, 0, 16, 1, 1, 0 };
#endif
    t_msghdr m;
    t_word info[16];
    int i;
    memset(&tm, 0, sizeof(tm));
    if (!gmtime64_r(&t, &tm) || tm.year != 200 || tm.mon != 0 || tm.mday != 1 || tm.hour != 0 || timegm64(&tm) != t) return -1;
    for (i = 0; i < 15; i++)
        if (in6addr_any[i] || in6addr_loopback[i]) return -2;
    if (in6addr_any[15] != 0 || in6addr_loopback[15] != 1) return -2;
    if (__sched_cpucount(sizeof(set), set) != 5) return -3;
    memset(&m, 0, sizeof(m));
    m.control = control;
    m.controllen = sizeof(control);
    if (__cmsg_nxthdr(&m, (unsigned char *)control) != (unsigned char *)&control[4] || __cmsg_nxthdr(&m, (unsigned char *)&control[4]) != 0) return -4;
    memset(info, 0xFF, sizeof(info));
    if (sysinfo(info) != 0 || info[4] == 0 || info[5] > info[4] || (unsigned)info[13] != 1) return -5;   /* totalram, freeram, mem_unit */
    if (optind != 1) return -6;
    return 6;
}

/*
 * Shared memory, as Chromium copies its library's RELRO and Firefox talks to itself: ASharedMemory (libandroid) and
 * memfd_create (libc). Mapped, written and unmapped, what was written is there for the next mapping; its protection,
 * once narrowed, bounds every later mapping and is never widened again. 9, or the negated step that failed.
 */
int ASharedMemory_create(const char *, size_t);
size_t ASharedMemory_getSize(int);
int ASharedMemory_setProt(int, int);
int memfd_create(const char *, unsigned);
int ftruncate(int, long);
long lseek(int, long, int);

int t_shm(void)
{
    int fd = ASharedMemory_create("t_shm", 8192), m;
    unsigned char *p, *q;
    char back[4] = { 0 };
    if (fd < 0 || ASharedMemory_getSize(fd) != 8192) return -1;
    p = mmap(0, 8192, 3, 1, fd, 0);                  /* PROT_READ | PROT_WRITE, MAP_SHARED */
    if (p == (unsigned char *)-1 || p[100] != 0) return -2;
    p[100] = 77;
    if (munmap(p, 8192) != 0) return -3;
    if (ASharedMemory_setProt(fd, 1) != 0) return -4;  /* PROT_READ */
    if (mmap(0, 8192, 3, 1, fd, 0) != (void *)-1) return -5;
    q = mmap(0, 8192, 1, 1, fd, 0);
    if (q == (unsigned char *)-1 || q[100] != 77 || munmap(q, 8192) != 0) return -6;
    if (ASharedMemory_setProt(fd, 3) == 0) return -7;
    close(fd);
    m = memfd_create("t_memfd", 1);
    if (m < 0 || ftruncate(m, 100) != 0 || write(m, "abc", 3) != 3 || lseek(m, 0, 0) != 0) return -8;
    if (read(m, back, 3) != 3 || back[0] != 'a' || back[2] != 'c' || lseek(m, 98, 0) != 98 || write(m, "xyz", 3) != 2) return -9;
    close(m);
    return 9;
}

/*
 * Two mappings of one region of shared memory are the same memory, as Chromium's Mojo maps a data pipe's region in the
 * writer and again in the reader: what one view writes the other reads at once, and so does read() on the descriptor;
 * what pwrite() writes both views see; a view outlives the other's munmap and the descriptor's close. The same for a
 * memfd sized by ftruncate. 6, or the negated step that failed.
 */
long pwrite(int, const void *, size_t, long);
long pread(int, void *, size_t, long);

int t_shm_views(void)
{
    int fd = ASharedMemory_create("t_shm_views", 16384), m;
    unsigned char *a, *b;
    char back[2] = { 0 };
    if (fd < 0) return -1;
    a = mmap(0, 16384, 3, 1, fd, 0);                  /* PROT_READ | PROT_WRITE, MAP_SHARED */
    b = mmap(0, 16384, 1, 1, fd, 0);                  /* PROT_READ */
    if (a == (unsigned char *)-1 || b == (unsigned char *)-1 || a == b) return -2;
    a[5000] = 42;
    if (b[5000] != 42 || pread(fd, back, 1, 5000) != 1 || back[0] != 42) return -3;
    if (pwrite(fd, "Q", 1, 16000) != 1 || a[16000] != 'Q' || b[16000] != 'Q') return -4;
    munmap(a, 16384);
    close(fd);
    if (b[5000] != 42 || b[16000] != 'Q') return -5;
    munmap(b, 16384);
    m = memfd_create("t_shm_views2", 1);
    if (m < 0 || ftruncate(m, 8192) != 0) return -6;
    a = mmap(0, 8192, 3, 1, m, 0);
    b = mmap(0, 8192, 3, 1, m, 0);
    if (a == (unsigned char *)-1 || b == (unsigned char *)-1) return -6;
    b[8191] = 7;
    if (a[8191] != 7) return -6;
    munmap(a, 8192);
    munmap(b, 8192);
    close(m);
    return 6;
}

/*
 * ashmem as libcutils drives it (Chromium has a copy): /dev/ashmem opened, named and sized by ioctl, mapped; a region is
 * ashmem's character device, with /dev/ashmem's device number, which is how that code knows one -- a region from
 * ASharedMemory_create too; its protection mask through ioctl, narrowed and then binding mmap. And memfd's seals: one
 * against writing takes PROT_WRITE away. 10, or the negated step that failed. (ASHMEM_SET_SIZE and ASHMEM_SET_PROT_MASK
 * carry the size of a size_t and a long in their numbers: 4 on the 32-bit ABIs, 8 on the 64-bit ones.)
 */
int ioctl(int, unsigned, ...);
int fcntl(int, int, ...);
int fstat(int, void *);
int stat(const char *, void *);

/* struct stat as words of an array, laid out as bionic's of each processor: its st_mode, st_rdev's low word and st_size's. */
#if defined(__x86_64__)
enum { ST_WORDS = 36, ST_MODE = 6, ST_RDEV = 10, ST_SIZE = 12 };
#elif defined(__i386__)
enum { ST_WORDS = 32, ST_MODE = 4, ST_RDEV = 8, ST_SIZE = 11 };   /* (a long long is 4-aligned there) */
#else
enum { ST_WORDS = 32, ST_MODE = 4, ST_RDEV = 8, ST_SIZE = 12 };
#endif
enum { ASHMEM_SET_SIZE = 0x40007703 | (int)sizeof(size_t) << 16, ASHMEM_SET_PROT_MASK = 0x40007705 | (int)sizeof(long) << 16 };

int t_ashmem(void)
{
    unsigned st[ST_WORDS], dev_rdev;
    int fd = open("/dev/ashmem", 2), shm, m;           /* O_RDWR */
    unsigned char *p;
    char name[256];
    if (fd < 0) return -1;
    if (ioctl(fd, 0x41007701, "t_ashmem") != 0 || ioctl(fd, ASHMEM_SET_SIZE, 4096) != 0 || ioctl(fd, 0x7704) != 4096) return -2;
    if (ioctl(fd, 0x81007702, name) != 0 || strcmp(name, "t_ashmem") != 0) return -3;
    if (stat("/dev/ashmem", st) != 0 || (st[ST_MODE] & 0170000) != 0020000 || !st[ST_RDEV]) return -4;     /* S_IFCHR, st_rdev */
    dev_rdev = st[ST_RDEV];
    if (fstat(fd, st) != 0 || (st[ST_MODE] & 0170000) != 0020000 || st[ST_RDEV] != dev_rdev) return -5;
    p = mmap(0, 4096, 3, 1, fd, 0);
    if (p == (unsigned char *)-1) return -6;
    p[7] = 9;
    munmap(p, 4096);
    if (ioctl(fd, 0x7706) != 7 || ioctl(fd, ASHMEM_SET_PROT_MASK, 1) != 0 || ioctl(fd, 0x7706) != 1 || ioctl(fd, ASHMEM_SET_PROT_MASK, 3) == 0) return -7;
    p = mmap(0, 4096, 1, 1, fd, 0);
    if (p == (unsigned char *)-1 || p[7] != 9 || mmap(0, 4096, 3, 1, fd, 0) != (void *)-1) return -8;
    munmap(p, 4096);
    close(fd);
    shm = ASharedMemory_create("t_ashmem2", 4096);
    if (shm < 0 || fstat(shm, st) != 0 || st[ST_RDEV] != dev_rdev || ioctl(shm, 0x7704) != 4096) return -9;
    close(shm);
    m = memfd_create("t_seals", 2);                           /* MFD_ALLOW_SEALING */
    if (m < 0 || ftruncate(m, 4096) != 0 || fcntl(m, 1034) != 0 || fcntl(m, 1033, 0x10) != 0 || fcntl(m, 1034) != 0x10 ||
        mmap(0, 4096, 3, 1, m, 0) != (void *)-1)
        return -10;
    close(m);
    return 10;
}

/*
 * Surface control (Android 10's ASurfaceControl, libandroid), as Chromium asks for it: by dlsym, every function there; no
 * layer can be made (no system compositor), a transaction can, and a buffer's fence given to it is closed, as a
 * transaction that took it would close it. 4, or the negated step that failed.
 */
int t_surface_control(void)
{
    static const char *const names[] = {
        "ASurfaceControl_createFromWindow", "ASurfaceControl_create", "ASurfaceControl_release", "ASurfaceTransaction_create",
        "ASurfaceTransaction_delete", "ASurfaceTransaction_apply", "ASurfaceTransaction_setOnComplete", "ASurfaceTransaction_reparent",
        "ASurfaceTransaction_setVisibility", "ASurfaceTransaction_setZOrder", "ASurfaceTransaction_setBuffer",
        "ASurfaceTransaction_setGeometry", "ASurfaceTransaction_setBufferTransparency", "ASurfaceTransaction_setDamageRegion",
        "ASurfaceTransaction_setBufferDataSpace", "ASurfaceTransaction_setHdrMetadata_cta861_3",
        "ASurfaceTransaction_setHdrMetadata_smpte2086", "ASurfaceTransactionStats_getPresentFenceFd",
        "ASurfaceTransactionStats_getLatchTime", "ASurfaceTransactionStats_getASurfaceControls",
        "ASurfaceTransactionStats_releaseASurfaceControls", "ASurfaceTransactionStats_getPreviousReleaseFenceFd",
    };
    void *android = dlopen("libandroid.so", 0), *t;
    void *(*from_window)(void *, const char *), *(*create)(void);
    void (*set_buffer)(void *, void *, void *, int), (*del)(void *);
    int fds[2];
    unsigned i;
    if (!android) return -1;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (!dlsym(android, names[i])) return -1;
    from_window = (void *(*)(void *, const char *))dlsym(android, "ASurfaceControl_createFromWindow");
    if (from_window(0, "t") != 0) return -2;
    create = (void *(*)(void))dlsym(android, "ASurfaceTransaction_create");
    set_buffer = (void (*)(void *, void *, void *, int))dlsym(android, "ASurfaceTransaction_setBuffer");
    del = (void (*)(void *))dlsym(android, "ASurfaceTransaction_delete");
    t = create();
    if (!t || pipe(fds) != 0) return -3;
    set_buffer(t, 0, 0, fds[0]);
    if (close(fds[0]) != -1) return -4;
    close(fds[1]);
    del(t);
    return 4;
}

/*
 * Hardware buffers (AHardwareBuffer, libandroid), as Chromium asks for them: by dlsym, a 64x64 R8G8B8A8 one for the
 * graphics processor, and read as ANGLE reads one, through the ANativeWindowBuffer that is two pointers into it
 * (android_util.cpp in AOSP's external/angle): its magic, width, height, format, layer count and usage there; a format no
 * texture is made of refused with BAD_VALUE; written and read back through a lock; released. 6, or the negated step that
 * failed.
 */
int t_hardware_buffer(void)
{
    struct desc { unsigned width, height, layers, format; unsigned long long usage; unsigned stride, rfu0; unsigned long long rfu1; };
    struct anwb {   /* Android's ANativeWindowBuffer, as ANGLE declares it: 96 bytes on the 32-bit ABIs, 168 on the 64-bit ones */
        int magic, version;
        void *reserved[4];
        void (*inc_ref)(void *), (*dec_ref)(void *);
        int width, height, stride, format, usage_deprecated;
        __UINTPTR_TYPE__ layer_count;
        void *reserved1;
        const void *handle;
        unsigned long long usage;
        void *reserved_proc[8 - sizeof(unsigned long long) / sizeof(void *)];
    };
    struct desc want = { 64, 64, 1, 1, 0x333, 0, 0, 0 }, fp16 = { 64, 64, 1, 0x16, 0x300, 0, 0, 0 }, got;
    void *android = dlopen("libandroid.so", 0), *buffer = 0, *none = (void *)1;
    unsigned char *px = 0;
    const struct anwb *w;
    int (*allocate)(const void *, void **), (*supported)(const void *), (*lock)(void *, unsigned long long, int, const void *, void **);
    int (*unlock)(void *, int *);
    void (*describe)(const void *, void *), (*release)(void *);
    if (!android) return -1;
    allocate = (int (*)(const void *, void **))dlsym(android, "AHardwareBuffer_allocate");
    supported = (int (*)(const void *))dlsym(android, "AHardwareBuffer_isSupported");
    lock = (int (*)(void *, unsigned long long, int, const void *, void **))dlsym(android, "AHardwareBuffer_lock");
    unlock = (int (*)(void *, int *))dlsym(android, "AHardwareBuffer_unlock");
    describe = (void (*)(const void *, void *))dlsym(android, "AHardwareBuffer_describe");
    release = (void (*)(void *))dlsym(android, "AHardwareBuffer_release");
    if (!allocate || !supported || !lock || !unlock || !describe || !release) return -1;
    if (supported(&want) != 1 || supported(&fp16) != 0 || allocate(&fp16, &none) != -22 || none) return -2;
    if (allocate(&want, &buffer) != 0 || !buffer) return -3;
    w = (const struct anwb *)((const char *)buffer + 2 * sizeof(void *));
    if (sizeof(struct anwb) != (sizeof(void *) == 8 ? 168 : 96) || w->magic != 0x5f626672 || w->version != (int)sizeof(struct anwb) ||
        w->width != 64 || w->height != 64 || w->stride != 64 ||
        w->format != 1 || w->layer_count != 1 || w->usage != 0x333)
        return -4;
    describe(buffer, &got);
    if (got.width != 64 || got.height != 64 || got.layers != 1 || got.format != 1 || got.stride != 64) return -5;
    if (lock(buffer, 0x30, -1, 0, (void **)&px) != 0 || !px) return -6;
    px[0] = 0x5a;
    px[64 * 64 * 4 - 1] = 0xa5;
    if (unlock(buffer, 0) != 0 || lock(buffer, 0x3, -1, 0, (void **)&px) != 0 || px[0] != 0x5a || px[64 * 64 * 4 - 1] != 0xa5) return -6;
    unlock(buffer, 0);
    release(buffer);
    return 6;
}

/*
 * AAudio (libaaudio), as Chromium and Oboe start a stream: a builder first, AAUDIO_OK and a builder (ndk/mg_aaudio.c; its
 * streams are tested by t_aaudio.c), and the builder's setUsage, which Chromium binds weakly, is there. 2, or the negated
 * step that failed.
 */
int t_aaudio(void)
{
    void *aaudio = dlopen("libaaudio.so", 0), *builder = 0;
    int (*create)(void **), (*destroy)(void *);
    if (!aaudio) return -1;
    create = (int (*)(void **))dlsym(aaudio, "AAudio_createStreamBuilder");
    destroy = (int (*)(void *))dlsym(aaudio, "AAudioStreamBuilder_delete");
    if (!create || !destroy || !dlsym(aaudio, "AAudioStreamBuilder_setUsage")) return -1;
    if (create(&builder) != 0 || !builder) return -2;
    destroy(builder);
    return 2;
}

/*
 * mremap, as an allocator grows and shrinks a block it mapped: grown with MREMAP_MAYMOVE, the bytes are there and the
 * new pages zero; shrunk, it stays where it is; grown without leave to move, ENOMEM. 5, or the negated step that failed.
 */
void *mremap(void *, size_t, size_t, int, ...);

int t_mremap(void)
{
    unsigned char *p = mmap(0, 8192, 3, 0x22, -1, 0), *q;
    if (p == (unsigned char *)-1) return -1;
    p[0] = 1;
    p[8191] = 2;
    q = mremap(p, 8192, 5 * 4096, 1);
    if (q == (unsigned char *)-1 || q[0] != 1 || q[8191] != 2 || q[8192] != 0 || q[5 * 4096 - 1] != 0) return -2;
    q[5 * 4096 - 1] = 3;
    if (mremap(q, 5 * 4096, 4096, 0) != q || q[0] != 1) return -3;
    if (mremap(q, 4096, 3 * 4096, 0) != (void *)-1 || *__errno() != 12) return -4;
    if (munmap(q, 4096) != 0) return -5;
    return 5;
}

/*
 * mmap's address without MAP_FIXED, a hint: followed when the range is free, as Linux follows it, and not when it is taken
 * (another address is given, not a failure). The range asked for is a 2 MB one inside 4 MB this test reserved and gave
 * back, as PartitionAlloc picks its super pages. 3, or the negated step that failed.
 */
int t_mmap_hint(void)
{
    unsigned char *p = mmap(0, 4 << 20, 0, 0x22, -1, 0), *want, *q, *r;
    if (p == (unsigned char *)-1) return -1;
    want = (unsigned char *)(((unsigned long)p + (2 << 20) - 1) & ~((2ul << 20) - 1));
    if (munmap(p, 4 << 20) != 0) return -1;
    q = mmap(want, 2 << 20, 0, 0x22, -1, 0);
    if (q != want) return -2;
    r = mmap(want, 4096, 3, 0x22, -1, 0);
    if (r == (unsigned char *)-1 || r == want) return -3;
    r[0] = 1;
    munmap(r, 4096);
    munmap(q, 2 << 20);
    return 3;
}

/*
 * A caller refusing the places it is given, as PartitionAlloc's pool for its pointers' reference counts refuses a super page
 * it has banned and asks again (ReserveMemoryFromPool): 2 MB, at an address that is taken, each answer given back untouched.
 * Each answer is a place it has not refused yet while there is one -- not the same place every time, on which PartitionAlloc
 * ended in an out-of-memory crash with room elsewhere (Subway Surfers' ad WebView, 0.1.0.887). 5, or the negated step that failed.
 */
int t_mmap_refused(void)
{
    unsigned char *big = mmap(0, 6 << 20, 0, 0x22, -1, 0), *taken, *got[5];
    int i, j;
    if (big == (unsigned char *)-1) return -1;
    taken = (unsigned char *)(((unsigned long)big + (2 << 20) - 1) & ~((2ul << 20) - 1));
    for (i = 0; i < 5; i++) {
        got[i] = mmap(taken, 2 << 20, 0, 0x22, -1, 0);
        if (got[i] == (unsigned char *)-1 || got[i] == taken) return -(i + 2);
        for (j = 0; j < i; j++)
            if (got[j] == got[i]) return -(10 + i);
        munmap(got[i], 2 << 20);
    }
    munmap(big, 6 << 20);
    return 5;
}

/*
 * Mappings reserved as Chromium's PartitionAlloc reserves them on a 32-bit processor (AllocPagesWithAlignOffset), at
 * addresses it picks at random between 512 MB and 1.5 GB lined up on the mapping's alignment: the address asked for
 * first; where the answer is not lined up, it is given back and the lined-up address after it asked for; and failing
 * that, the size and the alignment more asked for anywhere and its ends cut off. 48 of 256 KB lined up on 256 KB (V8's
 * heap pages, as the WebView's gin reserves them) and 16 of 2 MB on 2 MB (super pages, and blocks of a megabyte and more).
 * out[0]: the megabytes from the lowest to the end of the highest; out[1]: how many were cut from a larger mapping;
 * out[2]: how many came back not lined up. 64, or the negated mapping that could not be had.
 */
int mprotect(void *, size_t, int);

static unsigned long scatter_seed = 12345;

static unsigned long scatter_random(void)
{
    scatter_seed = scatter_seed * 1103515245ul + 12345ul;
    return 0x20000000ul + ((scatter_seed >> 2) & 0x3FFFF000ul);
}

static unsigned char *scatter_alloc(unsigned long len, unsigned long align, unsigned long *cut)
{
    unsigned long mask = align - 1, address = scatter_random() & ~mask, ret, try_len, pre, post;
    int i;
    for (i = 0; i < 2; i++) {
        ret = (unsigned long)mmap((void *)address, len, 0, 0x22, -1, 0);
        if (ret == (unsigned long)-1) ret = 0;
        if (ret && !(ret & mask)) return (unsigned char *)ret;
        if (ret) munmap((void *)ret, len);
        address = (ret + mask) & ~mask;
    }
    try_len = len + align - 4096;
    ret = (unsigned long)mmap((void *)scatter_random(), try_len, 0, 0x22, -1, 0);
    if (ret == (unsigned long)-1) return 0;
    pre = ((ret + mask) & ~mask) - ret;
    post = try_len - pre - len;
    if (pre) munmap((void *)ret, pre);
    if (post) munmap((void *)(ret + pre + len), post);
    ++*cut;
    return (unsigned char *)(ret + pre);
}

int t_mmap_scatter(unsigned long *out)
{
    unsigned char *got[64];
    unsigned long lo = ~0ul, hi = 0, len;
    int i, n = 0;
    out[0] = out[1] = out[2] = 0;
    for (i = 0; i < 64; i++) {
        unsigned long align = i % 4 == 3 ? 2ul << 20 : 256ul << 10;
        len = align;
        got[i] = scatter_alloc(len, align, &out[1]);
        if (!got[i]) break;
        n++;
        if ((unsigned long)got[i] & (align - 1)) out[2]++;
        if ((unsigned long)got[i] < lo) lo = (unsigned long)got[i];
        if ((unsigned long)got[i] + len > hi) hi = (unsigned long)got[i] + len;
        /* (Used, as an allocator uses what it reserved: made readable and writable, and written.) */
        if (mprotect(got[i], 4096, 3) != 0) return -(i + 1);
        got[i][0] = (unsigned char)i;
    }
    out[0] = n ? (hi - lo) >> 20 : 0;
    for (i = 0; i < n; i++) munmap(got[i], i % 4 == 3 ? 2ul << 20 : 256ul << 10);
    return n == 64 ? n : -(n + 1);
}

/*
 * A WebView's mappings as X's made them on a 32-bit phone (0.1.0.758, its log's last 500 calls), scaled down, mapped and
 * unmapped as Chromium does, and left mapped for the caller to measure (t_chromium_maps_free unmaps them): PartitionAlloc's
 * 2 MB super pages and its blocks of a megabyte and more (1344 KB reserved with no access, lined up on 2 MB, the block
 * then given access), V8's 256 KB pages and its large pages -- an array grown half again at a time, each larger one made
 * before the last goes, and pages of 1308 KB, half of them cut down to their first 328 KB as V8 shrinks a page to its
 * object -- Oilpan's 128 KB pages, and Mojo's shared memory: regions of 1 KB, of 64 KB mapped twice (writer and reader in
 * one process), of 2 MB; then half of the V8 pages and blocks given back and as many made again. Every address picked at
 * random between 512 MB and 1.5 GB, lined up, as Chromium picks them (scatter_alloc's way, with the access asked for).
 * out[0]: the bytes the app holds mapped; out[1]: the megabytes from the lowest mapping to the end of the highest;
 * out[2]: how many were cut from a larger mapping; out[3]: how many came back not lined up. The mappings made, or the
 * negated step that failed.
 */
enum { CH_SUPER = 16, CH_BLOCKS = 24, CH_V8 = 64, CH_LARGE = 16, CH_OILPAN = 24, CH_SHM_SMALL = 32, CH_SHM_PIPES = 8, CH_SHM_BIG = 4 };
static struct { unsigned char *p; unsigned long len; } ch_maps[CH_SUPER + 2 * CH_BLOCKS + 2 * CH_V8 + CH_LARGE + CH_OILPAN + CH_SHM_SMALL +
                                                         2 * CH_SHM_PIPES + CH_SHM_BIG];
static int ch_n, ch_fds[CH_SHM_SMALL + CH_SHM_PIPES + CH_SHM_BIG], ch_nfds;

static unsigned char *chrome_alloc(unsigned long len, unsigned long align, int prot, unsigned long *cut)
{
    unsigned long mask = align - 1, address = scatter_random() & ~mask, ret, try_len, pre, post;
    int i;
    for (i = 0; i < 2; i++) {
        ret = (unsigned long)mmap((void *)address, len, prot, 0x22, -1, 0);
        if (ret == (unsigned long)-1) ret = 0;
        if (ret && !(ret & mask)) return (unsigned char *)ret;
        if (ret) munmap((void *)ret, len);
        address = (ret + mask) & ~mask;
    }
    try_len = len + align - 4096;
    ret = (unsigned long)mmap((void *)scatter_random(), try_len, prot, 0x22, -1, 0);
    if (ret == (unsigned long)-1) return 0;
    pre = ((ret + mask) & ~mask) - ret;
    post = try_len - pre - len;
    if (pre) munmap((void *)ret, pre);
    if (post) munmap((void *)(ret + pre + len), post);
    ++*cut;
    return (unsigned char *)(ret + pre);
}

static int ch_keep(unsigned char *p, unsigned long len, unsigned long align, unsigned long *out)
{
    if (!p || p == (unsigned char *)-1) return 0;
    if (align && ((unsigned long)p & (align - 1))) out[3]++;
    ch_maps[ch_n].p = p;
    ch_maps[ch_n].len = len;
    ch_n++;
    return 1;
}

int t_chromium_maps(unsigned long *out)
{
    enum { KB = 1024, MB = 1024 * 1024, BLOCK = 1376256, BLOCK_SLOT = 1339392, LARGE = 1339392, LARGE_KEPT = 335872 };
    unsigned long lo = ~0ul, hi = 0, len, held = 0, grown_len = 0;
    unsigned char *p, *grown = 0;
    int i, k;
    ch_n = ch_nfds = 0;
    out[0] = out[1] = out[2] = out[3] = 0;
    scatter_seed = 54321;
    /* PartitionAlloc's super pages: reserved, their first partition pages given access. */
    for (i = 0; i < CH_SUPER; i++) {
        p = chrome_alloc(2 * MB, 2 * MB, 0, &out[2]);
        if (!ch_keep(p, 2 * MB, 2 * MB, out) || mprotect(p + 16 * KB, 64 * KB, 3) != 0) return -1;
        p[16 * KB] = 1;
    }
    /* Its blocks of a megabyte and more, each a reservation of its own lined up on 2 MB (PartitionDirectMap). */
    for (i = 0; i < CH_BLOCKS; i++) {
        p = chrome_alloc(BLOCK, 2 * MB, 0, &out[2]);
        if (!ch_keep(p, BLOCK, 2 * MB, out) || mprotect(p + 16 * KB, BLOCK_SLOT, 3) != 0) return -2;
        p[16 * KB + BLOCK_SLOT - 1] = 2;
    }
    /* V8's pages, readable and writable from the start. */
    for (i = 0; i < CH_V8; i++) {
        p = chrome_alloc(256 * KB, 256 * KB, 3, &out[2]);
        if (!ch_keep(p, 256 * KB, 256 * KB, out)) return -3;
        p[0] = 3;
    }
    /* An array grown half again at a time in V8's large object space: the larger made, then the last given back. */
    for (len = 139264; len < 1100 * KB; len = (len + len / 2 + 4095) & ~4095ul) {
        p = chrome_alloc(len, 256 * KB, 3, &out[2]);
        if (!p) return -4;
        p[len - 1] = 4;
        if (grown) munmap(grown, grown_len);
        grown = p;
        grown_len = len;
    }
    if (grown) munmap(grown, grown_len);
    /* V8's large pages, every other one cut down to its object as V8 shrinks a page (MemoryAllocator::PartialFreeMemory). */
    for (i = 0; i < CH_LARGE; i++) {
        p = chrome_alloc(LARGE, 256 * KB, 3, &out[2]);
        if (!p) return -5;
        p[0] = 5;
        if (i & 1) {
            if (munmap(p + LARGE_KEPT, LARGE - LARGE_KEPT) != 0) return -5;
            ch_keep(p, LARGE_KEPT, 256 * KB, out);
        } else {
            ch_keep(p, LARGE, 256 * KB, out);
        }
    }
    /* Oilpan's pages. */
    for (i = 0; i < CH_OILPAN; i++) {
        p = chrome_alloc(128 * KB, 128 * KB, 0, &out[2]);
        if (!ch_keep(p, 128 * KB, 128 * KB, out) || mprotect(p, 128 * KB, 3) != 0) return -6;
        p[0] = 6;
    }
    /* Mojo's shared memory: small regions, data pipes mapped by both their ends, big buffers. */
    for (i = 0; i < CH_SHM_SMALL + CH_SHM_PIPES + CH_SHM_BIG; i++) {
        const unsigned long size = i < CH_SHM_SMALL ? KB : i < CH_SHM_SMALL + CH_SHM_PIPES ? 64 * KB : 2 * MB;
        int fd = ASharedMemory_create("t_chromium_maps", size);
        if (fd < 0) return -7;
        ch_fds[ch_nfds++] = fd;
        for (k = 0; k < (i >= CH_SHM_SMALL && i < CH_SHM_SMALL + CH_SHM_PIPES ? 2 : 1); k++) {
            p = mmap(0, size, 3, 1, fd, 0);
            if (!ch_keep(p, (size + 4095) & ~4095ul, 0, out)) return -7;
            p[size - 1] = 7;
        }
    }
    /* Half of the V8 pages and blocks given back, and as many made again. */
    for (i = 0, k = ch_n; i < k; i++) {
        if (!ch_maps[i].p || (ch_maps[i].len != 256 * KB && ch_maps[i].len != BLOCK) || (i & 1)) continue;
        munmap(ch_maps[i].p, ch_maps[i].len);
        if (ch_maps[i].len == 256 * KB) {
            p = chrome_alloc(256 * KB, 256 * KB, 3, &out[2]);
            if (!p) return -8;
            p[0] = 8;
            ch_maps[i].p = p;
        } else {
            p = chrome_alloc(BLOCK, 2 * MB, 0, &out[2]);
            if (!p || mprotect(p + 16 * KB, BLOCK_SLOT, 3) != 0) return -8;
            ch_maps[i].p = p;
        }
        if ((unsigned long)ch_maps[i].p & (ch_maps[i].len == BLOCK ? 2 * MB - 1 : 256 * KB - 1)) out[3]++;
    }
    for (i = 0; i < ch_n; i++) {
        held += ch_maps[i].len;
        if ((unsigned long)ch_maps[i].p < lo) lo = (unsigned long)ch_maps[i].p;
        if ((unsigned long)ch_maps[i].p + ch_maps[i].len > hi) hi = (unsigned long)ch_maps[i].p + ch_maps[i].len;
    }
    out[0] = held;
    out[1] = ch_n ? (hi - lo) >> 20 : 0;
    return ch_n;
}

int t_chromium_maps_free(void)
{
    int i, n = 0;
    for (i = 0; i < ch_n; i++)
        if (ch_maps[i].p && munmap(ch_maps[i].p, ch_maps[i].len) == 0) n++;
    for (i = 0; i < ch_nfds; i++) close(ch_fds[i]);
    ch_n = ch_nfds = 0;
    return n;
}

/*
 * Clocks of processor time, as Gecko's profiler and Chromium's tracing read them: pthread_getcpuclockid's clock for this
 * thread, which advances while the thread computes; CLOCK_THREAD_CPUTIME_ID; the process's through clock_getcpuclockid;
 * clock_getres for each; and the clock of a thread id nobody has, which is refused. 6, or the negated step that failed.
 */
pthread_t pthread_self(void);
int pthread_getcpuclockid(pthread_t, int *);
int clock_getres(int, struct t_timespec *);
int clock_getcpuclockid(int, int *);

int t_cpuclock(void)
{
    int c, p;
    struct t_timespec a, b, r;
    volatile unsigned x = 0;
    long until;
    unsigned i;
    if (pthread_getcpuclockid(pthread_self(), &c) != 0 || c >= 0 || !(c & 4)) return -1;
    if (clock_gettime(c, &a) != 0 || clock_getres(c, &r) != 0) return -2;
    /* (Windows adds to a thread's time at its clock's ticks, some 15.6 ms apart.) */
    for (until = now_ms() + 3000;;) {
        for (i = 0; i < 200000; i++) x += i;
        clock_gettime(c, &b);
        if (b.tv_sec != a.tv_sec || b.tv_nsec != a.tv_nsec || now_ms() > until) break;
    }
    if (b.tv_sec * 1000000000LL + b.tv_nsec <= a.tv_sec * 1000000000LL + a.tv_nsec) return -3;
    if (clock_gettime(3, &r) != 0 || r.tv_sec * 1000000000LL + r.tv_nsec < b.tv_sec * 1000000000LL + b.tv_nsec) return -4;
    if (clock_getcpuclockid(0, &p) != 0 || p >= 0 || (p & 4) || clock_gettime(p, &r) != 0 || clock_getres(p, &r) != 0) return -5;
    if (clock_gettime((int)((~32000u) << 3) | 6, &r) != -1) return -6;
    return 6;
}

/*
 * What Firefox's libraries import of libc that was not there: sigaction by its old system call, as mozglue installs its
 * handlers, and rt_sigaction (a handler for a fault's signal refused that way); syslog; fputwc, fgetwc and ungetwc in UTF-8; posix_fadvise and posix_fallocate,
 * and fallocate's plain kind (MAX's libtracernative.so imports it; any other kind is EOPNOTSUPP, as the system call's); and
 * process_vm_readv on the process's own memory. 7, or the negated step that failed. (The old sigaction is the 32-bit
 * ABIs' alone; the kernel's rt_sigaction struct is a handler, flags, a restorer and the mask everywhere, in words.)
 */
long syscall(long, ...);
void openlog(const char *, int, int);
void syslog(int, const char *, ...);
void closelog(void);
unsigned fputwc(unsigned, void *);
unsigned fgetwc(void *);
unsigned ungetwc(unsigned, void *);
int posix_fadvise(int, long, long, int);
int posix_fallocate(int, long, long);
int fallocate(int, int, long, long);
ssize_t process_vm_readv(int, const void *, unsigned long, const void *, unsigned long, unsigned long);
int getpid(void);

/* The system calls these tests make by number, in each processor's numbering (the kernel's unistd.h of each). */
#if defined(__arm__)
enum { NR_sigaction = 67, NR_rt_sigaction = 174, NR_munmap = 91, NR_timerfd_create = 350, NR_timerfd_settime = 353, NR_timerfd_gettime = 354,
       NR_nanosleep = 162, NR_rt_sigprocmask = 175, NR_madvise = 220, NR_mincore = 219, NR_epoll_pwait = 346, NR_fcntl = 55, NR_fallocate = 352,
       NR_socket = 281, NR_setsockopt = 294, NR_bind = 282, NR_listen = 284, NR_getsockname = 286, NR_connect = 283, NR_poll = 168,
       NR_accept4 = 366, NR_sendto = 290, NR_recvfrom = 292, NR_send = 289, NR_recv = 291, NR_getpeername = 287, NR_getsockopt = 295,
       NR_shutdown = 293, NR_socketpair = 288, NR_sendmsg = 296, NR_recvmsg = 297, NR_splice = 340, NR_flock = 143, NR_ftruncate = 194,
       NR_pwrite64 = 181, NR_pread64 = 180, NR_fdatasync = 148, NR_getdents64 = 217, NR_prlimit64 = 369, NR_uname = 122, NR_getuid = 199,
       NR_getppid = 64, NR_futex = 240, NR_signalfd4 = 355, NR_process_vm_readv = 376 };
#elif defined(__i386__)
enum { NR_sigaction = 67, NR_rt_sigaction = 174, NR_munmap = 91, NR_timerfd_create = 322, NR_timerfd_settime = 325, NR_timerfd_gettime = 326,
       NR_nanosleep = 162, NR_rt_sigprocmask = 175, NR_madvise = 219, NR_mincore = 218, NR_epoll_pwait = 319, NR_fcntl = 55, NR_fallocate = 324,
       NR_socket = 359, NR_setsockopt = 366, NR_bind = 361, NR_listen = 363, NR_getsockname = 367, NR_connect = 362, NR_poll = 168,
       NR_accept4 = 364, NR_sendto = 369, NR_recvfrom = 371, NR_getpeername = 368, NR_getsockopt = 365, NR_shutdown = 373, NR_socketpair = 360,
       NR_sendmsg = 370, NR_recvmsg = 372, NR_splice = 313, NR_flock = 143, NR_ftruncate = 194, NR_pwrite64 = 181, NR_pread64 = 180,
       NR_fdatasync = 148, NR_getdents64 = 220, NR_prlimit64 = 340, NR_uname = 122, NR_getuid = 199, NR_getppid = 64, NR_futex = 240, NR_signalfd4 = 327,
       NR_process_vm_readv = 347 };
#elif defined(__x86_64__)
enum { NR_rt_sigaction = 13, NR_munmap = 11, NR_timerfd_create = 283, NR_timerfd_settime = 286, NR_timerfd_gettime = 287, NR_nanosleep = 35,
       NR_rt_sigprocmask = 14, NR_madvise = 28, NR_mincore = 27, NR_epoll_pwait = 281, NR_fcntl = 72, NR_fallocate = 285, NR_socket = 41,
       NR_setsockopt = 54, NR_bind = 49, NR_listen = 50, NR_getsockname = 51, NR_connect = 42, NR_poll = 7, NR_accept4 = 288, NR_sendto = 44,
       NR_recvfrom = 45, NR_getpeername = 52, NR_getsockopt = 55, NR_shutdown = 48, NR_socketpair = 53, NR_sendmsg = 46, NR_recvmsg = 47,
       NR_splice = 275, NR_flock = 73, NR_ftruncate = 77, NR_pwrite64 = 18, NR_pread64 = 17, NR_fdatasync = 75, NR_getdents64 = 217,
       NR_prlimit64 = 302, NR_uname = 63, NR_getuid = 102, NR_getppid = 110, NR_futex = 202, NR_signalfd4 = 289, NR_process_vm_readv = 310 };
#else
enum { NR_rt_sigaction = 134, NR_munmap = 215, NR_timerfd_create = 85, NR_timerfd_settime = 86, NR_timerfd_gettime = 87, NR_nanosleep = 101,
       NR_rt_sigprocmask = 135, NR_madvise = 233, NR_mincore = 232, NR_epoll_pwait = 22, NR_fcntl = 25, NR_fallocate = 47, NR_socket = 198,
       NR_setsockopt = 208, NR_bind = 200, NR_listen = 201, NR_getsockname = 204, NR_connect = 203, NR_ppoll = 73, NR_accept4 = 242,
       NR_sendto = 206, NR_recvfrom = 207, NR_getpeername = 205, NR_getsockopt = 209, NR_shutdown = 210, NR_socketpair = 199, NR_sendmsg = 211,
       NR_recvmsg = 212, NR_splice = 76, NR_flock = 32, NR_ftruncate = 46, NR_pwrite64 = 68, NR_pread64 = 67, NR_fdatasync = 83,
       NR_getdents64 = 61, NR_prlimit64 = 261, NR_uname = 160, NR_getuid = 174, NR_getppid = 173, NR_futex = 98, NR_signalfd4 = 74,
       NR_process_vm_readv = 270 };
#endif

static void ff_handler(int sig) { (void)sig; }

int t_ffcalls(const char *dir)
{
#if !defined(__LP64__)
    struct { void (*handler)(int); unsigned mask; int flags; void *restorer; } act, old;    /* bionic's, and the old call's */
#endif
    t_word rt[5];
    unsigned st[ST_WORDS];
    char path[256], src[8] = "copied", dst[8] = { 0 };
    struct { void *base; size_t len; } local = { dst, 7 }, remote = { src, 7 };
    void *f;
    int fd;
    unsigned w;
#if !defined(__LP64__)
    memset(&act, 0, sizeof(act));
    act.handler = ff_handler;
    memset(&old, 0, sizeof(old));
    if (syscall(NR_sigaction, 10, &act, 0) != 0 || syscall(NR_sigaction, 10, 0, &old) != 0 || old.handler != ff_handler) return -1;     /* SIGUSR1 */
    memset(rt, 0xEE, sizeof(rt));
    if (syscall(NR_rt_sigaction, 10, 0, rt, 8) != 0 || rt[0] != (t_word)(size_t)ff_handler) return -2;
    act.handler = 0;
    syscall(NR_sigaction, 10, &act, 0);
    act.handler = ff_handler;
    if (syscall(NR_sigaction, 11, &act, 0) != -1 || syscall(NR_sigaction, 11, 0, &old) != 0) return -2;     /* SIGSEGV: refused, asking allowed */
#else
    {
        /* SIGUSR1 by rt_sigaction alone, set and asked for. */
        t_word rta[5] = { (t_word)(size_t)ff_handler, 0, 0, 0, 0 };
        memset(rt, 0xEE, sizeof(rt));
        if (syscall(NR_rt_sigaction, 10, rta, 0, 8) != 0 || syscall(NR_rt_sigaction, 10, 0, rt, 8) != 0 || rt[0] != (t_word)(size_t)ff_handler) return -1;
        rta[0] = 0;
        syscall(NR_rt_sigaction, 10, rta, 0, 8);
    }
#endif
    {
        /* rt_sigaction takes one, as Go's runtime installs its SIGBUS handler (and ends when it is refused). */
        t_word rta[5] = { (t_word)(size_t)ff_handler, 0, 0, 0, 0 };
        memset(rt, 0, sizeof(rt));
        if (syscall(NR_rt_sigaction, 7, rta, 0, 8) != 0 || syscall(NR_rt_sigaction, 7, 0, rt, 8) != 0 || rt[0] != (t_word)(size_t)ff_handler) return -2;
        rta[0] = 0;
        syscall(NR_rt_sigaction, 7, rta, 0, 8);
    }
    openlog("t_basic", 0, 0);
    syslog(4, "syslog at %s, %d: %m", "warning", 7);
    closelog();
    snprintf(path, sizeof(path), "%s/wide.txt", dir);
    f = fopen(path, "w+");
    if (!f) return -3;
    if (fputwc(0x416, f) != 0x416 || fputwc('a', f) != 'a') return -4;
    fseek(f, 0, 0);
    w = fgetwc(f);
    if (w != 0x416 || ungetwc(w, f) != w || fgetwc(f) != 0x416 || fgetwc(f) != 'a' || fgetwc(f) != 0xFFFFFFFFu) return -5;
    fclose(f);
    fd = open(path, 2);
    if (fd < 0 || posix_fadvise(fd, 0, 0, 2) != 0 || posix_fallocate(fd, 0, 4096) != 0 || fstat(fd, st) != 0 || st[ST_SIZE] != 4096) return -6;
    if (fallocate(fd, 0, 0, 8192) != 0 || fstat(fd, st) != 0 || st[ST_SIZE] != 8192) return -6;
    if (fallocate(fd, 3 /* PUNCH_HOLE | KEEP_SIZE */, 0, 100) != -1 || *__errno() != 95) return -6;
    close(fd);
    unlink(path);
    if (process_vm_readv(getpid(), &local, 1, &remote, 1, 0) != 7 || strcmp(dst, "copied") != 0) return -7;
    /* And by number, as AppGuard (Ark ReCode's) reads its own process's memory: two pieces into one; another process ESRCH.
       (Each argument a long, as the kernel takes it: the seventh goes on x86_64's stack, where an int leaves half the word.) */
    {
        struct { void *base; size_t len; } pieces[2] = { { src + 3, 4 }, { src, 3 } };
        memset(dst, 0, sizeof(dst));
        local.len = 7;
        if (syscall(NR_process_vm_readv, (long)getpid(), &local, 1L, pieces, 2L, 0L) != 7 || memcmp(dst, "ied\0cop", 7) != 0) return -7;
        if (syscall(NR_process_vm_readv, (long)getpid() + 1, &local, 1L, pieces, 2L, 0L) != -1 || *__errno() != 3) return -7;
    }
    /* munmap by number (91 on ARM), as Gecko's allocator calls it */
    {
        void *p = mmap(0, 4096, 3, 0x22, -1, 0);
        if (p == (void *)-1 || syscall(NR_munmap, p, 4096) != 0) return -7;
    }
    return 7;
}

/*
 * The system's fonts as Gecko and Chromium enumerate them (API 29): an iterator, each font's file under /system/fonts
 * with a weight and a slant, and the end. Where there is no /system/fonts (the tests without an Android root) the
 * iterator is empty. The number of fonts, or the negated step that failed.
 */
void *ASystemFontIterator_open(void);
void *ASystemFontIterator_next(void *);
void ASystemFontIterator_close(void *);
void AFont_close(void *);
const char *AFont_getFontFilePath(const void *);
unsigned short AFont_getWeight(const void *);
int AFont_isItalic(const void *);
size_t AFont_getAxisCount(const void *);
int strncmp(const char *, const char *, size_t);

int t_fonts(void)
{
    void *it = ASystemFontIterator_open(), *f;
    int n = 0;
    if (!it) return -1;
    while ((f = ASystemFontIterator_next(it)) != 0) {
        const char *path = AFont_getFontFilePath(f);
        unsigned short w = AFont_getWeight(f);
        if (!path || strncmp(path, "/system/fonts/", 14) || w < 100 || w > 900 || AFont_getAxisCount(f) != 0) return -2;
        if (strstr(path, "Italic") && !AFont_isItalic(f)) return -3;
        AFont_close(f);
        n++;
    }
    ASystemFontIterator_close(it);
    return n;
}

/*
 * The command line a Chromium-based app reads at its start: /data/local/chrome-command-line exists (stat gives its size,
 * as File.exists and File.length ask), and it says single-process with the GPU in-process -- on a 64-bit ABI the renderer
 * in a process of its own, one at most, the GPU in-process (mg_libc_io.c, chromium_processes). 3, or the negated step.
 */
int t_chrome_cmdline(void)
{
#if defined(__LP64__)
    static const char want[] = "chrome --in-process-gpu --renderer-process-limit=1 --disable-site-isolation-trials\n";
#else
    static const char want[] = "chrome --single-process --in-process-gpu\n";
#endif
    unsigned st[ST_WORDS];
    char text[128];
    int fd, n;
    if (stat("/data/local/chrome-command-line", st) != 0 || st[ST_SIZE] != sizeof(want) - 1) return -1;
    fd = open("/data/local/chrome-command-line", 0);
    if (fd < 0) return -2;
    n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n != (int)sizeof(want) - 1) return -3;
    text[n] = 0;
    return strcmp(text, want) == 0 ? 3 : -3;
}

/*
 * An IFUNC: a symbol the loader resolves at load time by running a resolver in the library's own code, which picks one of
 * several implementations (libc's string and memory routines are IFUNCs that pick a CPU-tuned version). The resolver is
 * the library's code, so the loader must have made the text executable before it runs it (mg_ld.c's two-pass relocate).
 * t_ifunc calls the resolved symbol; it must give the chosen implementation's answer (an argument plus 200).
 */
static volatile int t_ifunc_which = 1;   /* volatile: the resolver is a real runtime choice, not folded at link time */
static int t_ifunc_small(int x) { return x + 100; }
static int t_ifunc_big(int x) { return x + 200; }
typedef int (*t_ifunc_fn)(int);
static t_ifunc_fn t_ifunc_resolve(void) { return t_ifunc_which ? t_ifunc_big : t_ifunc_small; }
int t_ifunc_target(int x) __attribute__((ifunc("t_ifunc_resolve")));

int t_ifunc(void)
{
    return t_ifunc_target(5);   /* 205 */
}

/*
 * Byte-range locks as SQLite's WAL takes them on its -shm file: a write lock set (F_SETLK), then F_GETLK on the same
 * range, which a process's own locks never block: F_UNLCK, in the 32-bit struct and in flock64. 3, or the negated step.
 * (On the 64-bit ABIs struct flock is flock64 already, and F_GETLK64 is F_GETLK; x86's long long is 4-aligned.)
 */
enum { F_GETLK64_ = sizeof(long) == 8 ? 5 : 12 };

int t_flock(const char *dir)
{
    struct { short type, whence; long start, len; int pid; } lk;
#if defined(__i386__)
    struct { short type, whence; long long start, len; int pid; } lk64;
#else
    struct { short type, whence; int pad; long long start, len; int pid; } lk64;
#endif
    char path[256];
    int fd;
    snprintf(path, sizeof(path), "%s/lock.db-shm", dir);
    fd = open(path, 0102, 0600);                        /* O_RDWR | O_CREAT */
    if (fd < 0) return -1;
    memset(&lk, 0, sizeof(lk));
    lk.type = 1;                                         /* F_WRLCK */
    lk.start = 128;
    lk.len = 1;
    if (fcntl(fd, 6, &lk) != 0) return -1;               /* F_SETLK */
    lk.type = 1;
    if (fcntl(fd, 5, &lk) != 0 || lk.type != 2) return -2;                /* F_GETLK: F_UNLCK */
    memset(&lk64, 0, sizeof(lk64));
    lk64.type = 1;
    lk64.start = 120;
    lk64.len = 8;
    if (fcntl(fd, F_GETLK64_, &lk64) != 0 || lk64.type != 2) return -3;   /* F_GETLK64 */
    close(fd);
    unlink(path);
    return 3;
}

/*
 * fnmatch, which Chromium's FileEnumerator asks of every name it lists: the number of the 16 cases that came out as POSIX
 * and bionic have them.
 */
int fnmatch(const char *, const char *, int);

int t_fnmatch(void)
{
    static const struct { const char *pattern, *s; int flags, want; } cases[] = {
        { "*.pak", "resources.pak", 0, 0 },          { "*.pak", "resources.dat", 0, 1 },
        { "a?c", "abc", 0, 0 },                      { "a?c", "ac", 0, 1 },
        { "[a-c]x", "bx", 0, 0 },                    { "[!a-c]x", "bx", 0, 1 },
        { "[]]", "]", 0, 0 },                        { "[", "[", 0, 0 },
        { "\\*", "*", 0, 0 },                        { "\\*", "\\*", 1, 0 },     /* FNM_NOESCAPE */
        { "*", "a/b", 2, 1 },                        { "*/b", "a/b", 2, 0 },     /* FNM_PATHNAME */
        { "*", ".hidden", 4, 1 },                    { ".*", ".hidden", 4, 0 },  /* FNM_PERIOD */
        { "a", "a/b/c", 8, 0 },                      { "ABC", "abc", 0x10, 0 },  /* FNM_LEADING_DIR, FNM_CASEFOLD */
    };
    int i, right = 0;
    for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++) right += fnmatch(cases[i].pattern, cases[i].s, cases[i].flags) == cases[i].want;
    return right;
}

/*
 * timerfd, as Chromium's message pump keeps its delayed work: nothing to read before its time, readable when it comes
 * (poll and epoll both wake for it, though nothing writes to it), the count of expirations read, a repeating one counting
 * each, an absolute time on CLOCK_MONOTONIC, and disarmed by a zero time. 8, or the negated step that failed. (A struct
 * epoll_event has its data at 8 on ARM and at 4 on the x86s, where the kernel's is packed.)
 */
typedef struct { long interval_sec, interval_nsec, value_sec, value_nsec; } t_itimerspec;
typedef struct { int fd; short events, revents; } t_pollfd;
#if defined(__x86_64__) || defined(__i386__)
typedef struct __attribute__((packed)) { unsigned events; unsigned long long data; } t_epoll_event;
#else
typedef struct { unsigned events; unsigned long long data; } t_epoll_event;
#endif
int timerfd_create(int, int);
int timerfd_settime(int, int, const t_itimerspec *, t_itimerspec *);
int timerfd_gettime(int, t_itimerspec *);
int poll(t_pollfd *, unsigned, int);
int epoll_create1(int);
int epoll_ctl(int, int, int, void *);
int epoll_wait(int, void *, int, int);

int t_timerfd(void)
{
    int fd = timerfd_create(1, 0x800 | 0x80000), ep;  /* CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC */
    unsigned long long n = 0;
    t_itimerspec it, cur;
    t_pollfd p;
    struct t_timespec now;
    t_epoll_event ev[2];
    if (fd < 0) return -1;
    if (read(fd, &n, 8) != -1 || *__errno() != 11) return -2;            /* EAGAIN */
    memset(&it, 0, sizeof(it));
    it.value_nsec = 20 * 1000000;
    p.fd = fd;
    p.events = 1;
    p.revents = 0;
    if (timerfd_settime(fd, 0, &it, 0) != 0 || poll(&p, 1, 2000) != 1 || !(p.revents & 1) || read(fd, &n, 8) != 8 || n != 1) return -3;
    it.interval_nsec = it.value_nsec = 5 * 1000000;
    if (timerfd_settime(fd, 0, &it, 0) != 0) return -4;
    usleep(40 * 1000);
    if (read(fd, &n, 8) != 8 || n < 3) return -4;
    if (timerfd_gettime(fd, &cur) != 0 || cur.interval_nsec != 5 * 1000000 || cur.value_sec != 0 || cur.value_nsec <= 0) return -5;
    memset(&it, 0, sizeof(it));
    if (timerfd_settime(fd, 0, &it, 0) != 0 || timerfd_gettime(fd, &cur) != 0 || cur.value_sec || cur.value_nsec || read(fd, &n, 8) != -1) return -6;
    clock_gettime(1, &now);
    it.value_sec = (int)now.tv_sec;
    it.value_nsec = (int)now.tv_nsec + 10 * 1000000;
    if (it.value_nsec >= 1000000000) {
        it.value_sec++;
        it.value_nsec -= 1000000000;
    }
    ep = epoll_create1(0);
    memset(ev, 0, sizeof(ev));
    ev[0].events = 1;                                /* EPOLLIN */
    ev[0].data = 77;
    if (ep < 0 || epoll_ctl(ep, 1, fd, ev) != 0 || timerfd_settime(fd, 1, &it, 0) != 0) return -7;  /* EPOLL_CTL_ADD, TFD_TIMER_ABSTIME */
    if (epoll_wait(ep, ev, 2, 2000) != 1 || ev[0].data != 77 || read(fd, &n, 8) != 8 || n != 1) return -8;
    close(ep);
    close(fd);
    return 8;
}

/* Chromium calls timerfd through syscall() rather than libc's timerfd functions. */
int t_timerfd_syscall(void)
{
    int fd = (int)syscall(NR_timerfd_create, 1, 0x800 | 0x80000);  /* CLOCK_MONOTONIC, NONBLOCK, CLOEXEC */
    t_itimerspec it, cur;
    unsigned long long n = 0;
    t_pollfd p;
    if (fd < 0) return -1;
    memset(&it, 0, sizeof(it));
    it.value_nsec = 20 * 1000000;
    if (syscall(NR_timerfd_settime, fd, 0, &it, 0) != 0) { close(fd); return -2; }
    p.fd = fd; p.events = 1; p.revents = 0;
    if (poll(&p, 1, 2000) != 1 || !(p.revents & 1) || read(fd, &n, 8) != 8 || n != 1) { close(fd); return -3; }
    if (syscall(NR_timerfd_gettime, fd, &cur) != 0 || cur.value_sec || cur.value_nsec) { close(fd); return -4; }
    close(fd);
    return 4;
}

/*
 * signalfd, as Apple's libdispatch reads its signal sources' signals (Apple Music's libdispatch.so imports it): a signal the
 * thread blocks waits for it, and the signalfd of a mask that has it reads it as a struct signalfd_siginfo -- its number,
 * SI_TKILL for raise's and SI_USER for kill's -- and is readable for poll and epoll while it waits. Nothing waits: EAGAIN.
 * Changed by a second call, the mask reads the other signal and leaves the first waiting (sigpending says it). A thread
 * blocked in a read is woken by a pthread_kill of the signal. The handler of one that waited runs when the thread unblocks
 * it. Refused: a buffer shorter than a record, a flag of no signalfd's, a descriptor that is no signalfd. And signalfd4 by
 * number. 12, or the negated step that failed.
 */
int signalfd(int, const t_word *, int);
int raise(int);
int kill(int, int);
int sigpending(t_word *);
pthread_t pthread_self(void);
enum { SIG_USR1 = 10, SIG_USR2 = 12, SFD_NONBLOCK = 0x800, SFD_CLOEXEC = 0x80000 };
typedef struct { unsigned signo; int err, code; unsigned pid, uid; int fd; unsigned tid, band, overrun, trapno; int status, value;
                 unsigned long long ptr, utime, stime, addr; unsigned short addr_lsb; unsigned char pad[46]; } t_signalfd_siginfo;
static volatile int g_sfd_reader_at, g_sfd_reader_signo, g_sfd_handled;
static void *sfd_reader(void *arg)
{
    t_word usr1 = (t_word)1 << (SIG_USR1 - 1);
    t_signalfd_siginfo si;
    int fd;
    (void)arg;
    sigprocmask(0 /* SIG_BLOCK */, &usr1, 0);
    fd = signalfd(-1, &usr1, 0);                     /* a blocking one */
    g_sfd_reader_at = fd >= 0 ? 1 : -1;
    if (fd < 0) return 0;
    if (read(fd, &si, sizeof(si)) == (ssize_t)sizeof(si)) g_sfd_reader_signo = (int)si.signo;
    close(fd);
    g_sfd_reader_at = 2;
    return 0;
}
static void on_sfd_usr2(int sig, void *info, void *context)
{
    (void)info;
    (void)context;
    g_sfd_handled += sig == SIG_USR2 ? 1 : 100;
}

int t_signalfd(void)
{
    t_word usr1 = (t_word)1 << (SIG_USR1 - 1), usr2 = (t_word)1 << (SIG_USR2 - 1), both = usr1 | usr2, old = 0, waiting = 0;
    unsigned long long kset = usr1;
    t_signalfd_siginfo si[2];
    t_pollfd p;
    t_epoll_event ev;
    t_sigaction on = T_SIGACTION(on_sfd_usr2, 0, 4), was;      /* SA_SIGINFO */
    pthread_t reader;
    long until;
    int fd, sfd, ep, r = 12;
    g_sfd_reader_at = g_sfd_reader_signo = g_sfd_handled = 0;
    if (sigprocmask(0 /* SIG_BLOCK */, &both, &old)) return -1;
    fd = signalfd(-1, &usr1, SFD_NONBLOCK | SFD_CLOEXEC);
    if (fd < 0) return -1;
    if (read(fd, si, sizeof(si[0])) != -1 || *__errno() != 11) { r = -2; goto out; }                  /* EAGAIN */
    p.fd = fd; p.events = 1; p.revents = 0;
    if (poll(&p, 1, 0) != 0) { r = -3; goto out; }
    raise(SIG_USR1);
    if (poll(&p, 1, 0) != 1 || !(p.revents & 1)) { r = -3; goto out; }
    memset(si, 0, sizeof(si));
    if (read(fd, si, 100) != -1 || *__errno() != 22) { r = -4; goto out; }                          /* EINVAL: no record fits */
    if (read(fd, si, sizeof(si)) != (ssize_t)sizeof(si[0]) || si[0].signo != SIG_USR1 || si[0].code != -6 || si[0].pid != (unsigned)getpid()) {
        r = -5;
        goto out;
    }
    if (read(fd, si, sizeof(si[0])) != -1 || *__errno() != 11) { r = -5; goto out; }
    /* The process's: kill of the app's own pid, which the thread blocks, read through the signalfd as SI_USER; and by epoll. */
    ep = epoll_create1(0);
    memset(&ev, 0, sizeof(ev));
    ev.events = 1;
    ev.data = 55;
    if (ep < 0 || epoll_ctl(ep, 1, fd, &ev) != 0) { r = -6; goto out; }
    if (epoll_wait(ep, &ev, 1, 0) != 0) { close(ep); r = -6; goto out; }
    kill(getpid(), SIG_USR1);
    if (epoll_wait(ep, &ev, 1, 1000) != 1 || ev.data != 55 || read(fd, si, sizeof(si[0])) != (ssize_t)sizeof(si[0]) || si[0].signo != SIG_USR1
        || si[0].code != 0) {
        close(ep);
        r = -6;
        goto out;
    }
    close(ep);
    /* The mask changed: USR2 read, USR1 left waiting. */
    if (signalfd(fd, &usr2, 0) != fd) { r = -7; goto out; }
    raise(SIG_USR1);
    if (poll(&p, 1, 0) != 0) { r = -7; goto out; }
    if (sigpending(&waiting) != 0 || !(waiting & usr1)) { r = -8; goto out; }
    raise(SIG_USR2);
    if (read(fd, si, sizeof(si[0])) != (ssize_t)sizeof(si[0]) || si[0].signo != SIG_USR2) { r = -8; goto out; }
    /* Refused: a flag that is no signalfd's, a descriptor that is no signalfd. */
    if (signalfd(-1, &usr1, 1) != -1 || *__errno() != 22) { r = -9; goto out; }
    if (signalfd(1, &usr1, 0) != -1 || *__errno() != 22) { r = -9; goto out; }
    /* A thread waiting in a read of one, woken by a signal sent to it. */
    if (pthread_create(&reader, 0, sfd_reader, 0)) { r = -10; goto out; }
    for (until = now_ms() + 3000; g_sfd_reader_at == 0 && now_ms() < until;) usleep(1000);
    usleep(30000);                                   /* (in its read) */
    if (g_sfd_reader_at != 1 || pthread_kill(reader, SIG_USR1)) { r = -10; goto out; }
    for (until = now_ms() + 3000; g_sfd_reader_at != 2 && now_ms() < until;) usleep(1000);
    if (g_sfd_reader_at != 2 || g_sfd_reader_signo != SIG_USR1) { r = -10; goto out; }
    pthread_join(reader, 0);
    /* signalfd4 by number, with the kernel's set of 64 signals. */
    sfd = (int)syscall(NR_signalfd4, -1, &kset, 8, SFD_NONBLOCK);
    if (sfd < 0 || read(sfd, si, sizeof(si[0])) != (ssize_t)sizeof(si[0]) || si[0].signo != SIG_USR1) {   /* the one left waiting */
        r = -11;
        if (sfd >= 0) close(sfd);
        goto out;
    }
    if (syscall(NR_signalfd4, -1, &kset, 4, 0) != -1 || *__errno() != 22) r = -11;
    close(sfd);
    if (r < 0) goto out;
    /* A blocked one whose thread unblocks it: its handler runs then, once. */
    if (sigaction(SIG_USR2, &on, &was)) { r = -12; goto out; }
    raise(SIG_USR2);
    if (g_sfd_handled != 0) r = -12;
    sigprocmask(1 /* SIG_UNBLOCK */, &usr2, 0);
    if (g_sfd_handled != 1) r = -12;
    sigaction(SIG_USR2, &was, 0);
out:
    close(fd);
    sigprocmask(2 /* SIG_SETMASK */, &old, 0);
    return r;
}

/*
 * getopt, getopt_long and getopt_long_only, bionic's (OpenBSD's), as Apple Music's libmediaplatform.so parses an argument
 * vector of its own: short options with and without arguments, joined or apart, an optional one; long ones by name, by
 * abbreviation, with "=value" and with the value apart, one that sets a flag; the arguments that are not options moved
 * after the options (optind left on the first of them), "--" ending them, '-' in front returning each as option 1, getopt
 * stopping at the first; '?' for what is unknown, ':' for a missing argument where the string begins with ':' (optopt
 * the letter); getopt_long_only's "-name"; optind 0 starting over. 10, or the negated step that failed.
 */
typedef struct { const char *name; int has_arg; int *flag; int val; } t_option;
int getopt(int, char *const *, const char *);
int getopt_long(int, char *const *, const char *, const t_option *, int *);
int getopt_long_only(int, char *const *, const char *, const t_option *, int *);
extern char *optarg;
extern int opterr, optopt, optreset;

int t_getopt(void)
{
    static int verbose;
    const t_option longs[] = { { "output", 1, 0, 'o' }, { "level", 2, 0, 'l' }, { "verbose", 0, &verbose, 7 }, { "version", 0, 0, 'V' },
                               { 0, 0, 0, 0 } };
    char a1[] = "prog", a2[] = "-ab", a3[] = "file1", a4[] = "-o", a5[] = "out.txt", a6[] = "--outp=x.bin", a7[] = "--level",
         a8[] = "file2", a9[] = "--verbose", a10[] = "--level=3", a11[] = "--", a12[] = "-a", a13[] = "-cfoo";
    char *v1[] = { a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, 0 };
    char seen[64];
    int n = 0, c, index = -1;
    opterr = 0;
    optind = 0;                                      /* (starts the parse over, whatever an earlier one left) */
    verbose = 0;
    while ((c = getopt_long(12, v1, "abo:l::c:", longs, &index)) != -1 && n < 60) {
        seen[n++] = (char)c;
        if (c == 'o' && !(optarg && (!strcmp(optarg, "out.txt") || !strcmp(optarg, "x.bin")))) return -1;
        if (c == 'l' && optarg && strcmp(optarg, "3")) return -1;
    }
    /* a, b, o out.txt, o x.bin (abbreviated), l with none, the flag's 0, l 3; then "--": the rest are not options. */
    if (n != 7 || seen[0] != 'a' || seen[1] != 'b' || seen[2] != 'o' || seen[3] != 'o' || seen[4] != 'l' || seen[5] != 0 || seen[6] != 'l') return -2;
    if (verbose != 7 || index != 1) return -2;
    /* The non-options moved after the options, past "--": optind on the first of them. */
    if (optind != 9 || strcmp(v1[9], "file1") || strcmp(v1[10], "file2") || strcmp(v1[11], "-a")) return -3;
    /* getopt stops at the first non-option, and leaves the vector as it was. */
    {
        char *v2[] = { a1, a12, a3, a13, 0 };
        optind = 0;
        if (getopt(4, v2, "ac:") != 'a' || getopt(4, v2, "ac:") != -1 || optind != 2 || v2[2] != a3) return -4;
    }
    /* '-' in front: each non-option as option 1, in its place. */
    {
        char b2[] = "x", b3[] = "-a", b4[] = "y";
        char *v3[] = { a1, b2, b3, b4, 0 };
        optind = 0;
        if (getopt_long(4, v3, "-a", longs, 0) != 1 || strcmp(optarg, "x") || getopt_long(4, v3, "-a", longs, 0) != 'a'
            || getopt_long(4, v3, "-a", longs, 0) != 1 || strcmp(optarg, "y") || getopt_long(4, v3, "-a", longs, 0) != -1)
            return -5;
    }
    /* Unknown options and missing arguments: '?', or ':' where the string begins with ':', optopt the letter. */
    {
        char b2[] = "-z", b3[] = "-c";
        char *v4[] = { a1, b2, b3, 0 };
        optind = 0;
        if (getopt_long(3, v4, ":c:", longs, 0) != '?' || optopt != 'z' || getopt_long(3, v4, ":c:", longs, 0) != ':' || optopt != 'c') return -6;
        optind = 0;
        if (getopt_long(3, v4, "c:", longs, 0) != '?' || getopt_long(3, v4, "c:", longs, 0) != '?' || optopt != 'c') return -6;
    }
    /* An ambiguous abbreviation ("--ver": verbose or version) and an unknown long option are '?'; --output with no value ':'. */
    {
        char b2[] = "--ver", b3[] = "--nothing", b4[] = "--output";
        char *v5[] = { a1, b2, b3, b4, 0 };
        optind = 0;
        if (getopt_long(4, v5, ":", longs, 0) != '?' || getopt_long(4, v5, ":", longs, 0) != '?' || getopt_long(4, v5, ":", longs, 0) != ':'
            || optopt != 'o')
            return -7;
    }
    /* getopt_long_only: "-output name" is the long option, "-a" a short one where no long name begins so. */
    {
        char b2[] = "-output", b3[] = "name", b4[] = "-a";
        char *v6[] = { a1, b2, b3, b4, 0 };
        optind = 0;
        if (getopt_long_only(4, v6, "a", longs, &index) != 'o' || strcmp(optarg, "name") || index != 0 || getopt_long_only(4, v6, "a", longs, 0) != 'a'
            || getopt_long_only(4, v6, "a", longs, 0) != -1)
            return -8;
    }
    /* A value apart for a long option, and a joined short one ("-cfoo"). */
    {
        char b2[] = "--output", b3[] = "f.txt";
        char *v7[] = { a1, b2, b3, a13, 0 };
        optind = 0;
        if (getopt_long(4, v7, "c:", longs, 0) != 'o' || strcmp(optarg, "f.txt") || getopt_long(4, v7, "c:", longs, 0) != 'c' || strcmp(optarg, "foo")
            || getopt_long(4, v7, "c:", longs, 0) != -1 || optind != 4)
            return -9;
    }
    /* optreset starts over too. */
    {
        char *v8[] = { a1, a12, 0 };
        optind = 1;
        optreset = 1;
        if (getopt(2, v8, "a") != 'a' || getopt(2, v8, "a") != -1) return -10;
    }
    opterr = 1;
    optind = 1;
    return 10;
}

/* A deep enough frame to need the stack protector's cookie, when built with it. */
int t_stack(const char *s)
{
    char buf[64];
    strcpy(buf, s);
    return (int)strlen(buf);
}


/* libc inline hooks must modify guest entries, never the host's text. Copy the
 * overwritten instructions and jump back, as Android hook installers do.
 * (32-bit ARM's: the hookable entries are made for Thumb's hooks, arm/mg_stubs.) */
int mprotect(void *, size_t, int);
#if defined(__arm__)
void *sysv_signal(int, void *);
static void *(*hook_original)(int, void *);
static int hook_calls;
static void *hook_signal(int sig, void *handler)
{
    hook_calls++;
    return hook_original(sig, handler);
}
static void hook_abort(void) { hook_calls++; }
static void hook_handler(int sig) { (void)sig; }
static void hook_jump(unsigned char *p, void *to)
{
    unsigned short op[2] = { 0xf8df, 0xf000 }; /* ldr.w pc, [pc, #0] */
    unsigned addr = (unsigned)(size_t)to;
    memcpy(p, op, 4);
    memcpy(p + 4, &addr, 4);
}
int t_libc_inline_hook(void)
{
    void *libc = dlopen("libc.so", 0);
    void *entry = dlsym(libc, "sysv_signal"), *ab = dlsym(libc, "abort");
    unsigned char *code = (void *)((size_t)entry & ~(size_t)1);
    unsigned char *abort_code = (void *)((size_t)ab & ~(size_t)1);
    unsigned char saved[8], abort_saved[8], *tramp;
    void *page = (void *)((size_t)code & ~(size_t)4095);
    void *abort_page = (void *)((size_t)abort_code & ~(size_t)4095);
    int (*flush)(long, long, long) = dlsym(libc, "cacheflush");
    void *old;
    int result = 0;
    if (!entry || !ab || !flush || !(1 & (size_t)entry) || page == abort_page) return -1;
    if (entry != (void *)sysv_signal || dlsym(libc, "sysv_signal") != entry) return -2;
    tramp = mmap(0, 4096, 3, 0x22, -1, 0);
    if (tramp == (void *)-1) return -3;
    memcpy(saved, code, 8);
    memcpy(abort_saved, abort_code, 8);
    memcpy(tramp, saved, 8);
    hook_jump(tramp + 8, (void *)((size_t)(code + 8) | 1));
    if (mprotect(tramp, 4096, 5)) { munmap(tramp, 4096); return -4; }
    hook_original = (void *)((size_t)tramp | 1);
    old = hook_original(10, 0);
    if (mprotect(page, 4096, 7)) { munmap(tramp, 4096); return -5; }
    hook_calls = 0;
    hook_jump(code, hook_signal);
    flush((long)code, (long)(code + 8), 0);
    /* Execute while still requested RWX, then request write access again as
     * hook installers do before restoring the prologue. */
    if (sysv_signal(10, hook_handler) != 0 || hook_calls != 1) result = -6;
    if (mprotect(page, 4096, 7)) return -14;
    memcpy(code, saved, 8);
    flush((long)code, (long)(code + 8), 0);
    if (mprotect(page, 4096, 5)) result = -7;
    if (sysv_signal(10, old) != (void *)hook_handler || hook_calls != 1) result = -8;
    munmap(tramp, 4096);
    if (mprotect(abort_page, 4096, 7)) return -9;
    hook_jump(abort_code, hook_abort);
    flush((long)abort_code, (long)(abort_code + 8), 0);
    if (mprotect(abort_page, 4096, 5)) return -10;
    ((void (*)(void))ab)();
    if (hook_calls != 2) result = -11;
    if (mprotect(abort_page, 4096, 7)) return -12;
    memcpy(abort_code, abort_saved, 8);
    flush((long)abort_code, (long)(abort_code + 8), 0);
    if (mprotect(abort_page, 4096, 5)) return -13;
    return result;
}
#endif

/* An inline hook on a function of the app's own library, as Instagram's
 * libdistract puts one on its libc++_shared.so: the page, asked to be writable
 * and executable at once, is written to and run, asked again, written to and
 * run. The function has a page of its own, as the hooked code is in another
 * library than the hook's: code that writes to its own page needs a write fault
 * told from an execute fault, which qemu does not tell. The jump is each
 * processor's own: ldr pc on ARM, `jmp *0(%rip)` and its address on x86_64,
 * jmp rel32 on x86, ldr x16 and br x16 on ARM64 (the function long enough to
 * take it). */
int own_hook(int a) { return a + 100; }
__attribute__((noinline, aligned(4096))) int own_hooked(int a)
{
#if defined(__x86_64__) || defined(__aarch64__)
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop");
#else
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop");
#endif
    return a + 1;
}
#if !defined(__arm__)
/* What makes written code runnable: nothing on the x86s, whose caches keep up with a write; ARM64's cache maintenance. */
static void flush_code(unsigned char *start, unsigned char *end)
{
#if defined(__aarch64__)
    unsigned char *p;
    for (p = (unsigned char *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish" : : : "memory");
    for (p = (unsigned char *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("ic ivau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish\n isb" : : : "memory");
#else
    (void)start;
    (void)end;
#endif
}

__attribute__((aligned(4096))) int t_own_code_hook(void)
{
    int (*volatile fn)(int) = own_hooked;
    unsigned char *code = (unsigned char *)(size_t)fn, saved[16], jump[16];
    void *page = (void *)((size_t)code & ~(size_t)4095);
    size_t to = (size_t)own_hook, n;
    int result = 0;
    if (((size_t)code & 4095) || ((size_t)t_own_code_hook & ~(size_t)4095) == (size_t)page) return -1;
#if defined(__x86_64__)
    jump[0] = 0xff;                                   /* jmp *0(%rip), the address after it */
    jump[1] = 0x25;
    memset(jump + 2, 0, 4);
    memcpy(jump + 6, &to, 8);
    n = 14;
#elif defined(__i386__)
    {
        int rel = (int)(to - ((size_t)code + 5));    /* jmp rel32 */
        jump[0] = 0xe9;
        memcpy(jump + 1, &rel, 4);
        n = 5;
    }
#else
    {
        static const unsigned op[2] = { 0x58000050u, 0xd61f0200u };   /* ldr x16, #8; br x16; the address after them */
        memcpy(jump, op, 8);
        memcpy(jump + 8, &to, 8);
        n = 16;
    }
#endif
    memcpy(saved, code, n);
    if (mprotect(page, 4096, 7)) return -2;
    memcpy(code, jump, n);
    flush_code(code, code + n);
    if (fn(1) != 101) result = -3;
    if (mprotect(page, 4096, 7)) return -4;
    memcpy(code, saved, n);
    flush_code(code, code + n);
    if (fn(1) != 2) result = -5;
    if (mprotect(page, 4096, 5)) return -6;
    if (fn(2) != 3) result = -7;
    return result;
}
#else
__attribute__((aligned(4096))) int t_own_code_hook(void)
{
    int (*volatile fn)(int) = own_hooked;
    size_t at = (size_t)fn;
    unsigned char *code = (unsigned char *)(at & ~(size_t)1), saved[8], jump[8];
    void *page = (void *)((size_t)code & ~(size_t)4095);
    void *libc = dlopen("libc.so", 0);
    int (*flush)(long, long, long) = dlsym(libc, "cacheflush");
    unsigned to = (unsigned)(size_t)own_hook;
    int result = 0;
    if (!flush || ((size_t)code & 4095) || ((size_t)t_own_code_hook & ~(size_t)4095) == (size_t)page) return -1;
    if (at & 1) {
        unsigned short op[2] = { 0xf8df, 0xf000 }; /* ldr.w pc, [pc, #0] */
        memcpy(jump, op, 4);
    } else {
        unsigned op = 0xe51ff004; /* ldr pc, [pc, #-4] */
        memcpy(jump, &op, 4);
    }
    memcpy(jump + 4, &to, 4);
    memcpy(saved, code, 8);
    if (mprotect(page, 4096, 7)) return -2;
    memcpy(code, jump, 8);
    flush((long)code, (long)(code + 8), 0);
    if (fn(1) != 101) result = -3;
    if (mprotect(page, 4096, 7)) return -4;
    memcpy(code, saved, 8);
    flush((long)code, (long)(code + 8), 0);
    if (fn(1) != 2) result = -5;
    if (mprotect(page, 4096, 5)) return -6;
    if (fn(2) != 3) result = -7;
    return result;
}

/* The way libdistract hooks a function: its first instruction made a trap
 * (Thumb's udf #0xfa, which the phone's system keeps for itself; an ARM udf in
 * ARM state), and a SIGILL handler that moves the ucontext's pc to the hook.
 * (32-bit ARM's: the layer delivers such a trap to the app's handler there.) */
static int trap_calls;
static void trap_handler(int sig, void *info, void *context)
{
    unsigned *uc = context, to = (unsigned)(size_t)own_hook;
    (void)sig;
    if (((unsigned *)info)[0] != 4 || uc[23] != ((unsigned)(size_t)own_hooked & ~1u)) return;
    uc[23] = to & ~1u;                              /* arm_pc */
    uc[24] = (uc[24] & ~0x20u) | ((to & 1) << 5);   /* arm_cpsr's T bit */
    trap_calls++;
}
int t_trap_hook(void)
{
    int (*volatile fn)(int) = own_hooked;
    size_t at = (size_t)fn;
    unsigned char *code = (unsigned char *)(at & ~(size_t)1), saved[4];
    void *page = (void *)((size_t)code & ~(size_t)4095);
    t_sigaction act = { trap_handler, 0, 4, 0 }, old; /* SA_SIGINFO */
    unsigned short thumb_trap = 0xdefa;
    unsigned arm_trap = 0xe7ff4cfb;
    int result = 0;
    if (sigaction(4, &act, &old)) return -1;
    memcpy(saved, code, 4);
    if (mprotect(page, 4096, 7)) return -2;
    if (at & 1) memcpy(code, &thumb_trap, 2);
    else memcpy(code, &arm_trap, 4);
    if (mprotect(page, 4096, 5)) return -3;
    trap_calls = 0;
    if (fn(1) != 101 || trap_calls != 1) result = -4;
    if (fn(2) != 102 || trap_calls != 2) result = -5;
    if (mprotect(page, 4096, 7)) return -6;
    memcpy(code, saved, 4);
    if (mprotect(page, 4096, 5)) return -7;
    if (fn(1) != 2 || trap_calls != 2) result = -8;
    sigaction(4, &old, 0);
    return result;
}
#endif

#if defined(__x86_64__) || defined(__i386__)
/*
 * And as Facebook's Lyra hooks __cxa_init_primary_exception on x86_64 (issue #39): the function's first byte made sti,
 * which user code may not run -- Linux's answer a SIGSEGV with si_code SI_KERNEL and no address -- and then ud2, a SIGILL
 * with ILL_ILLOPN at the instruction; the handler moves the ucontext's instruction pointer to the hook (bionic's gregs at
 * 40 on x86_64, REG_RIP the 16th; at 20 on x86, REG_EIP the 14th; si_addr at 16 and 12).
 */
static int trap_calls;
static void trap_handler(int sig, void *info, void *context)
{
    int *si = info;
#if defined(__x86_64__)
    long *ip = (long *)((char *)context + 40) + 16;
    void *addr = *(void **)((char *)info + 16);
#else
    long *ip = (long *)((char *)context + 20) + 14;
    void *addr = *(void **)((char *)info + 12);
#endif
    if (si[0] != sig || *ip != (long)(size_t)own_hooked) return;
    if (sig == 11 ? (si[2] != 0x80 || addr) : (si[2] != 2 || addr != (void *)own_hooked)) return;
    *ip = (long)(size_t)own_hook;
    trap_calls++;
}
int t_trap_hook(void)
{
    int (*volatile fn)(int) = own_hooked;
    unsigned char *code = (unsigned char *)(size_t)fn, saved[2];
    void *page = (void *)((size_t)code & ~(size_t)4095);
    t_sigaction act = T_SIGACTION(trap_handler, 0, 4), old_segv, old_ill; /* SA_SIGINFO */
    int result = 0;
    if (sigaction(11, &act, &old_segv) || sigaction(4, &act, &old_ill)) return -1;
    memcpy(saved, code, 2);
    if (mprotect(page, 4096, 7)) return -2;
    code[0] = 0xfb;                                  /* sti */
    if (mprotect(page, 4096, 5)) return -3;
    trap_calls = 0;
    if (fn(1) != 101 || trap_calls != 1) result = -4;
    if (fn(2) != 102 || trap_calls != 2) result = -5;
    if (mprotect(page, 4096, 7)) return -6;
    code[0] = 0x0f;                                  /* ud2 */
    code[1] = 0x0b;
    if (mprotect(page, 4096, 5)) return -7;
    if (fn(3) != 103 || trap_calls != 3) result = -8;
    if (mprotect(page, 4096, 7)) return -9;
    memcpy(code, saved, 2);
    if (mprotect(page, 4096, 5)) return -10;
    if (fn(1) != 2 || trap_calls != 3) result = -11;
    sigaction(11, &old_segv, 0);
    sigaction(4, &old_ill, 0);
    return result;
}

/*
 * Code that writes the page it runs from, as Titanium Backup's libtitanium.so decrypts its code: a function on a page of
 * its own, asked to be writable and executable at once, xors a byte of that page twice and returns. Flipped writable for
 * the write and executable for the instruction, it would never get past the write. 0 when it returned with the byte as it
 * was. (The x86s alone: qemu, which runs the ARM tests, does not tell a write fault from an execute fault.)
 */
__attribute__((noinline, aligned(4096))) int self_writer(volatile unsigned char *b)
{
    *b ^= 0x5a;
    *b ^= 0x5a;
    return 7;
}
__attribute__((aligned(4096))) int t_self_writing_page(void)
{
    int (*volatile fn)(volatile unsigned char *) = self_writer;
    unsigned char *code = (unsigned char *)(size_t)fn;
    void *page = (void *)((size_t)code & ~(size_t)4095);
    volatile unsigned char *target = code + 2048;
    unsigned char before;
    if (((size_t)code & 4095) || ((size_t)t_self_writing_page & ~(size_t)4095) == (size_t)page) return -1;
    if (mprotect(page, 4096, 7)) return -2;
    before = *target;
    if (fn(target) != 7 || *target != before) return -3;
    if (mprotect(page, 4096, 5)) return -4;
    return 0;
}
#endif

/*
 * A wait is woken by what it waits on, whatever else other threads wait for: two threads pass a byte back and forth over
 * two pipes `rounds` times while `idle` other threads wait in epoll_wait, each on an eventfd of its own, as an app's
 * Loopers do. The microseconds the passing took, or the negated step that failed.
 */
int eventfd(unsigned, int);
static int g_idle_fd[64], g_ping[2], g_pong[2];
static volatile int g_idle_in;

static void *idle_waiter(void *arg)
{
    int i = (int)(long)arg, ep = epoll_create1(0);
    t_epoll_event ev[2];
    memset(ev, 0, sizeof(ev));
    ev[0].events = 1;                                /* EPOLLIN */
    if (ep < 0 || epoll_ctl(ep, 1, g_idle_fd[i], ev) != 0) return (void *)-1L;
    __sync_fetch_and_add(&g_idle_in, 1);
    epoll_wait(ep, ev, 2, -1);
    close(ep);
    return 0;
}

static void *ponger(void *arg)
{
    int rounds = (int)(long)arg, i;
    char b;
    for (i = 0; i < rounds; i++)
        if (read(g_ping[0], &b, 1) != 1 || write(g_pong[1], &b, 1) != 1) return (void *)-1L;
    return 0;
}

long long t_wait_herd(int idle, int rounds)
{
    pthread_t t[64], p;
    int i;
    char b = 1;
    unsigned long long one = 1;
    struct t_timespec a, z;
    long until;
    if (idle > 64) idle = 64;
    if (pipe(g_ping) || pipe(g_pong)) return -1;
    g_idle_in = 0;
    for (i = 0; i < idle; i++) {
        g_idle_fd[i] = eventfd(0, 0);
        if (g_idle_fd[i] < 0 || pthread_create(&t[i], 0, idle_waiter, (void *)(long)i) != 0) return -2;
    }
    for (until = now_ms() + 10000; g_idle_in < idle && now_ms() < until;) usleep(1000);
    usleep(50000);                                   /* each is in its epoll_wait */
    if (pthread_create(&p, 0, ponger, (void *)(long)rounds) != 0) return -3;
    clock_gettime(1, &a);
    for (i = 0; i < rounds; i++)
        if (write(g_ping[1], &b, 1) != 1 || read(g_pong[0], &b, 1) != 1) return -4;
    clock_gettime(1, &z);
    pthread_join(p, 0);
    for (i = 0; i < idle; i++) {
        write(g_idle_fd[i], &one, 8);
        pthread_join(t[i], 0);
        close(g_idle_fd[i]);
    }
    close(g_ping[0]);
    close(g_ping[1]);
    close(g_pong[0]);
    close(g_pong[1]);
    return (long long)(z.tv_sec - a.tv_sec) * 1000000 + (z.tv_nsec - a.tv_nsec) / 1000;
}

/*
 * Mutexes under contention: `threads` threads take a normal mutex and a recursive one (that twice over) `iters` times
 * each, round after round, every round started and its ends counted through two semaphores, until `ms` milliseconds have
 * gone by and at least a hundred rounds are done. A round in which ten seconds go by without another of its threads
 * ending has stalled: a thread asleep on a mutex nobody holds, as one was left when a woken waiter that lost the race took
 * the lock as uncontended (mg_pthread.c, mutex_acquire). Its sleepers are then woken by hand, FUTEX_WAKE on the mutexes'
 * words, until the round ends, and the rounds stop there, so that the check fails rather than hangs. The rounds done; or
 * -1 the threads could not be made, -2 a round stalled, -3 a count is wrong (two threads were inside one mutex at once),
 * -4 the round did not end even so.
 */
int sem_timedwait(t_sem *, const struct t_timespec *);
static pthread_mutex_t g_stress_lock = T_MUTEX_INITIALIZER, g_stress_rlock = T_RECURSIVE_MUTEX_INITIALIZER;
static t_sem g_stress_go, g_stress_done;
static volatile int g_stress_stop;
static int g_stress_iters, g_stress_count, g_stress_rcount;

static void *stress_worker(void *arg)
{
    int i;
    (void)arg;
    for (;;) {
        sem_wait(&g_stress_go);
        if (g_stress_stop) return 0;
        for (i = 0; i < g_stress_iters; i++) {
            pthread_mutex_lock(&g_stress_lock);
            g_stress_count++;
            pthread_mutex_unlock(&g_stress_lock);
            pthread_mutex_lock(&g_stress_rlock);
            pthread_mutex_lock(&g_stress_rlock);
            g_stress_rcount++;
            pthread_mutex_unlock(&g_stress_rlock);
            pthread_mutex_unlock(&g_stress_rlock);
        }
        sem_post(&g_stress_done);
    }
}

/* One more of the round's threads has ended, waited for up to `ms`: sem_timedwait's deadline is on the realtime clock. */
static int stress_ended(long ms)
{
    struct t_timespec at;
    clock_gettime(0, &at);
    at.tv_sec += ms / 1000;
    at.tv_nsec += (ms % 1000) * 1000000;
    if (at.tv_nsec >= 1000000000) {
        at.tv_sec++;
        at.tv_nsec -= 1000000000;
    }
    return sem_timedwait(&g_stress_done, &at) == 0;
}

int t_mutex_stress(int threads, int iters, int ms)
{
    pthread_t t[32];
    int made, i, ended, rounds = 0, result = 0;
    long start = now_ms(), until;
    if (threads > 32) threads = 32;
    g_stress_iters = iters;
    g_stress_count = g_stress_rcount = 0;
    g_stress_stop = 0;
    sem_init(&g_stress_go, 0, 0);
    sem_init(&g_stress_done, 0, 0);
    for (made = 0; made < threads && pthread_create(&t[made], 0, stress_worker, 0) == 0; made++) { }
    if (made < threads) result = -1;
    while (!result && (rounds < 100 || now_ms() - start < ms) && rounds < 100000) {
        for (i = 0; i < threads; i++) sem_post(&g_stress_go);
        for (ended = 0; ended < threads && stress_ended(10000); ended++) { }
        if (ended < threads) {
            __android_log_print(5, "t_basic", "mutex round %d stalled: %d of %d threads ended, the mutexes' words %08x and %08x",
                                rounds, ended, threads, *(volatile unsigned *)&g_stress_lock, *(volatile unsigned *)&g_stress_rlock);
            for (until = now_ms() + 10000; ended < threads && now_ms() < until;) {
                syscall(NR_futex, &g_stress_lock, 1 /* FUTEX_WAKE */, 0x7FFFFFFF, 0, 0, 0);
                syscall(NR_futex, &g_stress_rlock, 1, 0x7FFFFFFF, 0, 0, 0);
                if (stress_ended(1)) ended++;
            }
            /* (Threads still inside a round are left as they are: they would never take the stop.) */
            if (ended < threads) return -4;
            result = -2;
        }
        rounds++;
    }
    g_stress_stop = 1;
    for (i = 0; i < made; i++) sem_post(&g_stress_go);
    for (i = 0; i < made; i++) pthread_join(t[i], 0);
    if (result) return result;
    if (g_stress_count != rounds * threads * iters || g_stress_rcount != rounds * threads * iters) return -3;
    return rounds;
}

/*
 * A writer that gives up lets in the readers it held back: this thread holds a read lock, a writer waits for the lock
 * until 300 ms on, and a reader that comes after it waits behind it (writers first). Once the writer has given up nothing
 * keeps the reader out, though this thread still reads. 0, or the step that failed: 1 the first read lock, 2 a thread
 * not made, 3 the writer never seemed to wait, 4 the writer did not end with ETIMEDOUT, 5 the reader was still kept out
 * three seconds on, 6 the reader's lock failed.
 */
typedef struct { int private_[14]; } t_rwlock;    /* bionic's pthread_rwlock_t: 40 bytes on the 32-bit ABIs, 56 on the 64-bit ones */
int pthread_rwlock_rdlock(t_rwlock *);
int pthread_rwlock_tryrdlock(t_rwlock *);
int pthread_rwlock_timedwrlock(t_rwlock *, const struct t_timespec *);
int pthread_rwlock_unlock(t_rwlock *);
static t_rwlock g_rw;
static volatile int g_rw_reader_in;

static void *rw_writer(void *arg)
{
    struct t_timespec at;
    int e;
    (void)arg;
    clock_gettime(0, &at);
    at.tv_nsec += 300000000;
    if (at.tv_nsec >= 1000000000) {
        at.tv_sec++;
        at.tv_nsec -= 1000000000;
    }
    e = pthread_rwlock_timedwrlock(&g_rw, &at);
    if (e == 0) pthread_rwlock_unlock(&g_rw);
    return (void *)(long)e;
}

static void *rw_reader(void *arg)
{
    (void)arg;
    if (pthread_rwlock_rdlock(&g_rw) != 0) return (void *)-1L;
    g_rw_reader_in = 1;
    pthread_rwlock_unlock(&g_rw);
    return 0;
}

int t_rwlock_writer_gives_up(void)
{
    pthread_t w, r;
    void *wrote = 0, *read = 0;
    long until;
    int e = 0, reader = 0, in = 0;
    g_rw_reader_in = 0;
    if (pthread_rwlock_rdlock(&g_rw) != 0) return 1;
    if (pthread_create(&w, 0, rw_writer, 0) != 0) {
        pthread_rwlock_unlock(&g_rw);
        return 2;
    }
    /* The writer is waiting once another read lock is refused. */
    for (until = now_ms() + 3000; now_ms() < until && (e = pthread_rwlock_tryrdlock(&g_rw)) == 0;) {
        pthread_rwlock_unlock(&g_rw);
        usleep(1000);
    }
    if (e == 16 /* EBUSY */ && pthread_create(&r, 0, rw_reader, 0) == 0) {
        reader = 1;
        for (until = now_ms() + 3000; !g_rw_reader_in && now_ms() < until;) usleep(1000);
        in = g_rw_reader_in;
    }
    pthread_rwlock_unlock(&g_rw);
    pthread_join(w, &wrote);
    if (reader) pthread_join(r, &read);
    if (e != 16) return 3;
    if (!reader) return 2;
    if ((long)wrote != 110 /* ETIMEDOUT */) return 4;
    if (!in) return 5;
    return read ? 6 : 0;
}

/*
 * A timed rwlock wait ends at its deadline, however often it is woken before then: ten threads hold read locks, a
 * writer waits for the lock until 250 ms on, and from when it began the readers let go one by one every 100 ms, the
 * last a second on. Each unlock wakes the writer; while each of its waits was given the whole timeout again, it waited
 * on until the last reader had gone and took the lock. The writer's result (ETIMEDOUT), the milliseconds it waited in
 * *ms; or -1 a thread not made, -2 the read locks not all had within three seconds, -3 the writer still waiting five
 * seconds on. Every wait here is bounded: threads that have not ended by then are left as they are.
 */
enum { RWD_READERS = 10 };
static t_rwlock g_rwd;
static volatile int g_rwd_in, g_rwd_ended, g_rwd_done, g_rwd_result, g_rwd_ms;
static volatile long g_rwd_start;                    /* when the writer began, on now_ms()'s clock; 0 until then */

static void *rwd_reader(void *arg)
{
    long i = (long)arg, until, left;
    if (pthread_rwlock_rdlock(&g_rwd) == 0) {
        __sync_fetch_and_add(&g_rwd_in, 1);
        for (until = now_ms() + 5000; !g_rwd_start && now_ms() < until;) usleep(1000);
        until = (g_rwd_start ? g_rwd_start : now_ms()) + (i + 1) * 100;
        while ((left = until - now_ms()) > 0) usleep((unsigned)left * 1000);
        pthread_rwlock_unlock(&g_rwd);
    }
    __sync_fetch_and_add(&g_rwd_ended, 1);
    return 0;
}

static void *rwd_writer(void *arg)
{
    struct t_timespec at;
    long began;
    (void)arg;
    clock_gettime(0, &at);
    at.tv_nsec += 250000000;
    if (at.tv_nsec >= 1000000000) {
        at.tv_sec++;
        at.tv_nsec -= 1000000000;
    }
    g_rwd_start = began = now_ms();
    g_rwd_result = pthread_rwlock_timedwrlock(&g_rwd, &at);
    g_rwd_ms = (int)(now_ms() - began);
    if (g_rwd_result == 0) pthread_rwlock_unlock(&g_rwd);
    g_rwd_done = 1;
    return 0;
}

int t_rwlock_deadline(int *ms)
{
    pthread_t r[RWD_READERS], w;
    int made, i, result;
    long until;
    g_rwd_in = g_rwd_ended = g_rwd_done = 0;
    g_rwd_start = 0;
    g_rwd_ms = -1;
    for (made = 0; made < RWD_READERS && pthread_create(&r[made], 0, rwd_reader, (void *)(long)made) == 0; made++) { }
    for (until = now_ms() + 3000; g_rwd_in < made && now_ms() < until;) usleep(1000);
    result = made < RWD_READERS ? -1 : g_rwd_in < made ? -2 : 0;
    if (!result && pthread_create(&w, 0, rwd_writer, 0) != 0) result = -1;
    if (!result) {
        for (until = now_ms() + 5000; !g_rwd_done && now_ms() < until;) usleep(1000);
        if (g_rwd_done) pthread_join(w, 0);
        result = g_rwd_done ? g_rwd_result : -3;
    }
    if (!g_rwd_start) g_rwd_start = now_ms();       /* (with no writer the readers let go all the same) */
    for (until = now_ms() + 3000; g_rwd_ended < made && now_ms() < until;) usleep(1000);
    if (g_rwd_ended == made)
        for (i = 0; i < made; i++) pthread_join(r[i], 0);
    *ms = g_rwd_ms;
    return result;
}

/*
 * What Go's runtime calls by number, past libc: nanosleep, rt_sigprocmask (a 64-bit set; another size refused), madvise
 * and mincore on a page of its own, epoll_pwait, fcntl, and fallocate with its offset and length in register pairs (a
 * mode other than 0 refused). 0, or the step that failed.
 *
 * A 64-bit offset or length is two words on the 32-bit ABIs, after a pad where ARM's pair has to begin at an even
 * register; one word on the 64-bit ones.
 */
#if defined(__arm__)
#define ARG64(v) v, 0
#define PAIR_PAD 0,
#elif defined(__i386__)
#define ARG64(v) v, 0
#define PAIR_PAD
#else
#define ARG64(v) (long)(v)
#define PAIR_PAD
#endif

int t_go_calls(const char *dir)
{
    struct { long sec, nsec; } nap = { 0, 2000000 };
    unsigned set[2] = { 1u << 9, 0 }, old[2] = { 0, 0 }, st[ST_WORDS];
    unsigned char vec[1];
    char path[256];
    void *page;
    int ep, fd;
    if (syscall(NR_nanosleep, &nap, 0) != 0) return 1;
    if (syscall(NR_rt_sigprocmask, 0 /* SIG_BLOCK */, set, 0, 8) != 0 || syscall(NR_rt_sigprocmask, 0, 0, old, 8) != 0 || !(old[0] & (1u << 9))) return 2;
    if (syscall(NR_rt_sigprocmask, 1 /* SIG_UNBLOCK */, set, 0, 8) != 0 || syscall(NR_rt_sigprocmask, 0, 0, old, 4) != -1 || *__errno() != 22) return 3;
    page = mmap(0, 4096, 3, 0x22, -1, 0);
    if (page == (void *)-1) return 4;
    ((char *)page)[0] = 1;
    if (syscall(NR_madvise, page, 4096, 4 /* MADV_DONTNEED */) != 0 || syscall(NR_mincore, page, 4096, vec) != 0) return 5;
    munmap(page, 4096);
    ep = epoll_create1(0);
    if (ep < 0 || syscall(NR_epoll_pwait, ep, st, 4, 0, 0, 8) != 0 || syscall(NR_fcntl, ep, 1 /* F_GETFD */, 0) < 0) return 6;
    close(ep);
    snprintf(path, sizeof(path), "%s/fallocated.bin", dir);
    fd = open(path, 0102, 0600);                       /* O_RDWR | O_CREAT */
    if (fd < 0) return 7;
    if (syscall(NR_fallocate, fd, 0, ARG64(0), ARG64(8192)) != 0 || fstat(fd, st) != 0 || st[ST_SIZE] != 8192) return 8;
    if (syscall(NR_fallocate, fd, 1 /* FALLOC_FL_KEEP_SIZE */, ARG64(0), ARG64(4096)) != -1 || *__errno() != 95) return 9;
    close(fd);
    unlink(path);
    return 0;
}

/*
 * Go's net and os packages by number, past libc, as Psiphon's tunnel core in WhatsApp's libgojni.so makes the calls: a
 * TCP socket listening on loopback (non-blocking, as Go's are), one connecting to it, accepted, a few bytes each way, the
 * ends' names, its error and its end; a socket pair with a message each way; splice refused as for sockets (EINVAL); a
 * file locked, grown, written and read at offsets (each in a register pair after a pad) and synced; mapped read-only and
 * shared, showing what is written to it afterwards, as Bolt reads its database; a directory's entries, twice; the limit on
 * descriptors, the system's name and the ids. 0, or the step that failed. (Only 32-bit ARM has send and recv by number,
 * the others sendto and recvfrom; ARM64 has ppoll and no poll; O_DIRECTORY is x86's own number on the x86s.)
 */
#if defined(__arm__)
#define SYS_SEND(fd, buf, n) syscall(NR_send, fd, buf, n, 0)
#define SYS_RECV(fd, buf, n) syscall(NR_recv, fd, buf, n, 0)
#else
#define SYS_SEND(fd, buf, n) syscall(NR_sendto, fd, buf, n, 0, 0, 0)
#define SYS_RECV(fd, buf, n) syscall(NR_recvfrom, fd, buf, n, 0, 0, 0)
#endif
#if defined(__aarch64__)
static const struct t_timespec five_s = { 5, 0 };
#define SYS_POLL(pf, n) syscall(NR_ppoll, pf, n, &five_s, 0, 8)
#else
#define SYS_POLL(pf, n) syscall(NR_poll, pf, n, 5000)
#endif
#if defined(__x86_64__) || defined(__i386__)
#define O_DIRECTORY_ 0200000
#else
#define O_DIRECTORY_ 040000
#endif

int t_go_net_files(const char *dir)
{
    struct { unsigned short family, port; unsigned addr; unsigned char zero[8]; } sa, peer;
    struct { void *base; size_t len; } io;
    struct { void *name; unsigned namelen; void *iov; size_t iovlen; void *control; size_t controllen; int flags; } m;
    struct { unsigned long long cur, max; } lim;
    t_pollfd pf;
    unsigned len, one = 1, st[ST_WORDS];
    int ls, cs, as, sv[2], fd, fd2, dfd, n, off, found = 0, err = -1;
    char buf[64], path[256], ents[2048];
    unsigned char *map;
    ls = syscall(NR_socket, 2 /* AF_INET */, 1 /* SOCK_STREAM */ | 04000 /* SOCK_NONBLOCK */ | 02000000 /* SOCK_CLOEXEC */, 0);
    if (ls < 0) return 1;
    if (syscall(NR_setsockopt, ls, 1 /* SOL_SOCKET */, 2 /* SO_REUSEADDR */, &one, 4) != 0) return 2;
    memset(&sa, 0, sizeof(sa));
    sa.family = 2;
    sa.addr = 0x0100007F;                              /* 127.0.0.1 */
    if (syscall(NR_bind, ls, &sa, sizeof(sa)) != 0 || syscall(NR_listen, ls, 8) != 0) return 3;
    len = sizeof(sa);
    if (syscall(NR_getsockname, ls, &sa, &len) != 0 || !sa.port) return 4;
    cs = syscall(NR_socket, 2, 1, 0);
    if (cs < 0 || syscall(NR_connect, cs, &sa, sizeof(sa)) != 0) return 5;
    pf.fd = ls;
    pf.events = 1;                                     /* POLLIN */
    pf.revents = 0;
    if (SYS_POLL(&pf, 1) != 1) return 6;
    len = sizeof(peer);
    as = syscall(NR_accept4, ls, &peer, &len, 02000000);
    if (as < 0) return 7;
    if (syscall(NR_sendto, cs, "ping", 4, 0, 0, 0) != 4) return 8;
    pf.fd = as;
    if (SYS_POLL(&pf, 1) != 1 || syscall(NR_recvfrom, as, buf, sizeof(buf), 0, 0, 0) != 4 || memcmp(buf, "ping", 4)) return 9;
    if (SYS_SEND(as, "pong", 4) != 4 || SYS_RECV(cs, buf, sizeof(buf)) != 4 || memcmp(buf, "pong", 4)) return 10;
    len = sizeof(peer);
    if (syscall(NR_getpeername, cs, &peer, &len) != 0 || peer.port != sa.port) return 11;
    len = 4;
    if (syscall(NR_getsockopt, cs, 1, 4 /* SO_ERROR */, &err, &len) != 0 || err != 0) return 12;
    if (syscall(NR_shutdown, cs, 1 /* SHUT_WR */) != 0 || SYS_POLL(&pf, 1) != 1 || syscall(NR_recvfrom, as, buf, sizeof(buf), 0, 0, 0) != 0) return 13;
    close(as);
    close(cs);
    close(ls);
    if (syscall(NR_socketpair, 1 /* AF_UNIX */, 1, 0, sv) != 0) return 14;
    memset(&m, 0, sizeof(m));
    io.base = "hello";
    io.len = 5;
    m.iov = &io;
    m.iovlen = 1;
    if (syscall(NR_sendmsg, sv[0], &m, 0) != 5) return 15;
    io.base = buf;
    io.len = sizeof(buf);
    if (syscall(NR_recvmsg, sv[1], &m, 0) != 5 || memcmp(buf, "hello", 5)) return 16;
    close(sv[0]);
    close(sv[1]);
    if (syscall(NR_splice, 0, 0, 0, 0, 0, 0) != -1 || *__errno() != 22) return 17;
    snprintf(path, sizeof(path), "%s/bolt.db", dir);
    fd = open(path, 01102, 0600);                      /* O_RDWR | O_CREAT | O_TRUNC */
    if (fd < 0) return 18;
    if (syscall(NR_flock, fd, 2 | 4 /* LOCK_EX | LOCK_NB */) != 0) return 19;
    if (syscall(NR_ftruncate, fd, PAIR_PAD ARG64(3 * 4096)) != 0 || fstat(fd, st) != 0 || st[ST_SIZE] != 3 * 4096) return 20;
    if (syscall(NR_pwrite64, fd, "meta", 4, PAIR_PAD ARG64(4096)) != 4) return 21;
    if (syscall(NR_pread64, fd, buf, 4, PAIR_PAD ARG64(4096)) != 4 || memcmp(buf, "meta", 4)) return 22;
    if (syscall(NR_fdatasync, fd) != 0) return 23;
    map = mmap(0, 4 * 4096, 1 /* PROT_READ */, 1 /* MAP_SHARED */, fd, 0);
    if (map == (void *)-1) return 24;
    if (memcmp(map + 4096, "meta", 4)) return 25;
    if (syscall(NR_pwrite64, fd, "page", 4, PAIR_PAD ARG64(2 * 4096 + 8)) != 4 || memcmp(map + 2 * 4096 + 8, "page", 4)) return 26;
    fd2 = open(path, 02);
    if (fd2 < 0) return 27;
    if (syscall(NR_ftruncate, fd2, PAIR_PAD ARG64(4 * 4096)) != 0 || pwrite(fd2, "grow", 4, 3 * 4096) != 4) return 28;
    close(fd2);
    if (memcmp(map + 3 * 4096, "grow", 4)) return 29;
    if (lseek(fd, 100, 0) != 100 || write(fd, "seq", 3) != 3 || memcmp(map + 100, "seq", 3)) return 30;
    munmap(map, 4 * 4096);
    close(fd);
    dfd = open(dir, O_DIRECTORY_ | 02000000);
    if (dfd < 0) return 31;
    while ((n = syscall(NR_getdents64, dfd, ents, sizeof(ents))) > 0) {
        for (off = 0; off < n;) {
            unsigned short reclen;
            memcpy(&reclen, ents + off + 16, 2);
            if (!reclen || reclen % 8) return 32;
            if (!strcmp(ents + off + 19, "bolt.db") && ents[off + 18] == 8 /* DT_REG */) found++;
            off += reclen;
        }
    }
    if (n < 0 || found != 1) return 33;
    if (lseek(dfd, 0, 0) != 0 || syscall(NR_getdents64, dfd, ents, sizeof(ents)) <= 0) return 34;
    close(dfd);
    unlink(path);
    if (syscall(NR_prlimit64, 0, 7 /* RLIMIT_NOFILE */, 0, &lim) != 0 || !lim.cur || lim.cur > lim.max) return 35;
    if (syscall(NR_uname, ents) != 0 || strcmp(ents, "Linux")) return 36;
    if (syscall(NR_getuid) < 0 || syscall(NR_getppid) < 0) return 37;
    return 0;
}

/*
 * /proc/self/map_files as Google Play's PairIP (libpairipcore.so) looks at it after it has mapped its own APK and read
 * maps: a file of three pages mapped read-only and shared from its second page is in maps with its offset and path, and in
 * map_files as a link named by its start and end in hex; readlink of the link, by path and from a descriptor of the
 * directory, is the file's path; lstat says a link, stat and open of it are refused (EPERM: an app may not follow one);
 * its first page unmapped, the rest is a mapping of its own, from the file's third page, and the old name is gone. And
 * status says no tracer and the system call filter, as Android's. 0, or the step that failed.
 */
typedef struct t_dirent {
    unsigned long long ino;
    long long off;
    unsigned short reclen;
    unsigned char type;
    char name[256];
} t_dirent;
void *opendir(const char *);
t_dirent *readdir(void *);
int closedir(void *);
long readlink(const char *, char *, size_t);
long readlinkat(int, const char *, char *, size_t);
int lstat(const char *, void *);
int fstatat(int, const char *, void *, int);

/* Whether /proc/self/maps has a line that begins with `start` and ends with " <path>". */
static int maps_has(const char *start, const char *path)
{
    char line[512];
    void *f = fopen("/proc/self/maps", "r");
    int found = 0;
    size_t s = strlen(start), p = strlen(path);
    if (!f) return 0;
    while (!found && fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        if (n && line[n - 1] == '\n') line[--n] = 0;
        found = n > s + p && !memcmp(line, start, s) && line[n - p - 1] == ' ' && !strcmp(line + n - p, path);
    }
    fclose(f);
    return found;
}

/*
 * The JNI function table in /proc/self/maps, as Discord Phoenix's runtime looks for it before it patches the table: the
 * page *env points into lies in a line of libart.so's, read-only (r--p), as ART's RELRO is; and the JavaVM's table too.
 * 0, or the step that failed.
 */
static int maps_line_of(t_word at, char *out, size_t size)
{
    char line[512];
    void *f = fopen("/proc/self/maps", "r");
    int found = 0;
    if (!f) return 0;
    while (!found && fgets(line, sizeof(line), f)) {
        unsigned long lo = 0, hi = 0;
        if (sscanf(line, "%lx-%lx", &lo, &hi) == 2 && lo <= (unsigned long)at && (unsigned long)at < hi) {
            snprintf(out, size, "%s", line);
            found = 1;
        }
    }
    fclose(f);
    return found;
}

int t_jni_table_in_maps(void *const *env, void *const *vm)
{
    char line[512];
    size_t n;
    if (!env || !*env || !vm || !*vm) return 1;
    if (!maps_line_of((t_word)(size_t)*env, line, sizeof(line))) return 2;
    n = strlen(line);
    if (n && line[n - 1] == '\n') line[--n] = 0;
    if (n < 10 || strcmp(line + n - 10, "/libart.so") || !strstr(line, " r--p ")) return 3;
    if (!maps_line_of((t_word)(size_t)*env + 239 * sizeof(void *), line, sizeof(line))) return 4;
    if (!maps_line_of((t_word)(size_t)*vm, line, sizeof(line)) || !strstr(line, "/libart.so")) return 5;
    /* A function's code (GetVersion's stub, jni/mg_jni.c) in libart.so's code, r-xp. */
    if (!maps_line_of((t_word)(size_t)((void *const *)*env)[4] & ~(t_word)1, line, sizeof(line)) || !strstr(line, " r-xp ") ||
        !strstr(line, "/libart.so"))
        return 6;
    return 0;
}

int t_map_files(const char *dir)
{
    static char page[4096];
    char path[256], name[64], link_path[128], link[300], start[64], line[256];
    unsigned st[ST_WORDS];
    unsigned char *map;
    void *d, *f;
    t_dirent *e;
    int fd, i, found = 0;
    long n;
    snprintf(path, sizeof(path), "%s/t_map_files.bin", dir);
    fd = open(path, 01102, 0600);                       /* O_RDWR | O_CREAT | O_TRUNC */
    if (fd < 0) return 1;
    for (i = 0; i < 3; i++) {
        memset(page, 'a' + i, sizeof(page));
        if (write(fd, page, sizeof(page)) != (ssize_t)sizeof(page)) return 1;
    }
    close(fd);
    fd = open(path, 0);
    if (fd < 0) return 2;
    map = mmap(0, 2 * 4096, 1, 1, fd, 4096);           /* PROT_READ, MAP_SHARED, from the second page */
    close(fd);
    if (map == (unsigned char *)-1 || map[0] != 'b' || map[4096] != 'c') return 2;
    snprintf(start, sizeof(start), "%08lx-%08lx r--s 00001000 ", (unsigned long)map, (unsigned long)(map + 2 * 4096));
    if (!maps_has(start, path)) return 3;
    snprintf(name, sizeof(name), "%lx-%lx", (unsigned long)map, (unsigned long)(map + 2 * 4096));
    d = opendir("/proc/self/map_files/");
    if (!d) return 4;
    while ((e = readdir(d)) != 0)
        if (!strcmp(e->name, name)) found = e->type == 10 ? 1 : -1;     /* DT_LNK */
    closedir(d);
    if (found != 1) return 5;
    snprintf(link_path, sizeof(link_path), "/proc/self/map_files/%s", name);
    n = readlink(link_path, link, sizeof(link) - 1);
    if (n != (long)strlen(path) || memcmp(link, path, (size_t)n)) return 6;
    if (lstat(link_path, st) != 0 || (st[ST_MODE] & 0170000) != 0120000) return 7;
    *__errno() = 0;
    if (stat(link_path, st) != -1 || *__errno() != 1) return 8;          /* EPERM */
    *__errno() = 0;
    if (open(link_path, 0) != -1 || *__errno() != 1) return 9;
    fd = open("/proc/self/map_files", O_DIRECTORY_ | 02000000);
    if (fd < 0) return 10;
    n = readlinkat(fd, name, link, sizeof(link) - 1);
    if (n != (long)strlen(path) || memcmp(link, path, (size_t)n)) return 11;
    if (fstatat(fd, name, st, 0x100 /* AT_SYMLINK_NOFOLLOW */) != 0 || (st[ST_MODE] & 0170000) != 0120000) return 12;
    close(fd);
    if (munmap(map, 4096) != 0) return 13;
    *__errno() = 0;
    if (lstat(link_path, st) != -1 || *__errno() != 2) return 14;         /* ENOENT */
    snprintf(link_path, sizeof(link_path), "/proc/self/map_files/%lx-%lx", (unsigned long)(map + 4096), (unsigned long)(map + 2 * 4096));
    n = readlink(link_path, link, sizeof(link) - 1);
    if (n != (long)strlen(path) || memcmp(link, path, (size_t)n)) return 15;
    snprintf(start, sizeof(start), "%08lx-%08lx r--s 00002000 ", (unsigned long)(map + 4096), (unsigned long)(map + 2 * 4096));
    if (!maps_has(start, path)) return 16;
    munmap(map + 4096, 4096);
    if (readlink(link_path, link, sizeof(link) - 1) != -1) return 17;
    unlink(path);
    f = fopen("/proc/self/status", "r");
    if (!f) return 18;
    found = 0;
    while (fgets(line, sizeof(line), f))
        if (!strcmp(line, "TracerPid:\t0\n") || !strcmp(line, "Seccomp:\t2\n")) found++;
    fclose(f);
    return found == 2 ? 0 : 19;
}

/*
 * The vDSO in the auxiliary vector (AT_SYSINFO_EHDR), read as Go's runtime reads it on Android: from /proc/self/auxv,
 * which has the same vector as the init functions' block, the page size and AT_RANDOM in it too; then the image as
 * runtime/vdso_linux.go reads one: the load offset from the first PT_LOAD, the dynamic table, the version LINUX_2.6
 * among the definitions, __vdso_clock_gettime of that version through the hash table's chain. Called, it says the
 * monotonic clock, between two readings of clock_gettime. 0, or the step that failed.
 *
 * Each processor's as its kernel's is: the vector in words of its own width, the image an ELF of its own class and
 * machine; ARM64's clock is __kernel_clock_gettime of LINUX_2.6.39 (vdso_linux_arm64.go), the others' as above.
 */
#if defined(__arm__)
enum { VDSO_MACHINE = 40, VDSO_VER_HASH = 0x3ae75f6, VDSO_FN_HASH = 0xd35ec75 };
#define VDSO_VER "LINUX_2.6"
#define VDSO_FN "__vdso_clock_gettime"
#elif defined(__aarch64__)
enum { VDSO_MACHINE = 183, VDSO_VER_HASH = 0x75fcb89, VDSO_FN_HASH = 0xb0cd725 };
#define VDSO_VER "LINUX_2.6.39"
#define VDSO_FN "__kernel_clock_gettime"
#elif defined(__x86_64__)
enum { VDSO_MACHINE = 62, VDSO_VER_HASH = 0x3ae75f6, VDSO_FN_HASH = 0xd35ec75 };
#define VDSO_VER "LINUX_2.6"
#define VDSO_FN "__vdso_clock_gettime"
#else
enum { VDSO_MACHINE = 3, VDSO_VER_HASH = 0x3ae75f6, VDSO_FN_HASH = 0xd35ec75 };
#define VDSO_VER "LINUX_2.6"
#define VDSO_FN "__vdso_clock_gettime"
#endif

int t_vdso(void)
{
    t_word file[128], ehdr = 0, pagesz = 0, random = 0;
    int fd = open("/proc/self/auxv", 0), got, k;
    if (fd < 0) return 10;
    got = read(fd, file, sizeof(file));
    close(fd);
    if (got <= 0 || got % (int)(2 * sizeof(t_word))) return 11;
    for (k = 0; k + 1 < got / (int)sizeof(t_word) && file[k]; k += 2) {
        if (file[k] == 33) ehdr = file[k + 1];
        if (file[k] == 6) pagesz = file[k + 1];
        if (file[k] == 25) random = file[k + 1];
    }
    if (file[k] != 0 || !ehdr || ehdr != g_init_vdso || pagesz != 4096 || !random) return 12;
#if defined(__LP64__)
    typedef struct { unsigned char ident[16]; unsigned short type, machine; unsigned version; unsigned long entry, phoff, shoff; unsigned flags;
                     unsigned short ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } t_ehdr;
    typedef struct { unsigned type, flags; unsigned long offset, vaddr, paddr, filesz, memsz, align; } t_phdr;
    typedef struct { long tag; unsigned long val; } t_dyn;
    typedef struct { unsigned name; unsigned char info, other; unsigned short shndx; unsigned long value, size; } t_sym;
#else
    typedef struct { unsigned char ident[16]; unsigned short type, machine; unsigned version, entry, phoff, shoff, flags;
                     unsigned short ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } t_ehdr;
    typedef struct { unsigned type, offset, vaddr, paddr, filesz, memsz, flags, align; } t_phdr;
    typedef struct { int tag; unsigned val; } t_dyn;
    typedef struct { unsigned name, value, size; unsigned char info, other; unsigned short shndx; } t_sym;
#endif
    typedef struct { unsigned short version, flags, ndx, cnt; unsigned hash, aux, next; } t_verdef;
    typedef int (*gettime_fn)(int, struct t_timespec *);
    const t_ehdr *h = (const t_ehdr *)(size_t)g_init_vdso;
    const t_phdr *ph;
    const t_dyn *d = 0;
    const unsigned *hash = 0;
    const t_sym *syms = 0;
    const char *strs = 0;
    const unsigned short *versym = 0;
    const t_verdef *vd = 0;
    t_word base, load = 0;
    unsigned i, ver = 0, chain;
    int loaded = 0;
    struct t_timespec a, b, c;
    if (!h) return 1;
    if (h->ident[0] != 0x7f || h->ident[1] != 'E' || h->ident[2] != 'L' || h->ident[3] != 'F' || h->ident[4] != (int)(sizeof(void *) / 4) ||
        h->machine != VDSO_MACHINE)
        return 2;
    base = (t_word)(size_t)h;
    ph = (const t_phdr *)(size_t)(base + h->phoff);
    for (i = 0; i < h->phnum; i++) {
        if (ph[i].type == 1 && !loaded) {
            loaded = 1;
            load = base + ph[i].offset - ph[i].vaddr;
        }
        if (ph[i].type == 2) d = (const t_dyn *)(size_t)(base + ph[i].offset);
    }
    if (!loaded || !d) return 3;
    for (; d->tag; d++) {
        t_word p = load + d->val;
        if (d->tag == 4) hash = (const unsigned *)(size_t)p;
        if (d->tag == 5) strs = (const char *)(size_t)p;
        if (d->tag == 6) syms = (const t_sym *)(size_t)p;
        if (d->tag == 0x6ffffff0) versym = (const unsigned short *)(size_t)p;
        if (d->tag == 0x6ffffffc) vd = (const t_verdef *)(size_t)p;
    }
    if (!hash || !strs || !syms || !versym || !vd) return 4;
    for (;;) {
        if (!(vd->flags & 1)) {
            const unsigned *aux = (const unsigned *)((const char *)vd + vd->aux);
            if (vd->hash == VDSO_VER_HASH && !strcmp(strs + aux[0], VDSO_VER)) {
                ver = vd->ndx & 0x7fff;
                break;
            }
        }
        if (!vd->next) break;
        vd = (const t_verdef *)((const char *)vd + vd->next);
    }
    if (!ver) return 5;
    for (chain = hash[2 + VDSO_FN_HASH % hash[0]]; chain; chain = hash[2 + hash[0] + chain]) {
        const t_sym *s = &syms[chain];
        gettime_fn fn;
        if ((s->info & 15) != 2 || (s->info >> 4) != 1 || !s->shndx || strcmp(strs + s->name, VDSO_FN)) continue;
        if ((versym[chain] & 0x7fff) != ver) continue;
        fn = (gettime_fn)(size_t)(load + s->value);
        if (clock_gettime(1, &a) != 0 || fn(1, &b) != 0 || clock_gettime(1, &c) != 0) return 7;
        if ((long long)b.tv_sec * 1000000000 + b.tv_nsec < (long long)a.tv_sec * 1000000000 + a.tv_nsec) return 8;
        if ((long long)c.tv_sec * 1000000000 + c.tv_nsec < (long long)b.tv_sec * 1000000000 + b.tv_nsec) return 9;
        return 0;
    }
    return 6;
}

/*
 * The linker's list of libraries, found as Mir Pay's protection library (libgp.so) finds it, importing nothing for it:
 * /proc/self/stat's 28th field, startstack, the process's first stack -- argc, argv and its NULL, envp and its NULL, then
 * the auxiliary vector -- and there the executable's program headers (AT_PHDR, AT_PHNUM), its PT_DYNAMIC by the load bias
 * PT_PHDR gives, DT_DEBUG's r_debug, and in its link_map list libc.so by its file name, whose hash table and symbols lead
 * to getpid, which is called; and this library itself, listed at the place dladdr says it is. 0, or the step that failed.
 */
typedef struct t_link_map {
    t_word addr;
    const char *name;
    const void *ld;
    struct t_link_map *next, *prev;
} t_link_map;
typedef struct t_dl_info {
    const char *fname;
    void *fbase;
    const char *sname;
    void *saddr;
} t_dl_info;
int dladdr(const void *addr, t_dl_info *info);
int getpid(void);
char *strchr(const char *, int);
char *strrchr(const char *, int);

int t_link_map_walk(void)
{
#if defined(__LP64__)
    typedef struct { unsigned type, flags; unsigned long offset, vaddr, paddr, filesz, memsz, align; } t_phdr;
    typedef struct { long tag; unsigned long val; } t_dyn;
    typedef struct { unsigned name; unsigned char info, other; unsigned short shndx; unsigned long value, size; } t_sym;
#else
    typedef struct { unsigned type, offset, vaddr, paddr, filesz, memsz, flags, align; } t_phdr;
    typedef struct { int tag; unsigned val; } t_dyn;
    typedef struct { unsigned name, value, size; unsigned char info, other; unsigned short shndx; } t_sym;
#endif
    struct { int version; t_link_map *map; t_word brk; int state; t_word ldbase; } *debug = 0;
    char text[1024];
    const char *p;
    const t_word *stack, *v;
    const t_phdr *ph = 0, *pt_phdr = 0, *pt_dyn = 0;
    const t_dyn *d;
    const t_link_map *m, *libc = 0, *self = 0;
    t_word phnum = 0, start = 0, bias;
    t_dl_info info;
    int fd = open("/proc/self/stat", 0), got, field = 2, i;
    if (fd < 0) return 1;
    got = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (got <= 0) return 2;
    text[got] = 0;
    /* The fields after the name's ')': the 28th is startstack, in decimal. */
    for (p = strchr(text, ')'); p && *p && field < 28; p++)
        if (*p == ' ') field++;
    if (!p || field != 28) return 3;
    for (; *p >= '0' && *p <= '9'; p++) start = start * 10 + (t_word)(*p - '0');
    if (!start) return 4;
    stack = (const t_word *)(size_t)start;
    if (stack[0] != 1 || !stack[1] || stack[2]) return 5;          /* argc 1, argv[0], argv's NULL */
    v = stack + 3;
    while (*v) v++;                                                 /* envp */
    for (v++; v[0]; v += 2) {
        if (v[0] == 3) ph = (const t_phdr *)(size_t)v[1];
        if (v[0] == 5) phnum = v[1];
    }
    if (!ph || !phnum) return 6;
    for (i = 0; i < (int)phnum; i++) {
        if (ph[i].type == 6) pt_phdr = &ph[i];
        if (ph[i].type == 2) pt_dyn = &ph[i];
    }
    if (!pt_phdr || !pt_dyn) return 7;
    bias = (t_word)(size_t)ph - pt_phdr->vaddr;
    for (d = (const t_dyn *)(size_t)(bias + pt_dyn->vaddr); d->tag; d++)
        if (d->tag == 21 && d->val) debug = (void *)(size_t)d->val;
    if (!debug || debug->version != 1 || !debug->map || !debug->brk) return 8;
    if (!dladdr((const void *)t_link_map_walk, &info) || !info.fbase) return 9;
    for (m = debug->map; m; m = m->next) {
        const char *base = m->name ? strrchr(m->name, '/') : 0;
        base = base ? base + 1 : m->name;
        if (base && !strcmp(base, "libc.so") && !libc) libc = m;
        if (m->addr == (t_word)(size_t)info.fbase && m->ld && base && !strncmp(base, "libt_basic", 10)) self = m;
    }
    if (!libc || !self) return 10;
    {
        const unsigned *hash = 0;
        const t_sym *syms = 0;
        const char *strs = 0;
        unsigned h = 0, g, chain;
        int (*fn)(void) = 0;
        for (d = (const t_dyn *)libc->ld; d->tag; d++) {
            if (d->tag == 4) hash = (const unsigned *)(size_t)(libc->addr + d->val);
            if (d->tag == 5) strs = (const char *)(size_t)(libc->addr + d->val);
            if (d->tag == 6) syms = (const t_sym *)(size_t)(libc->addr + d->val);
        }
        if (!hash || !syms || !strs) return 11;
        for (p = "getpid"; *p; p++) {
            h = (h << 4) + (unsigned char)*p;
            g = h & 0xf0000000u;
            if (g) h ^= g >> 24;
            h &= ~g;
        }
        for (chain = hash[2 + h % hash[0]]; chain; chain = hash[2 + hash[0] + chain])
            if (!strcmp(strs + syms[chain].name, "getpid") && syms[chain].shndx) fn = (int (*)(void))(size_t)(libc->addr + syms[chain].value);
        if (!fn) return 12;
        if (fn() != getpid()) return 13;
        /* dladdr names the function's library and the function, as Android's does for libc's. */
        if (!dladdr((const void *)fn, &info) || !info.fname || !strrchr(info.fname, '/') || strcmp(strrchr(info.fname, '/'), "/libc.so") ||
            !info.sname || strcmp(info.sname, "getpid") || info.saddr != (void *)fn || (t_word)(size_t)info.fbase != libc->addr)
            return 14;
    }
    return 0;
}

/*
 * libc.so found as ByteDance's xDL finds it (shadowhook's init: Discord Phoenix's), importing nothing for it but
 * dl_iterate_phdr: the walk begins with the executable, app_process; libc.so is the entry whose name ends in "/libc.so"
 * and whose load bias is not 0; its PT_DYNAMIC by that bias, its hash table, symbols and names lead to
 * pthread_getspecific, pthread_setspecific, pthread_mutex_lock, pthread_mutex_unlock and abort (shadowhook's sh_safe_init
 * asks for those five), which are libc.so's own (dlsym says the same addresses); and this
 * library is listed after them. 0, or the step that failed.
 */
typedef struct t_phdr_info {
    t_word addr;
    const char *name;
    const void *phdr;
    unsigned short phnum;
} t_phdr_info;
int dl_iterate_phdr(int (*cb)(t_phdr_info *, size_t, void *), void *data);

typedef struct t_iterate_seen {
    int n, libc_at, self_at;
    const char *first, *self_name;
    t_phdr_info libc;
    t_word self_base;
} t_iterate_seen;

static int iterate_seen(t_phdr_info *info, size_t size, void *data)
{
    t_iterate_seen *s = (t_iterate_seen *)data;
    const char *slash = info->name ? strrchr(info->name, '/') : 0;
    (void)size;
    if (!s->n++) s->first = info->name;
    if (info->addr && slash && !strcmp(slash, "/libc.so") && !s->libc_at) {
        s->libc = *info;
        s->libc_at = s->n;
    }
    if (info->addr == s->self_base && info->name && strstr(info->name, "libt_basic")) {
        s->self_at = s->n;
        s->self_name = info->name;
    }
    return 0;
}

int t_iterate_phdr_libc(void)
{
#if defined(__LP64__)
    typedef struct { unsigned type, flags; unsigned long offset, vaddr, paddr, filesz, memsz, align; } t_phdr;
    typedef struct { long tag; unsigned long val; } t_dyn;
    typedef struct { unsigned name; unsigned char info, other; unsigned short shndx; unsigned long value, size; } t_sym;
#else
    typedef struct { unsigned type, offset, vaddr, paddr, filesz, memsz, flags, align; } t_phdr;
    typedef struct { int tag; unsigned val; } t_dyn;
    typedef struct { unsigned name, value, size; unsigned char info, other; unsigned short shndx; } t_sym;
#endif
    static const char *const names[] = { "pthread_getspecific", "pthread_setspecific", "pthread_mutex_lock", "pthread_mutex_unlock", "abort" };
    t_iterate_seen seen;
    t_dl_info info;
    const t_phdr *ph;
    const t_dyn *d = 0;
    const unsigned *hash = 0;
    const t_sym *syms = 0;
    const char *strs = 0;
    void *libc = dlopen("libc.so", 0);
    int i;
    memset(&seen, 0, sizeof(seen));
    if (!dladdr((const void *)t_iterate_phdr_libc, &info) || !info.fbase) return 1;
    seen.self_base = (t_word)(size_t)info.fbase;
    dl_iterate_phdr(iterate_seen, &seen);
    if (!seen.first || !strstr(seen.first, "/system/bin/app_process")) return 2;
    if (!seen.libc_at) return 3;
    if (!seen.self_at || seen.self_at < seen.libc_at) return 4;
    /* This library is named by its path in both, the same path, as Android's linker names it (its realpath): Facebook's
       libdexload.so takes the folder of its own file from dladdr, and the bare name it was given had none (0.1.0.826). */
    if (!info.fname || info.fname[0] != '/' || !strrchr(info.fname, '/') || strncmp(strrchr(info.fname, '/'), "/libt_basic", 11) ||
        !seen.self_name || strcmp(seen.self_name, info.fname))
        return 30;
    ph = (const t_phdr *)seen.libc.phdr;
    for (i = 0; i < seen.libc.phnum; i++)
        if (ph[i].type == 2) d = (const t_dyn *)(size_t)(seen.libc.addr + ph[i].vaddr);
    if (!d) return 5;
    for (; d->tag; d++) {
        if (d->tag == 4) hash = (const unsigned *)(size_t)(seen.libc.addr + d->val);
        if (d->tag == 5) strs = (const char *)(size_t)(seen.libc.addr + d->val);
        if (d->tag == 6) syms = (const t_sym *)(size_t)(seen.libc.addr + d->val);
    }
    if (!hash || !syms || !strs) return 6;
    for (i = 0; i < 5; i++) {
        const char *p;
        unsigned h = 0, g, chain;
        void *fn = 0;
        for (p = names[i]; *p; p++) {
            h = (h << 4) + (unsigned char)*p;
            g = h & 0xf0000000u;
            if (g) h ^= g >> 24;
            h &= ~g;
        }
        for (chain = hash[2 + h % hash[0]]; chain; chain = hash[2 + hash[0] + chain])
            if (syms[chain].shndx && !strcmp(strs + syms[chain].name, names[i])) fn = (void *)(size_t)(seen.libc.addr + syms[chain].value);
        if (!fn) return 10 + i;
        if (!libc || fn != dlsym(libc, names[i])) return 20 + i;
    }
    return 0;
}

/*
 * liblog's event log writers, which Android's liblog.so exports and the code T-Bank's and Mir Pay's protection unpacks
 * looks up in the linker's list (__android_log_btwrite): each answers the bytes of its entry (4 of the tag, 1 of the type
 * where there is one, the payload; a string's type and 4 bytes of its length too). 0, or the step that failed.
 */
int t_event_log(void)
{
    void *log = dlopen("liblog.so", 0);
    int (*bwrite)(int, const void *, size_t) = log ? (int (*)(int, const void *, size_t))dlsym(log, "__android_log_bwrite") : 0;
    int (*btwrite)(int, char, const void *, size_t) = log ? (int (*)(int, char, const void *, size_t))dlsym(log, "__android_log_btwrite") : 0;
    int (*bswrite)(int, const char *) = log ? (int (*)(int, const char *))dlsym(log, "__android_log_bswrite") : 0;
    static const char payload[] = "12,34";
    if (!bwrite || !btwrite || !bswrite) return 1;
    if (bwrite(30014, payload, 5) != 9) return 2;
    if (btwrite(30014, 2, payload, 5) != 10) return 3;
    if (bswrite(30014, payload) != 14) return 4;
    return 0;
}

/*
 * The linker's list found from the executable's file, as the code T-Bank's and Mir Pay's protection unpacks finds it:
 * readlink of /proc/self/exe, that file opened and its ELF header and program headers read, PT_DYNAMIC's distance from the
 * first PT_LOAD added to the start of the file's first line in /proc/self/maps, and there DT_DEBUG's r_debug, whose list
 * begins with the executable under the same path. 0, or the step that failed.
 */
long lseek(int, long, int);

int t_exe_file_walk(void)
{
#if defined(__LP64__)
    typedef struct { unsigned type, flags; unsigned long offset, vaddr, paddr, filesz, memsz, align; } t_phdr;
    typedef struct { long tag; unsigned long val; } t_dyn;
    enum { PHOFF = 0x20, PHENT = 0x36, PHNUM = 0x38, EHDR = 64 };
#else
    typedef struct { unsigned type, offset, vaddr, paddr, filesz, memsz, flags, align; } t_phdr;
    typedef struct { int tag; unsigned val; } t_dyn;
    enum { PHOFF = 0x1c, PHENT = 0x2a, PHNUM = 0x2c, EHDR = 52 };
#endif
    struct { int version; t_link_map *map; t_word brk; int state; t_word ldbase; } *debug = 0;
    static char maps[65536];
    char exe[256], *line;
    unsigned char eh[64];
    t_phdr ph;
    t_word phoff = 0, load = 0, dyn = 0, start = 0;
    const t_dyn *d;
    int fd, got = 0, n, i, phnum, loads = 0, dyns = 0;
    long len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (len <= 0) return 1;
    exe[len] = 0;
    if ((fd = open(exe, 0)) < 0) return 2;
    if (read(fd, eh, EHDR) != EHDR || memcmp(eh, "\177ELF", 4)) return 3;
    memcpy(&phoff, eh + PHOFF, sizeof(phoff));
    if (eh[PHENT] != sizeof(t_phdr) || !(phnum = eh[PHNUM] | eh[PHNUM + 1] << 8) || lseek(fd, (long)phoff, 0) != (long)phoff) return 4;
    for (i = 0; i < phnum; i++) {
        if (read(fd, &ph, sizeof(ph)) != (long)sizeof(ph)) return 5;
        if (ph.type == 1 && !loads++) load = ph.vaddr;
        if (ph.type == 2 && !dyns++) dyn = ph.vaddr;
    }
    close(fd);
    if (!loads || !dyns) return 6;
    if ((fd = open("/proc/self/maps", 0)) < 0) return 7;
    while (got < (int)sizeof(maps) - 1 && (n = (int)read(fd, maps + got, sizeof(maps) - 1 - got)) > 0) got += n;
    close(fd);
    maps[got] = 0;
    /* Its first line: "start-end perms offset dev inode path". */
    for (line = maps; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : 0) {
        const char *path = strchr(line, '/'), *eol = strchr(line, '\n');
        size_t plen = eol ? (size_t)(eol - path) : strlen(path ? path : "");
        if (!path || (eol && path > eol) || plen != (size_t)len || strncmp(path, exe, plen)) continue;
        for (; (*line >= '0' && *line <= '9') || (*line >= 'a' && *line <= 'f'); line++)
            start = start * 16 + (t_word)(*line <= '9' ? *line - '0' : *line - 'a' + 10);
        break;
    }
    if (!start) return 8;
    for (d = (const t_dyn *)(size_t)(start + dyn - load); d->tag; d++)
        if (d->tag == 21 && d->val) debug = (void *)(size_t)d->val;
    if (!debug || debug->version != 1 || !debug->map || !debug->map->name || strcmp(debug->map->name, exe)) return 9;
    return 0;
}

/*
 * Code with system calls of its own, written into anonymous memory and made executable, as T-Bank's and Mir Pay's
 * protection unpacks its code into memory it maps (arm/mg_patch.c, mg_patch_code_written): getpid by number in Thumb
 * (movs r7, #20; svc 0) and in ARM (mov r7, #20; svc 0) answers the layer's pid (4242), not the host's, which an svc left
 * as it is gives under qemu; an svc right after a return, which nothing falls through to, and an ARM word 0xEF000000
 * after one (a literal) are left as they were written. 32-bit ARM's alone (0 elsewhere); 0, or the negated step that failed.
 */
int t_anon_code_svc(void)
{
#if defined(__arm__)
    static const unsigned short thumb[] = { 0xb580, 0x2714, 0xdf00, 0xbd80, 0x4770, 0xdf00 };  /* push {r7, lr}; movs r7, #20; svc 0; pop {r7, pc}; bx lr; svc 0 */
    static const unsigned arm[] = { 0xe92d4080u, 0xe3a07014u, 0xef000000u, 0xe8bd8080u, 0xe12fff1eu, 0xef000000u };  /* push {r7, lr}; mov r7, #20; svc 0; pop {r7, pc}; bx lr; .word */
    unsigned char *p = (unsigned char *)mmap(0, 8192, 0, 0x22, -1, 0);   /* no access, as the protection maps it */
    long (*call)(void);
    unsigned short h;
    unsigned w;
    int result = 0;
    if (p == (unsigned char *)-1) return -1;
    if (mprotect(p, 8192, 3)) return -2;
    memcpy(p, thumb, sizeof(thumb));
    memcpy(p + 4096 + 64, arm, sizeof(arm));
    if (mprotect(p, 8192, 5)) return -3;
    call = (long (*)(void))((size_t)p | 1);
    if (call() != getpid()) result = -4;
    call = (long (*)(void))(size_t)(p + 4096 + 64);
    if (!result && call() != getpid()) result = -5;
    memcpy(&h, p + 10, 2);
    memcpy(&w, p + 4096 + 64 + 20, 4);
    if (!result && (h != 0xdf00 || w != 0xef000000u)) result = -6;
    munmap(p, 8192);
    return result;
#else
    return 0;
#endif
}

/*
 * A Thumb getpid by number written into anonymous memory, made executable and called, in one of three shapes: 0 a stub's,
 * r7 set just before the svc and again just after it (push {r7, lr}; movs r7, #20; svc 0; pop {r7, pc}); 1 a nop between
 * the movs and the svc; 2 a nop between the svc and the pop. 1 when the layer answered it (its pid, 4242: the svc was made
 * a trap), 0 when the host did (under qemu, Linux: left as written), or the negated step that failed. With no flag the core
 * makes only the first shape a trap, with written-svc all three (arm/mg_patch.c). The code is data here, not a constant: a
 * small constant array is copied from a literal pool among the library's code, where the loader takes the svc after the
 * movs for one of the library's own and makes it its trap. 32-bit ARM's alone (-100 elsewhere).
 */
static volatile unsigned short t_svc_shapes[3][6] = {
    { 0xb580, 0x2714, 0xdf00, 0xbd80, 0xbf00, 0xbf00 },
    { 0xb580, 0x2714, 0xbf00, 0xdf00, 0xbd80, 0xbf00 },
    { 0xb580, 0x2714, 0xdf00, 0xbf00, 0xbd80, 0xbf00 },
};

int t_anon_code_svc_shape(int shape)
{
#if defined(__arm__)
    unsigned short code[6];
    unsigned char *p;
    long (*call)(void);
    long pid;
    int i;
    if (shape < 0 || shape > 2) return -1;
    p = (unsigned char *)mmap(0, 4096, 0, 0x22, -1, 0);
    if (p == (unsigned char *)-1) return -2;
    if (mprotect(p, 4096, 3)) return -3;
    for (i = 0; i < 6; i++) code[i] = t_svc_shapes[shape][i];
    memcpy(p, code, sizeof(code));
    if (mprotect(p, 4096, 5)) return -4;
    call = (long (*)(void))((size_t)p | 1);
    pid = call();
    munmap(p, 4096);
    return pid == getpid() ? 1 : 0;
#else
    (void)shape;
    return -100;
#endif
}

#if defined(__x86_64__)
/*
 * System calls of the library's own: `syscall` with Linux's x86_64 numbers and registers, which the loader leads out of
 * the library to the core (x86/mg_patch_x86.c). Each function below is written instruction by instruction, for the
 * places the loader can find around one:
 *
 *   t_sc_getpid     `mov $39, %eax` before it, which the jump takes the place of with it (Go's runtime's way);
 *   t_sc_keep       the same, with every register `syscall` keeps, the flags (CF and DF set), two vector registers and
 *                   the 128 bytes below the stack pointer (the red zone) given values, which must be there after it;
 *   t_sc_ymm        the upper half of ymm1, which Windows' own code under the call may clear (vzeroupper);
 *   t_sc_after      a jump to the syscall itself, so nothing before it can be taken: the instruction after it is;
 *   t_sc6           a C function of six arguments around it, as a library's own syscall() is (mmap, munmap, close);
 *   t_sc_on_stack   on a stack of the caller's, not the thread's (a goroutine's), where the core has to take one of its own;
 *   t_sc_left       one with a jump before it, a return after it and a jump into it: left as it is, and never called.
 */
__asm__(".text\n"
        ".globl t_sc_getpid\n.type t_sc_getpid, @function\n"
        "t_sc_getpid:\n"
        "  movl $39, %eax\n"
        "  syscall\n"
        "  ret\n"
        ".size t_sc_getpid, .-t_sc_getpid\n"

        ".globl t_sc_keep\n.type t_sc_keep, @function\n"
        "t_sc_keep:\n"
        "  pushq %rbx\n  pushq %rbp\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n  pushq %rdi\n"
        "  movq $0x5a5a5a5a, -24(%rsp)\n  movq $0x5a5a5a5a, -64(%rsp)\n  movq $0x5a5a5a5a, -120(%rsp)\n  movq $0x5a5a5a5a, -128(%rsp)\n"
        "  movabsq $0x0102030405060708, %rax\n  movq %rax, %xmm0\n  movabsq $0x1112131415161718, %rax\n  movq %rax, %xmm1\n"
        "  punpcklqdq %xmm1, %xmm0\n"
        "  movabsq $0x2122232425262728, %rax\n  movq %rax, %xmm15\n  movabsq $0x3132333435363738, %rax\n  movq %rax, %xmm1\n"
        "  punpcklqdq %xmm1, %xmm15\n"
        "  movabsq $0x1111111111111111, %rbx\n  movabsq $0x2222222222222222, %rbp\n  movabsq $0x3333333333333333, %rsi\n"
        "  movabsq $0x4444444444444444, %rdx\n  movabsq $0x5555555555555555, %r8\n  movabsq $0x6666666666666666, %r9\n"
        "  movabsq $0x7777777777777777, %r10\n  movabsq $0x0888888888888888, %r12\n  movabsq $0x0999999999999999, %r13\n"
        "  movabsq $0x0aaaaaaaaaaaaaaa, %r14\n  movabsq $0x0bbbbbbbbbbbbbbb, %r15\n"
        "  stc\n  std\n"
        "  movl $39, %eax\n"
        "  syscall\n"
        "  pushq %rax\n  pushfq\n  cld\n"
        "  movq 16(%rsp), %rax\n"
        "  movq %rbx, 0(%rax)\n  movq %rbp, 8(%rax)\n  movq %rsi, 16(%rax)\n  movq %rdx, 24(%rax)\n  movq %r8, 32(%rax)\n"
        "  movq %r9, 40(%rax)\n  movq %r10, 48(%rax)\n  movq %r12, 56(%rax)\n  movq %r13, 64(%rax)\n  movq %r14, 72(%rax)\n"
        "  movq %r15, 80(%rax)\n  movq %rdi, 88(%rax)\n"
        "  movq 0(%rsp), %rcx\n  movq %rcx, 96(%rax)\n  movq 8(%rsp), %rcx\n  movq %rcx, 104(%rax)\n"
        "  movdqu %xmm0, 112(%rax)\n  movdqu %xmm15, 128(%rax)\n"
        "  movq -8(%rsp), %rcx\n  movq %rcx, 144(%rax)\n  movq -48(%rsp), %rcx\n  movq %rcx, 152(%rax)\n"
        "  movq -104(%rsp), %rcx\n  movq %rcx, 160(%rax)\n  movq -112(%rsp), %rcx\n  movq %rcx, 168(%rax)\n"
        "  addq $16, %rsp\n"
        "  popq %rdi\n  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbp\n  popq %rbx\n"
        "  ret\n"
        ".size t_sc_keep, .-t_sc_keep\n"

        ".globl t_sc_ymm\n.type t_sc_ymm, @function\n"
        "t_sc_ymm:\n"
        "  movdqu (%rdi), %xmm2\n"
        "  .byte 0xc4, 0xe3, 0x75, 0x18, 0xca, 0x01\n"           /* vinsertf128 $1, %xmm2, %ymm1, %ymm1 */
        "  movl $39, %eax\n"
        "  syscall\n"
        "  .byte 0xc4, 0xe3, 0x7d, 0x19, 0xcb, 0x01\n"           /* vextractf128 $1, %ymm1, %xmm3 */
        "  movdqu %xmm3, 16(%rdi)\n"
        "  .byte 0xc5, 0xf8, 0x77\n"                             /* vzeroupper */
        "  ret\n"
        ".size t_sc_ymm, .-t_sc_ymm\n"

        ".globl t_sc_after\n.type t_sc_after, @function\n"
        "t_sc_after:\n"
        "  movl $39, %eax\n"
        "  jmp 1f\n"
        "1:\n"
        "  syscall\n"
        "  movq %rax, %rdx\n"
        "  movq %rdx, %rax\n"
        "  ret\n"
        ".size t_sc_after, .-t_sc_after\n"

        ".globl t_sc6\n.type t_sc6, @function\n"
        "t_sc6:\n"
        "  movq %rdi, %rax\n  movq %rsi, %rdi\n  movq %rdx, %rsi\n  movq %rcx, %rdx\n  movq %r8, %r10\n  movq %r9, %r8\n"
        "  movq 8(%rsp), %r9\n"
        "  syscall\n"
        "  ret\n"
        ".size t_sc6, .-t_sc6\n"

        ".globl t_sc_on_stack\n.type t_sc_on_stack, @function\n"
        "t_sc_on_stack:\n"
        "  pushq %rbx\n"
        "  movq %rsp, %rbx\n"
        "  movq %rdi, %rsp\n"
        "  movl $39, %eax\n"
        "  syscall\n"
        "  movq %rbx, %rsp\n"
        "  popq %rbx\n"
        "  ret\n"
        ".size t_sc_on_stack, .-t_sc_on_stack\n"

        ".globl t_sc_left\n.type t_sc_left, @function\n"
        "t_sc_left:\n"
        "  jmp 2f\n"
        "1:\n"
        "  syscall\n"
        "  ret\n"
        "2:\n"
        "  movl $39, %eax\n"
        "  jmp 1b\n"
        ".size t_sc_left, .-t_sc_left\n");

long t_sc_getpid(void);
void t_sc_keep(long *out);
void t_sc_ymm(long *io);
long t_sc_after(void);
long t_sc6(long nr, long a, long b, long c, long d, long e, long f);
long t_sc_on_stack(void *top);

/* Whether the processor and the system let code use AVX: cpuid's AVX and OSXSAVE, and XCR0's SSE and AVX state. */
static int avx_usable(void)
{
    unsigned a, b, c, d, lo, hi;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    if (!(c & (1u << 27)) || !(c & (1u << 28))) return 0;
    __asm__ volatile(".byte 0x0f, 0x01, 0xd0" : "=a"(lo), "=d"(hi) : "c"(0));    /* xgetbv */
    (void)hi;
    return (lo & 6) == 6;
}

static long g_sc_pid;

/* A thread of its own: calls on its stack and on another, a few hundred times. 0, or how many came back wrong. */
static void *sc_thread(void *arg)
{
    char *stack = (char *)malloc(65536);
    long bad = 0;
    int i;
    (void)arg;
    if (!stack) return (void *)-1L;
    for (i = 0; i < 300; i++) {
        if (t_sc_getpid() != g_sc_pid) bad++;
        if (t_sc_on_stack(stack + 65536) != g_sc_pid) bad++;
    }
    free(stack);
    return (void *)bad;
}

int t_raw_syscall(void)
{
    static const long kept[12] = { 0x1111111111111111L, 0x2222222222222222L, 0x3333333333333333L, 0x4444444444444444L,
                                   0x5555555555555555L, 0x6666666666666666L, 0x7777777777777777L, 0x0888888888888888L,
                                   0x0999999999999999L, 0x0aaaaaaaaaaaaaaaL, 0x0bbbbbbbbbbbbbbbL, 0 };
    long out[22], io[4];
    char *stack, *map;
    pthread_t t[4];
    int i;
    g_sc_pid = getpid();
    if (g_sc_pid <= 0 || t_sc_getpid() != g_sc_pid) return 1;
    memset(out, 0, sizeof(out));
    t_sc_keep(out);
    for (i = 0; i < 11; i++)
        if (out[i] != kept[i]) return 20 + i;
    if (out[11] != (long)out) return 31;
    if (!(out[12] & 1) || !(out[12] & 0x400)) return 32;               /* CF and DF */
    if (out[13] != g_sc_pid) return 33;
    if (out[14] != 0x0102030405060708L || out[15] != 0x1112131415161718L) return 34;
    if (out[16] != 0x2122232425262728L || out[17] != 0x3132333435363738L) return 35;
    for (i = 18; i < 22; i++)
        if (out[i] != 0x5a5a5a5aL) return 36;                          /* the red zone */
    if (avx_usable()) {
        io[0] = 0x4142434445464748L;
        io[1] = 0x5152535455565758L;
        io[2] = io[3] = 0;
        t_sc_ymm(io);
        if (io[2] != io[0] || io[3] != io[1]) return 4;
    }
    if (t_sc_after() != g_sc_pid) return 5;
    map = (char *)t_sc6(9 /* mmap */, 0, 8192, 3, 0x22, -1, 0);
    if ((long)map < 0 && (long)map > -4096) return 6;
    map[0] = 1;
    map[8191] = 2;
    if (t_sc6(11 /* munmap */, (long)map, 8192, 0, 0, 0, 0) != 0) return 7;
    if (t_sc6(3 /* close */, -1, 0, 0, 0, 0, 0) != -9) return 8;      /* -EBADF */
    if (t_sc6(39, 0, 0, 0, 0, 0, 0) != g_sc_pid) return 9;
    stack = (char *)malloc(65536);
    if (!stack) return 10;
    for (i = 0; i < 100; i++)
        if (t_sc_on_stack(stack + 65536) != g_sc_pid) return 11;
    free(stack);
    if (getpid() != g_sc_pid) return 12;
    for (i = 0; i < 4; i++)
        if (pthread_create(&t[i], 0, sc_thread, 0) != 0) return 13;
    for (i = 0; i < 4; i++) {
        void *r = (void *)-1L;
        pthread_join(t[i], &r);
        if (r) return 14;
    }
    return 0;
}

/*
 * Accesses of the thread pointer's segment through a register, which the loader leads out to pieces of the library's
 * island that make them on the guest's thread pointer (x86/mg_patch_x86.c). Go's runtime reaches its g so, at the offset
 * its runtime.tls_g holds (TLS_SLOT_APP's, 16: t_fs_tls_g here); C of the initial-exec model its variables, through
 * their GOT entries (t_fs_var, t_fs_arr: the TPOFF relocations these bring mark the library DF_STATIC_TLS, as the loader
 * wants of one whose accesses it leads out, the packed one built for global-dynamic too). Instruction by instruction:
 *
 *   t_fs_go_get     Go's reload of g after a call, `mov tls_g(%rip), %r14; mov %fs:(%r14), %r14`: the base its own
 *                   destination, and the instruction before it relative to rip, moved with it
 *   t_fs_go_set     Go's setg_gcc, `mov %rdi, %fs:(%rax)`: a store
 *   t_fs_store_imm  Go's rt0_go's check of its TLS, `movq $0x123, %fs:(%rbx)`: eight bytes, its own place for the jump
 *   t_fs_self       Go's rt0_go's TLS base, `mov %fs:-16(%rcx), %rcx` with tls_g's 16: slot 0, the thread pointer itself
 *   t_fs_ie_get     C's `mov t_fs_var@gottpoff(%rip), %rax; mov %fs:(%rax), %rax`
 *   t_fs_ie_add     `add %rdi, %fs:(%rax)`: a read and a write, whose flags (ZF) are the add's
 *   t_fs_index      `movl %fs:(%rax,%rcx,4), %eax`: a base and an index
 *   t_fs_keep       a load, a store and a load whose base is its destination, between flags (CF, SF and DF set) and
 *                   registers given values, and the red zone's lowest word: all as they were after them but the
 *                   destinations
 *   t_fs_spin       loads of g one after another until told to stop, counting the times rcx, rbx, rsi and rdi came back
 *                   changed: a thread interrupted in the middle of a piece, by a handler that makes one too
 *                   (t_fs_clobber, with rcx 0)
 *   t_fs_left       one with a jump before it, a return after it and a jump to it: left as it is, and never called.
 */
static __attribute__((used)) __thread long t_fs_var = 7;
static __attribute__((used)) __thread int t_fs_arr[4] = { 10, 11, 12, 13 };

__asm__(".data\n"
        ".p2align 3\n"
        "t_fs_tls_g: .quad 16\n"
        ".text\n"

        ".globl t_fs_go_get\n.type t_fs_go_get, @function\n"
        "t_fs_go_get:\n"
        "  pushq %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n"
        "  movq %fs:(%r14), %r14\n"
        "  movq %r14, %rax\n"
        "  popq %r14\n"
        "  ret\n"
        ".size t_fs_go_get, .-t_fs_go_get\n"

        ".globl t_fs_go_set\n.type t_fs_go_set, @function\n"
        "t_fs_go_set:\n"
        "  movq t_fs_tls_g(%rip), %rax\n"
        "  movq %rdi, %fs:(%rax)\n"
        "  ret\n"
        ".size t_fs_go_set, .-t_fs_go_set\n"

        ".globl t_fs_store_imm\n.type t_fs_store_imm, @function\n"
        "t_fs_store_imm:\n"
        "  pushq %rbx\n"
        "  movq t_fs_tls_g(%rip), %rbx\n"
        "  movq $0x123, %fs:(%rbx)\n"
        "  popq %rbx\n"
        "  ret\n"
        ".size t_fs_store_imm, .-t_fs_store_imm\n"

        ".globl t_fs_self\n.type t_fs_self, @function\n"
        "t_fs_self:\n"
        "  movq t_fs_tls_g(%rip), %rcx\n"
        "  movq %fs:-16(%rcx), %rcx\n"
        "  movq %rcx, %rax\n"
        "  ret\n"
        ".size t_fs_self, .-t_fs_self\n"

        ".globl t_fs_ie_get\n.type t_fs_ie_get, @function\n"
        "t_fs_ie_get:\n"
        "  movq t_fs_var@gottpoff(%rip), %rax\n"
        "  movq %fs:(%rax), %rax\n"
        "  ret\n"
        ".size t_fs_ie_get, .-t_fs_ie_get\n"

        ".globl t_fs_ie_add\n.type t_fs_ie_add, @function\n"
        "t_fs_ie_add:\n"
        "  movq t_fs_var@gottpoff(%rip), %rax\n"
        "  addq %rdi, %fs:(%rax)\n"
        "  setz %dl\n"
        "  movzbl %dl, %eax\n"
        "  ret\n"
        ".size t_fs_ie_add, .-t_fs_ie_add\n"

        ".globl t_fs_index\n.type t_fs_index, @function\n"
        "t_fs_index:\n"
        "  movq t_fs_arr@gottpoff(%rip), %rax\n"
        "  movslq %edi, %rcx\n"
        "  movl %fs:(%rax,%rcx,4), %eax\n"
        "  ret\n"
        ".size t_fs_index, .-t_fs_index\n"

        ".globl t_fs_keep\n.type t_fs_keep, @function\n"
        "t_fs_keep:\n"
        "  pushq %rbx\n  pushq %rbp\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n  pushq %rdi\n"
        "  movq $0x5a5a5a5a, -8(%rsp)\n"
        "  movabsq $0x1111111111111111, %rbx\n  movabsq $0x2222222222222222, %rbp\n  movabsq $0x3333333333333333, %rsi\n"
        "  movabsq $0x4444444444444444, %rdx\n  movabsq $0x5555555555555555, %r8\n  movabsq $0x6666666666666666, %r9\n"
        "  movabsq $0x7777777777777777, %r10\n  movabsq $0x0888888888888888, %r11\n  movabsq $0x0999999999999999, %r12\n"
        "  movabsq $0x0aaaaaaaaaaaaaaa, %r13\n  movabsq $0x0bbbbbbbbbbbbbbb, %r15\n  movabsq $0x0ccccccccccccccc, %rdi\n"
        "  movq t_fs_tls_g(%rip), %rcx\n"
        "  movq %rcx, %rax\n"
        "  cmpq $17, %rcx\n"
        "  std\n"
        "  movq %fs:(%rcx), %r14\n"
        "  nop\n"
        "  movq %r14, %fs:(%rcx)\n"
        "  nop\n"
        "  movq %fs:(%rax), %rax\n"
        "  movq -8(%rsp), %r14\n"
        "  pushfq\n  cld\n"
        "  pushq %rax\n"
        "  movq 16(%rsp), %rax\n"
        "  movq %rbx, 0(%rax)\n  movq %rbp, 8(%rax)\n  movq %rsi, 16(%rax)\n  movq %rdx, 24(%rax)\n  movq %r8, 32(%rax)\n"
        "  movq %r9, 40(%rax)\n  movq %r10, 48(%rax)\n  movq %r11, 56(%rax)\n  movq %r12, 64(%rax)\n  movq %r13, 72(%rax)\n"
        "  movq %r15, 80(%rax)\n  movq %rdi, 88(%rax)\n  movq %rcx, 96(%rax)\n  movq %r14, 104(%rax)\n"
        "  movq 0(%rsp), %rcx\n  movq %rcx, 112(%rax)\n  movq 8(%rsp), %rcx\n  movq %rcx, 120(%rax)\n"
        "  addq $16, %rsp\n"
        "  popq %rdi\n  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbp\n  popq %rbx\n"
        "  ret\n"
        ".size t_fs_keep, .-t_fs_keep\n"

        ".globl t_fs_spin\n.type t_fs_spin, @function\n"
        "t_fs_spin:\n"
        "  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  xorl %r12d, %r12d\n"
        "  movq %rdi, %r13\n"
        "  movabsq $0x0123456789abcdef, %r15\n"
        "1:\n"
        "  movq %r15, %rcx\n  movq %r15, %rbx\n  movq %r15, %rsi\n  movq %r15, %rdi\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  movq t_fs_tls_g(%rip), %r14\n  movq %fs:(%r14), %r14\n"
        "  cmpq %r15, %rcx\n  jne 2f\n"
        "  cmpq %r15, %rbx\n  jne 2f\n"
        "  cmpq %r15, %rsi\n  jne 2f\n"
        "  cmpq %r15, %rdi\n  je 3f\n"
        "2:\n"
        "  incq %r12\n"
        "3:\n"
        "  cmpl $0, (%r13)\n"
        "  je 1b\n"
        "  movq %r12, %rax\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n"
        "  ret\n"
        ".size t_fs_spin, .-t_fs_spin\n"

        ".globl t_fs_clobber\n.type t_fs_clobber, @function\n"
        "t_fs_clobber:\n"
        "  pushq %r14\n"
        "  xorl %ecx, %ecx\n"
        "  movq t_fs_tls_g(%rip), %r14\n"
        "  movq %fs:(%r14), %r14\n"
        "  popq %r14\n"
        "  ret\n"
        ".size t_fs_clobber, .-t_fs_clobber\n"

        ".globl t_fs_left\n.type t_fs_left, @function\n"
        "t_fs_left:\n"
        "  jmp 2f\n"
        "1:\n"
        "  movq %fs:(%rax), %rax\n"
        "  ret\n"
        "2:\n"
        "  movq t_fs_tls_g(%rip), %rax\n"
        "  jmp 1b\n"
        ".size t_fs_left, .-t_fs_left\n");

long t_fs_go_get(void);
void t_fs_go_set(long g);
void t_fs_store_imm(void);
void *t_fs_self(void);
long t_fs_ie_get(void);
int t_fs_ie_add(long v);
int t_fs_index(int i);
void t_fs_keep(long *out);
long t_fs_spin(volatile int *stop);
void t_fs_clobber(void);

/* The accesses on this thread, against what the thread pointer's slots and C's own accesses hold: 0, or the step that failed. */
static int fs_steps(long first)
{
    void **tp = tp_get();
    if (t_fs_ie_get() != first || t_fs_var != first) return 1;
    if (tp[2] != 0) return 2;
    t_fs_go_set(0x61626364);
    if (tp[2] != (void *)0x61626364L || t_fs_go_get() != 0x61626364) return 3;
    t_fs_store_imm();
    if (tp[2] != (void *)0x123L) return 4;
    tp[2] = 0;
    if (t_fs_self() != (void *)tp) return 5;
    t_fs_var = 40;
    if (t_fs_ie_get() != 40) return 6;
    if (t_fs_ie_add(-40) != 1 || t_fs_var != 0) return 7;
    if (t_fs_ie_add(5) != 0 || t_fs_var != 5) return 8;
    t_fs_arr[2] = 77;
    if (t_fs_index(2) != 77 || t_fs_index(3) != t_fs_arr[3] || t_fs_index(0) != t_fs_arr[0]) return 9;
    return 0;
}

static void *fs_thread(void *arg) { (void)arg; return (void *)(long)fs_steps(7); }

static volatile int g_fs_stop, g_fs_handled;
static void on_fs_signal(int sig, void *info, void *context)
{
    (void)sig; (void)info; (void)context;
    t_fs_clobber();
    g_fs_handled++;
}
static void *fs_spinner(void *arg) { (void)arg; return (void *)t_fs_spin(&g_fs_stop); }

/*
 * 0, or where it went wrong: 1-9 the steps on this thread, 11-19 on a new one (fs_steps), 2x t_fs_keep's registers, 3x
 * the interruptions: 31 a signal not handled within two seconds, 32 registers that came back changed.
 */
int t_fs_access(void)
{
    static const long kept[12] = { 0x1111111111111111L, 0x2222222222222222L, 0x3333333333333333L, 0x4444444444444444L,
                                   0x5555555555555555L, 0x6666666666666666L, 0x7777777777777777L, 0x0888888888888888L,
                                   0x0999999999999999L, 0x0aaaaaaaaaaaaaaaL, 0x0bbbbbbbbbbbbbbbL, 0x0cccccccccccccccL };
    t_sigaction act = T_SIGACTION(on_fs_signal, 0, 4 | 0x10000000), old;
    void **tp = tp_get();
    void *ret = (void *)-1L;
    long out[16];
    pthread_t t;
    int r = fs_steps(t_fs_var), i;
    if (r) return r;
    if (pthread_create(&t, 0, fs_thread, 0) != 0) return 10;
    pthread_join(t, &ret);
    if (ret) return 10 + (int)(long)ret;

    tp[2] = (void *)0x71727374L;
    memset(out, 0, sizeof(out));
    t_fs_keep(out);
    tp[2] = 0;
    for (i = 0; i < 12; i++)
        if (out[i] != kept[i]) return 20;
    if (out[12] != 16) return 21;
    if (out[13] != 0x5a5a5a5aL) return 22;                            /* the red zone */
    if (out[14] != 0x71727374L) return 23;
    if (!(out[15] & 1) || !(out[15] & 0x80) || (out[15] & 0x40) || !(out[15] & 0x400)) return 24;   /* CF, SF, not ZF, DF */

    if (sigaction(12, &act, &old)) return 30;
    g_fs_stop = 0;
    g_fs_handled = 0;
    if (pthread_create(&t, 0, fs_spinner, 0) != 0) return 30;
    for (i = 0; i < 200 && !r; i++) {
        long until = now_ms() + 2000;
        if (pthread_kill(t, 12)) r = 30;
        while (!r && g_fs_handled <= i) {
            if (now_ms() > until) r = 31;
            usleep(200);
        }
    }
    g_fs_stop = 1;
    pthread_join(t, &ret);
    sigaction(12, &old, 0);
    if (r) return r;
    return ret ? 32 : 0;
}
#endif

#if defined(__i386__)
/*
 * x86's `int 0x80` of a library's own, which Windows answers with an access violation at it and the core makes a system
 * call of in its place (mg_core.c): getpid by Linux's i386 number, a close of -1 (-EBADF), and every register but eax as
 * it was after it.
 */
long t_int80(long nr, long a0);
__asm__(".text\n.globl t_int80\n.type t_int80, @function\n"
        "t_int80:\n"
        "  pushl %ebx\n"
        "  movl 8(%esp), %eax\n"
        "  movl 12(%esp), %ebx\n"
        "  int $0x80\n"
        "  popl %ebx\n"
        "  ret\n"
        ".size t_int80, .-t_int80\n");
int t_int80_keeps(void);
__asm__(".globl t_int80_keeps\n.type t_int80_keeps, @function\n"
        "t_int80_keeps:\n"
        "  pushl %ebx\n  pushl %esi\n  pushl %edi\n  pushl %ebp\n"
        "  movl $0x11111111, %ebx\n  movl $0x22222222, %ecx\n  movl $0x33333333, %edx\n"
        "  movl $0x44444444, %esi\n  movl $0x55555555, %edi\n  movl $0x66666666, %ebp\n"
        "  movl $20, %eax\n"
        "  int $0x80\n"
        "  xorl %eax, %eax\n"
        "  cmpl $0x11111111, %ebx\n  jne 1f\n"
        "  cmpl $0x22222222, %ecx\n  jne 1f\n"
        "  cmpl $0x33333333, %edx\n  jne 1f\n"
        "  cmpl $0x44444444, %esi\n  jne 1f\n"
        "  cmpl $0x55555555, %edi\n  jne 1f\n"
        "  cmpl $0x66666666, %ebp\n  jne 1f\n"
        "  jmp 2f\n"
        "1:\n  movl $1, %eax\n"
        "2:\n  popl %ebp\n  popl %edi\n  popl %esi\n  popl %ebx\n"
        "  ret\n"
        ".size t_int80_keeps, .-t_int80_keeps\n");

int t_x86_int80(void)
{
    if (t_int80(20 /* getpid */, 0) != getpid()) return 1;
    if (t_int80(6 /* close */, -1) != -9) return 2;
    if (t_int80_keeps() != 0) return 3;
    return 0;
}
#endif

/*
 * A thread to be stopped as the collector stops one while it keeps coming back from signals (mg_tests.c,
 * test_stop_signalled): t_gcr_spin holds mark + k in each general register but the stack pointer, k its place in the
 * core's mg_thread_regs (rax, rcx, rdx, rbx, rbp, rsi, rdi, r8..r15; eax..edi on x86; r0..r12 and lr on ARM; x0..x28,
 * fp and lr on ARM64, all but x18), in a loop that changes none of them (t_gcr_loop up to t_gcr_loop_end) and reads its
 * stop word on its own stack, until that word is set; then it writes them to `out`. The mark is given as its bits above
 * the low 16, which are the places': on x86 the argument stays on the stack, where a mark must not be. t_gcr_start
 * starts it with T_GCR_MARK, and a thread that sends it signal 12 as soon as the one before was handled, and gives its
 * id; t_gcr_finish ends both: how many signals were handled, or what went wrong (-1 a signal not sent, -2 one not handled
 * within two seconds, -10 - k register k came back from them other than its mark).
 *
 * The ARMs compare nothing with memory but through a register: their loop reads the word into a floating-point one (s0,
 * d0), which mg_thread_regs does not report, and compares that with zero. x18 on ARM64 is the platform's register -- on
 * Windows the TEB, read through it by Windows' code and the host's on the thread's way through an interruption, and by
 * the patched thread-pointer reads -- and is left as it is, by the spinner and by the checks (T_GCR_SKIP).
 */
#if defined(__x86_64__)
#define T_GCR_REGS 15
#define T_GCR_MARK 0x6d67000047430000L
__asm__(".text\n"
        ".globl t_gcr_spin\n.type t_gcr_spin, @function\n"
        "t_gcr_spin:\n"
        "  pushq %rbx\n  pushq %rbp\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  pushq %rdi\n"
        "  pushq $0\n"
        "  movq %rsp, (%rsi)\n"
        "  movq %rdx, %rax\n"
        "  shlq $16, %rax\n"
        "  leaq 1(%rax), %rcx\n  leaq 2(%rax), %rdx\n  leaq 3(%rax), %rbx\n  leaq 4(%rax), %rbp\n  leaq 5(%rax), %rsi\n"
        "  leaq 6(%rax), %rdi\n  leaq 7(%rax), %r8\n  leaq 8(%rax), %r9\n  leaq 9(%rax), %r10\n  leaq 10(%rax), %r11\n"
        "  leaq 11(%rax), %r12\n  leaq 12(%rax), %r13\n  leaq 13(%rax), %r14\n  leaq 14(%rax), %r15\n"
        ".globl t_gcr_loop\n"
        "t_gcr_loop:\n"
        "1:\n"
        "  cmpq $0, (%rsp)\n"
        "  je 1b\n"
        ".globl t_gcr_loop_end\n"
        "t_gcr_loop_end:\n"
        "  pushq %rax\n"
        "  movq 16(%rsp), %rax\n"
        "  movq %rcx, 8(%rax)\n  movq %rdx, 16(%rax)\n  movq %rbx, 24(%rax)\n  movq %rbp, 32(%rax)\n  movq %rsi, 40(%rax)\n"
        "  movq %rdi, 48(%rax)\n  movq %r8, 56(%rax)\n  movq %r9, 64(%rax)\n  movq %r10, 72(%rax)\n  movq %r11, 80(%rax)\n"
        "  movq %r12, 88(%rax)\n  movq %r13, 96(%rax)\n  movq %r14, 104(%rax)\n  movq %r15, 112(%rax)\n"
        "  popq 0(%rax)\n"
        "  addq $16, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbp\n  popq %rbx\n"
        "  ret\n"
        ".size t_gcr_spin, .-t_gcr_spin\n");
#elif defined(__i386__)
#define T_GCR_REGS 7
#define T_GCR_MARK 0x47430000L
__asm__(".text\n"
        ".globl t_gcr_spin\n.type t_gcr_spin, @function\n"
        "t_gcr_spin:\n"
        "  pushl %ebx\n  pushl %ebp\n  pushl %esi\n  pushl %edi\n"
        "  movl 20(%esp), %eax\n"
        "  movl 24(%esp), %ecx\n"
        "  pushl %eax\n"
        "  pushl $0\n"
        "  movl %esp, (%ecx)\n"
        "  movl 36(%esp), %eax\n"
        "  shll $16, %eax\n"
        "  leal 1(%eax), %ecx\n  leal 2(%eax), %edx\n  leal 3(%eax), %ebx\n  leal 4(%eax), %ebp\n  leal 5(%eax), %esi\n"
        "  leal 6(%eax), %edi\n"
        ".globl t_gcr_loop\n"
        "t_gcr_loop:\n"
        "1:\n"
        "  cmpl $0, (%esp)\n"
        "  je 1b\n"
        ".globl t_gcr_loop_end\n"
        "t_gcr_loop_end:\n"
        "  pushl %eax\n"
        "  movl 8(%esp), %eax\n"
        "  movl %ecx, 4(%eax)\n  movl %edx, 8(%eax)\n  movl %ebx, 12(%eax)\n  movl %ebp, 16(%eax)\n  movl %esi, 20(%eax)\n"
        "  movl %edi, 24(%eax)\n"
        "  popl 0(%eax)\n"
        "  addl $8, %esp\n"
        "  popl %edi\n  popl %esi\n  popl %ebp\n  popl %ebx\n"
        "  ret\n"
        ".size t_gcr_spin, .-t_gcr_spin\n");
#elif defined(__arm__)
#define T_GCR_REGS 14
#define T_GCR_MARK 0x47430000L
/* (In the library's own state: Thumb-2 in one, ARM in the other.) */
#if defined(__thumb__)
#define T_GCR_STATE ".thumb\n"
#define T_GCR_THUMB_FUNC ".thumb_func\n"
#else
#define T_GCR_STATE ".arm\n"
#define T_GCR_THUMB_FUNC ""
#endif
__asm__(".text\n"
        ".syntax unified\n" T_GCR_STATE
        ".globl t_gcr_spin\n.type t_gcr_spin, %function\n" T_GCR_THUMB_FUNC
        "t_gcr_spin:\n"
        "  push {r4-r11, lr}\n"
        "  sub sp, sp, #12\n"
        "  mov r3, #0\n"
        "  str r3, [sp]\n"
        "  str r0, [sp, #4]\n"
        "  mov r3, sp\n"
        "  str r3, [r1]\n"
        "  lsl r0, r2, #16\n"
        "  add r1, r0, #1\n  add r2, r0, #2\n  add r3, r0, #3\n  add r4, r0, #4\n  add r5, r0, #5\n  add r6, r0, #6\n"
        "  add r7, r0, #7\n  add r8, r0, #8\n  add r9, r0, #9\n  add r10, r0, #10\n  add r11, r0, #11\n  add r12, r0, #12\n"
        "  add lr, r0, #13\n"
        ".globl t_gcr_loop\n"
        "t_gcr_loop:\n"
        "1:\n"
        "  vldr s0, [sp]\n"
        "  vcmp.f32 s0, #0\n"
        "  vmrs APSR_nzcv, fpscr\n"
        "  beq 1b\n"
        ".globl t_gcr_loop_end\n"
        "t_gcr_loop_end:\n"
        "  str r0, [sp, #8]\n"
        "  ldr r0, [sp, #4]\n"
        "  str r1, [r0, #4]\n  str r2, [r0, #8]\n  str r3, [r0, #12]\n  str r4, [r0, #16]\n  str r5, [r0, #20]\n"
        "  str r6, [r0, #24]\n  str r7, [r0, #28]\n  str r8, [r0, #32]\n  str r9, [r0, #36]\n  str r10, [r0, #40]\n"
        "  str r11, [r0, #44]\n  str r12, [r0, #48]\n  str lr, [r0, #52]\n"
        "  ldr r1, [sp, #8]\n"
        "  str r1, [r0]\n"
        "  add sp, sp, #12\n"
        "  pop {r4-r11, pc}\n"
        ".size t_gcr_spin, .-t_gcr_spin\n");
#else
#define T_GCR_REGS 31
#define T_GCR_MARK 0x6d67000047430000L
#define T_GCR_SKIP (1L << 18)
__asm__(".text\n"
        ".globl t_gcr_spin\n.type t_gcr_spin, %function\n"
        "t_gcr_spin:\n"
        "  stp x29, x30, [sp, #-96]!\n"
        "  stp x19, x20, [sp, #16]\n"
        "  stp x21, x22, [sp, #32]\n"
        "  stp x23, x24, [sp, #48]\n"
        "  stp x25, x26, [sp, #64]\n"
        "  stp x27, x28, [sp, #80]\n"
        "  sub sp, sp, #32\n"
        "  str xzr, [sp]\n"
        "  str x0, [sp, #8]\n"
        "  mov x3, sp\n"
        "  str x3, [x1]\n"
        "  lsl x0, x2, #16\n"
        "  add x1, x0, #1\n  add x2, x0, #2\n  add x3, x0, #3\n  add x4, x0, #4\n  add x5, x0, #5\n  add x6, x0, #6\n"
        "  add x7, x0, #7\n  add x8, x0, #8\n  add x9, x0, #9\n  add x10, x0, #10\n  add x11, x0, #11\n  add x12, x0, #12\n"
        "  add x13, x0, #13\n  add x14, x0, #14\n  add x15, x0, #15\n  add x16, x0, #16\n  add x17, x0, #17\n"
        "  add x19, x0, #19\n  add x20, x0, #20\n  add x21, x0, #21\n  add x22, x0, #22\n  add x23, x0, #23\n  add x24, x0, #24\n"
        "  add x25, x0, #25\n  add x26, x0, #26\n  add x27, x0, #27\n  add x28, x0, #28\n  add x29, x0, #29\n  add x30, x0, #30\n"
        ".globl t_gcr_loop\n"
        "t_gcr_loop:\n"
        "1:\n"
        "  ldr d0, [sp]\n"
        "  fcmp d0, #0.0\n"
        "  b.eq 1b\n"
        ".globl t_gcr_loop_end\n"
        "t_gcr_loop_end:\n"
        "  str x0, [sp, #16]\n"
        "  ldr x0, [sp, #8]\n"
        "  stp x1, x2, [x0, #8]\n  stp x3, x4, [x0, #24]\n  stp x5, x6, [x0, #40]\n  stp x7, x8, [x0, #56]\n"
        "  stp x9, x10, [x0, #72]\n  stp x11, x12, [x0, #88]\n  stp x13, x14, [x0, #104]\n  stp x15, x16, [x0, #120]\n"
        "  stp x17, x18, [x0, #136]\n  stp x19, x20, [x0, #152]\n  stp x21, x22, [x0, #168]\n  stp x23, x24, [x0, #184]\n"
        "  stp x25, x26, [x0, #200]\n  stp x27, x28, [x0, #216]\n  stp x29, x30, [x0, #232]\n"
        "  ldr x1, [sp, #16]\n"
        "  str x1, [x0]\n"
        "  add sp, sp, #32\n"
        "  ldp x27, x28, [sp, #80]\n"
        "  ldp x25, x26, [sp, #64]\n"
        "  ldp x23, x24, [sp, #48]\n"
        "  ldp x21, x22, [sp, #32]\n"
        "  ldp x19, x20, [sp, #16]\n"
        "  ldp x29, x30, [sp], #96\n"
        "  ret\n"
        ".size t_gcr_spin, .-t_gcr_spin\n");
#endif
#ifndef T_GCR_SKIP
#define T_GCR_SKIP 0L
#endif

int sched_yield(void);
void t_gcr_spin(long *out, volatile long *volatile *stop_at, long mark_high);

static long g_gcr_out[T_GCR_REGS];
static volatile long *volatile g_gcr_stop;
static volatile int g_gcr_tid, g_gcr_quit, g_gcr_handled;
static pthread_t g_gcr_spinner, g_gcr_sender;
static t_sigaction g_gcr_old;

static void on_gcr_signal(int sig, void *info, void *context)
{
    (void)sig; (void)info; (void)context;
    g_gcr_handled++;
}

static void *gcr_spinner(void *arg)
{
    (void)arg;
    g_gcr_tid = gettid();
    t_gcr_spin(g_gcr_out, &g_gcr_stop, T_GCR_MARK >> 16);
    return 0;
}

static long now_us(void)
{
    struct t_timespec ts;
    clock_gettime(1, &ts);
    return ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static void *gcr_sender(void *arg)
{
    (void)arg;
    while (!g_gcr_quit) {
        int seen = g_gcr_handled;
        long until = now_ms() + 2000, next;
        if (pthread_kill(g_gcr_spinner, 12)) return (void *)-1L;
        while (g_gcr_handled == seen) {
            if (now_ms() > until) return (void *)-2L;
            sched_yield();
        }
        /* (And on the way back from it before the next: one that comes while the thread is still in an interruption waits
           for the signals' next round, a millisecond later.) */
        for (next = now_us() + 50; now_us() < next;) {}
    }
    return 0;
}

/* The spinning thread's id, or -1 to -4: the handler not set, a thread not started, the spinner not running after two seconds. */
int t_gcr_start(void)
{
    t_sigaction act = T_SIGACTION(on_gcr_signal, 0, 4 | 0x10000000);
    long until;
    g_gcr_stop = 0;
    g_gcr_tid = g_gcr_quit = g_gcr_handled = 0;
    memset(g_gcr_out, 0, sizeof(g_gcr_out));
    if (sigaction(12, &act, &g_gcr_old)) return -1;
    if (pthread_create(&g_gcr_spinner, 0, gcr_spinner, 0)) return -2;
    for (until = now_ms() + 2000; (!g_gcr_stop || !g_gcr_tid) && now_ms() < until;) usleep(1000);
    if (!g_gcr_stop || !g_gcr_tid) return -3;
    if (pthread_create(&g_gcr_sender, 0, gcr_sender, 0)) return -4;
    return g_gcr_tid;
}

long t_gcr_finish(void)
{
    void *sent = (void *)-9L;
    int k;
    g_gcr_quit = 1;
    pthread_join(g_gcr_sender, &sent);
    /* (Every bit: not zero read as a float or a double either -- a NaN, which no flushing of tiny values makes zero.) */
    *g_gcr_stop = -1;
    pthread_join(g_gcr_spinner, 0);
    sigaction(12, &g_gcr_old, 0);
    if (sent) return (long)sent;
    for (k = 0; k < T_GCR_REGS; k++)
        if (!(T_GCR_SKIP >> k & 1) && g_gcr_out[k] != T_GCR_MARK + k) return -10 - k;
    return g_gcr_handled;
}

#if defined(__x86_64__) || defined(__i386__)
/*
 * A thread stopped as the collector stops one while the handler of a signal it was sent waits (mg_tests.c,
 * test_stop_in_handler): what the code the signal interrupted held in a register alone is held by nothing else meanwhile,
 * and the collector must find it all the same. t_gcw_start(how, stack) starts a spinner (t_gcr_spin, its marks
 * T_GCW_MARK + k) and sends it signal 12, whose handler says it has begun and waits until t_gcw_finish lets it go:
 * spinning in guest code (how 0), or in sigsuspend until signal 10 (how 1), as Boehm's and Mono's collectors park a
 * thread for a whole collection of theirs. It gives the spinner's id once the handler waits, and the bounds of its stack
 * in stack[0] and stack[1]; or -1 a handler not set, -2 no thread, -3 the spinner not running or its stack not known
 * after two seconds, -4 the signal not sent, -5 the handler not begun within two seconds. t_gcw_finish lets the handler
 * go and ends the spinner: 0, or -1 the signal to go on not sent, -2 the handler not done within two seconds, -3 no
 * spinner to end, -10 - k register k came back from the handler other than its mark. (x86_64 and x86 alone, where
 * test_stop_in_handler runs.)
 */
#if defined(__x86_64__)
#define T_GCW_MARK 0x6d67000057410000L
#else
#define T_GCW_MARK 0x57410000L
#endif
int pthread_getattr_np(pthread_t, pthread_attr_t *);
int pthread_attr_getstack(const pthread_attr_t *, void **, size_t *);

static long g_gcw_out[T_GCR_REGS];
static volatile long *volatile g_gcw_stop;
static void *volatile g_gcw_stack[2];
/* g_gcw_state: 1 once the handler has begun, 2 once it is done. */
static volatile int g_gcw_tid, g_gcw_how, g_gcw_state, g_gcw_go;
static pthread_t g_gcw_spinner;
static t_sigaction g_gcw_old_wait, g_gcw_old_go;

static void on_gcw_wait(int sig, void *info, void *context)
{
    t_word all_but_go = ~((t_word)1 << (10 - 1));
    (void)sig; (void)info; (void)context;
    g_gcw_state = 1;
    if (g_gcw_how)
        while (!g_gcw_go) sigsuspend(&all_but_go);
    else
        while (!g_gcw_go) {}
    g_gcw_state = 2;
}

static void on_gcw_go(int sig, void *info, void *context) { (void)sig; (void)info; (void)context; }

static void *gcw_spinner(void *arg)
{
    pthread_attr_t a;
    void *base = 0;
    size_t size = 0;
    (void)arg;
    if (!pthread_getattr_np(pthread_self(), &a) && !pthread_attr_getstack(&a, &base, &size) && base && size) {
        g_gcw_stack[0] = base;
        g_gcw_stack[1] = (char *)base + size;
    }
    g_gcw_tid = gettid();
    t_gcr_spin(g_gcw_out, &g_gcw_stop, T_GCW_MARK >> 16);
    return 0;
}

int t_gcw_start(int how, void **stack)
{
    t_sigaction wait = T_SIGACTION(on_gcw_wait, 0, 4 | 0x10000000), go = T_SIGACTION(on_gcw_go, 0, 4 | 0x10000000);
    long until;
    g_gcw_stop = 0;
    g_gcw_stack[0] = g_gcw_stack[1] = 0;
    g_gcw_tid = g_gcw_state = g_gcw_go = 0;
    g_gcw_how = how;
    memset(g_gcw_out, 0, sizeof(g_gcw_out));
    if (sigaction(12, &wait, &g_gcw_old_wait) || sigaction(10, &go, &g_gcw_old_go)) return -1;
    if (pthread_create(&g_gcw_spinner, 0, gcw_spinner, 0)) return -2;
    for (until = now_ms() + 2000; (!g_gcw_stop || !g_gcw_tid) && now_ms() < until;) usleep(1000);
    if (!g_gcw_stop || !g_gcw_tid || !g_gcw_stack[1]) return -3;
    if (pthread_kill(g_gcw_spinner, 12)) return -4;
    for (until = now_ms() + 2000; !g_gcw_state && now_ms() < until;) usleep(200);
    if (!g_gcw_state) return -5;
    stack[0] = g_gcw_stack[0];
    stack[1] = g_gcw_stack[1];
    return g_gcw_tid;
}

long t_gcw_finish(void)
{
    long until, r = 0;
    int k;
    /* (A spinner that never said where its stop word is cannot be ended: left as it is.) */
    if (!g_gcw_stop) return -3;
    g_gcw_go = 1;
    if (g_gcw_how && g_gcw_state == 1 && pthread_kill(g_gcw_spinner, 10)) r = -1;
    for (until = now_ms() + 2000; g_gcw_state == 1 && now_ms() < until;) usleep(200);
    if (!r && g_gcw_state != 2) r = -2;
    *g_gcw_stop = 1;
    pthread_join(g_gcw_spinner, 0);
    sigaction(12, &g_gcw_old_wait, 0);
    sigaction(10, &g_gcw_old_go, 0);
    if (r) return r;
    for (k = 0; k < T_GCR_REGS; k++)
        if (g_gcw_out[k] != T_GCW_MARK + k) return -10 - k;
    return 0;
}
#endif

/* --------------------------------------------------- registers kept across signals */

/*
 * A thread interrupted where it runs guest code is given back every register as it was once its handler has returned.
 * Checked here for the registers a function keeps for its caller, Android's and Windows' both: r4-r11 and d8-d15 on
 * 32-bit ARM (Thumb-2 in libt_basic.so, ARM mode in libt_basic_arm.so), x19-x29 and d8-d15 on ARM64, rbx, rbp, rsi, rdi,
 * r12-r15 and xmm6-xmm15's low halves on x86_64, ebx, esi, edi and ebp on x86. Windows' host once gave some of them back
 * wrong on x64: a thread found in the kernel inside NtContinue, on its way back from the interruption before, had the
 * ones of the code that called NtContinue (host/mg_host_win32.c, mg_thread_interrupt).
 *
 *   t_sr_spin(block)           puts each register's mark in it (block->marks), spins a while, and counts the times one
 *                              is not its mark any more, keeping the registers of the first such time; until block->stop.
 *                              Returns the count.
 *   t_signal_regs(signals)     a thread in t_sr_spin sent that many signals, each once its handler has run for the one
 *                              before, after a wait that grows from none to some tens of microseconds and starts again:
 *                              the next one finds the thread anywhere on its way back from the handler -- on Windows, out
 *                              of the landing through an exception, the vectored handler and NtContinue. The times
 *                              registers came back changed, or -1 the handler not set, -2 the thread not started, -3
 *                              pthread_kill refused, -4 a signal not handled within two seconds.
 *   t_signal_regs_seen(print)  the registers that were not their marks the first such time and what they held, or
 *                              "none"; printed too when asked.
 */
#if defined(__arm__)
enum { T_SR_WORDS = 24 };       /* r4-r11, then d8-d15 a word at a time */
#elif defined(__aarch64__)
enum { T_SR_WORDS = 19 };       /* x19-x28, x29, d8-d15 */
#elif defined(__x86_64__)
enum { T_SR_WORDS = 18 };       /* rbx, rbp, rsi, rdi, r12-r15, xmm6-xmm15 */
#else
enum { T_SR_WORDS = 4 };        /* ebx, esi, edi, ebp */
#endif

typedef struct {
    volatile long stop, changed, rounds;
    const long *marks;
    long first[T_SR_WORDS];
} t_sr_block;

static const char *const g_sr_names[T_SR_WORDS] = {
#if defined(__arm__)
    "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "d8 (low)", "d8 (high)", "d9 (low)", "d9 (high)", "d10 (low)",
    "d10 (high)", "d11 (low)", "d11 (high)", "d12 (low)", "d12 (high)", "d13 (low)", "d13 (high)", "d14 (low)", "d14 (high)",
    "d15 (low)", "d15 (high)",
#elif defined(__aarch64__)
    "x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27", "x28", "x29", "d8", "d9", "d10", "d11", "d12", "d13", "d14",
    "d15",
#elif defined(__x86_64__)
    "rbx", "rbp", "rsi", "rdi", "r12", "r13", "r14", "r15", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13",
    "xmm14", "xmm15",
#else
    "ebx", "esi", "edi", "ebp",
#endif
};

#if defined(__arm__)
/* (In the library's own state: Thumb-2 in one, ARM in the other.) */
#if defined(__thumb__)
#define T_SR_STATE ".thumb\n"
#define T_SR_THUMB_FUNC ".thumb_func\n"
#else
#define T_SR_STATE ".arm\n"
#define T_SR_THUMB_FUNC ""
#endif
/* d against its two words of marks, through r2 and r3. */
#define T_SR_D(d, at) "  vmov r2, r3, d" #d "\n  ldr r12, [r1, #" #at "]\n  cmp r2, r12\n  bne 2f\n" \
                      "  ldr r12, [r1, #" #at "+4]\n  cmp r3, r12\n  bne 2f\n"
__asm__(".text\n"
        ".syntax unified\n" T_SR_STATE
        ".globl t_sr_spin\n.type t_sr_spin, %function\n" T_SR_THUMB_FUNC
        "t_sr_spin:\n"
        "  push {r4-r11, lr}\n"
        "  vpush {d8-d15}\n"
        "1:\n"
        "  ldr r1, [r0, #12]\n"
        "  ldm r1, {r4-r11}\n"
        "  add r2, r1, #32\n"
        "  vldm r2, {d8-d15}\n"
        "  movw r2, #200\n"
        "5:\n"
        "  subs r2, r2, #1\n"
        "  bne 5b\n"
        "  ldr r3, [r1, #0]\n  cmp r4, r3\n  bne 2f\n"
        "  ldr r3, [r1, #4]\n  cmp r5, r3\n  bne 2f\n"
        "  ldr r3, [r1, #8]\n  cmp r6, r3\n  bne 2f\n"
        "  ldr r3, [r1, #12]\n  cmp r7, r3\n  bne 2f\n"
        "  ldr r3, [r1, #16]\n  cmp r8, r3\n  bne 2f\n"
        "  ldr r3, [r1, #20]\n  cmp r9, r3\n  bne 2f\n"
        "  ldr r3, [r1, #24]\n  cmp r10, r3\n  bne 2f\n"
        "  ldr r3, [r1, #28]\n  cmp r11, r3\n  bne 2f\n"
        T_SR_D(8, 32) T_SR_D(9, 40) T_SR_D(10, 48) T_SR_D(11, 56) T_SR_D(12, 64) T_SR_D(13, 72) T_SR_D(14, 80) T_SR_D(15, 88)
        "  b 3f\n"
        "2:\n"
        "  ldr r2, [r0, #4]\n"
        "  cmp r2, #0\n"
        "  bne 4f\n"
        "  add r3, r0, #16\n"
        "  stm r3, {r4-r11}\n"
        "  add r3, r0, #48\n"
        "  vstm r3, {d8-d15}\n"
        "4:\n"
        "  adds r2, r2, #1\n"
        "  str r2, [r0, #4]\n"
        "3:\n"
        "  ldr r2, [r0, #8]\n"
        "  adds r2, r2, #1\n"
        "  str r2, [r0, #8]\n"
        "  ldr r2, [r0]\n"
        "  cmp r2, #0\n"
        "  beq 1b\n"
        "  ldr r0, [r0, #4]\n"
        "  vpop {d8-d15}\n"
        "  pop {r4-r11, pc}\n"
        ".size t_sr_spin, .-t_sr_spin\n");
#elif defined(__aarch64__)
/* x against its mark, through x2. */
#define T_SR_X(x, at) "  ldr x2, [x1, #" #at "]\n  cmp x" #x ", x2\n  b.ne 2f\n"
#define T_SR_D(d, at) "  fmov x3, d" #d "\n  ldr x2, [x1, #" #at "]\n  cmp x3, x2\n  b.ne 2f\n"
__asm__(".text\n"
        ".globl t_sr_spin\n.type t_sr_spin, %function\n"
        "t_sr_spin:\n"
        "  stp x29, x30, [sp, #-96]!\n"
        "  stp x19, x20, [sp, #16]\n"
        "  stp x21, x22, [sp, #32]\n"
        "  stp x23, x24, [sp, #48]\n"
        "  stp x25, x26, [sp, #64]\n"
        "  stp x27, x28, [sp, #80]\n"
        "  stp d8, d9, [sp, #-64]!\n"
        "  stp d10, d11, [sp, #16]\n"
        "  stp d12, d13, [sp, #32]\n"
        "  stp d14, d15, [sp, #48]\n"
        "1:\n"
        "  ldr x1, [x0, #24]\n"
        "  ldp x19, x20, [x1, #0]\n"
        "  ldp x21, x22, [x1, #16]\n"
        "  ldp x23, x24, [x1, #32]\n"
        "  ldp x25, x26, [x1, #48]\n"
        "  ldp x27, x28, [x1, #64]\n"
        "  ldr x29, [x1, #80]\n"
        "  ldp d8, d9, [x1, #88]\n"
        "  ldp d10, d11, [x1, #104]\n"
        "  ldp d12, d13, [x1, #120]\n"
        "  ldp d14, d15, [x1, #136]\n"
        "  mov w2, #200\n"
        "5:\n"
        "  subs w2, w2, #1\n"
        "  b.ne 5b\n"
        T_SR_X(19, 0) T_SR_X(20, 8) T_SR_X(21, 16) T_SR_X(22, 24) T_SR_X(23, 32) T_SR_X(24, 40) T_SR_X(25, 48) T_SR_X(26, 56)
        T_SR_X(27, 64) T_SR_X(28, 72) T_SR_X(29, 80)
        T_SR_D(8, 88) T_SR_D(9, 96) T_SR_D(10, 104) T_SR_D(11, 112) T_SR_D(12, 120) T_SR_D(13, 128) T_SR_D(14, 136) T_SR_D(15, 144)
        "  b 3f\n"
        "2:\n"
        "  ldr x2, [x0, #8]\n"
        "  cbnz x2, 4f\n"
        "  stp x19, x20, [x0, #32]\n"
        "  stp x21, x22, [x0, #48]\n"
        "  stp x23, x24, [x0, #64]\n"
        "  stp x25, x26, [x0, #80]\n"
        "  stp x27, x28, [x0, #96]\n"
        "  str x29, [x0, #112]\n"
        "  stp d8, d9, [x0, #120]\n"
        "  stp d10, d11, [x0, #136]\n"
        "  stp d12, d13, [x0, #152]\n"
        "  stp d14, d15, [x0, #168]\n"
        "4:\n"
        "  add x2, x2, #1\n"
        "  str x2, [x0, #8]\n"
        "3:\n"
        "  ldr x2, [x0, #16]\n"
        "  add x2, x2, #1\n"
        "  str x2, [x0, #16]\n"
        "  ldr x2, [x0]\n"
        "  cbz x2, 1b\n"
        "  ldr x0, [x0, #8]\n"
        "  ldp d14, d15, [sp, #48]\n"
        "  ldp d12, d13, [sp, #32]\n"
        "  ldp d10, d11, [sp, #16]\n"
        "  ldp d8, d9, [sp], #64\n"
        "  ldp x27, x28, [sp, #80]\n"
        "  ldp x25, x26, [sp, #64]\n"
        "  ldp x23, x24, [sp, #48]\n"
        "  ldp x21, x22, [sp, #32]\n"
        "  ldp x19, x20, [sp, #16]\n"
        "  ldp x29, x30, [sp], #96\n"
        "  ret\n"
        ".size t_sr_spin, .-t_sr_spin\n");
#elif defined(__x86_64__)
/* (The block in rdx; rdi is one of the marked.) */
#define T_SR_XMM(n, at) "  movq %xmm" #n ", %rax\n  cmpq " #at "(%rcx), %rax\n  jne 2f\n"
__asm__(".text\n"
        ".globl t_sr_spin\n.type t_sr_spin, @function\n"
        "t_sr_spin:\n"
        "  pushq %rbx\n  pushq %rbp\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  movq %rdi, %rdx\n"
        "1:\n"
        "  movq 24(%rdx), %rcx\n"
        "  movq 0(%rcx), %rbx\n  movq 8(%rcx), %rbp\n  movq 16(%rcx), %rsi\n  movq 24(%rcx), %rdi\n"
        "  movq 32(%rcx), %r12\n  movq 40(%rcx), %r13\n  movq 48(%rcx), %r14\n  movq 56(%rcx), %r15\n"
        "  movq 64(%rcx), %xmm6\n  movq 72(%rcx), %xmm7\n  movq 80(%rcx), %xmm8\n  movq 88(%rcx), %xmm9\n  movq 96(%rcx), %xmm10\n"
        "  movq 104(%rcx), %xmm11\n  movq 112(%rcx), %xmm12\n  movq 120(%rcx), %xmm13\n  movq 128(%rcx), %xmm14\n  movq 136(%rcx), %xmm15\n"
        "  movl $200, %eax\n"
        "5:\n"
        "  decl %eax\n"
        "  jnz 5b\n"
        "  cmpq 0(%rcx), %rbx\n  jne 2f\n"
        "  cmpq 8(%rcx), %rbp\n  jne 2f\n"
        "  cmpq 16(%rcx), %rsi\n  jne 2f\n"
        "  cmpq 24(%rcx), %rdi\n  jne 2f\n"
        "  cmpq 32(%rcx), %r12\n  jne 2f\n"
        "  cmpq 40(%rcx), %r13\n  jne 2f\n"
        "  cmpq 48(%rcx), %r14\n  jne 2f\n"
        "  cmpq 56(%rcx), %r15\n  jne 2f\n"
        T_SR_XMM(6, 64) T_SR_XMM(7, 72) T_SR_XMM(8, 80) T_SR_XMM(9, 88) T_SR_XMM(10, 96) T_SR_XMM(11, 104) T_SR_XMM(12, 112)
        T_SR_XMM(13, 120) T_SR_XMM(14, 128) T_SR_XMM(15, 136)
        "  jmp 3f\n"
        "2:\n"
        "  movq 8(%rdx), %rax\n"
        "  testq %rax, %rax\n"
        "  jnz 4f\n"
        "  movq %rbx, 32(%rdx)\n  movq %rbp, 40(%rdx)\n  movq %rsi, 48(%rdx)\n  movq %rdi, 56(%rdx)\n"
        "  movq %r12, 64(%rdx)\n  movq %r13, 72(%rdx)\n  movq %r14, 80(%rdx)\n  movq %r15, 88(%rdx)\n"
        "  movq %xmm6, 96(%rdx)\n  movq %xmm7, 104(%rdx)\n  movq %xmm8, 112(%rdx)\n  movq %xmm9, 120(%rdx)\n  movq %xmm10, 128(%rdx)\n"
        "  movq %xmm11, 136(%rdx)\n  movq %xmm12, 144(%rdx)\n  movq %xmm13, 152(%rdx)\n  movq %xmm14, 160(%rdx)\n  movq %xmm15, 168(%rdx)\n"
        "4:\n"
        "  incq %rax\n"
        "  movq %rax, 8(%rdx)\n"
        "3:\n"
        "  incq 16(%rdx)\n"
        "  cmpq $0, 0(%rdx)\n"
        "  je 1b\n"
        "  movq 8(%rdx), %rax\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbp\n  popq %rbx\n"
        "  ret\n"
        ".size t_sr_spin, .-t_sr_spin\n");
#else
/* (The block in edx, from the stack above the four kept.) */
__asm__(".text\n"
        ".globl t_sr_spin\n.type t_sr_spin, @function\n"
        "t_sr_spin:\n"
        "  pushl %ebx\n  pushl %esi\n  pushl %edi\n  pushl %ebp\n"
        "  movl 20(%esp), %edx\n"
        "1:\n"
        "  movl 12(%edx), %ecx\n"
        "  movl 0(%ecx), %ebx\n  movl 4(%ecx), %esi\n  movl 8(%ecx), %edi\n  movl 12(%ecx), %ebp\n"
        "  movl $200, %eax\n"
        "5:\n"
        "  decl %eax\n"
        "  jnz 5b\n"
        "  cmpl 0(%ecx), %ebx\n  jne 2f\n"
        "  cmpl 4(%ecx), %esi\n  jne 2f\n"
        "  cmpl 8(%ecx), %edi\n  jne 2f\n"
        "  cmpl 12(%ecx), %ebp\n  je 3f\n"
        "2:\n"
        "  movl 4(%edx), %eax\n"
        "  testl %eax, %eax\n"
        "  jnz 4f\n"
        "  movl %ebx, 16(%edx)\n  movl %esi, 20(%edx)\n  movl %edi, 24(%edx)\n  movl %ebp, 28(%edx)\n"
        "4:\n"
        "  incl %eax\n"
        "  movl %eax, 4(%edx)\n"
        "3:\n"
        "  incl 8(%edx)\n"
        "  cmpl $0, 0(%edx)\n"
        "  je 1b\n"
        "  movl 4(%edx), %eax\n"
        "  popl %ebp\n  popl %edi\n  popl %esi\n  popl %ebx\n"
        "  ret\n"
        ".size t_sr_spin, .-t_sr_spin\n");
#endif

long t_sr_spin(t_sr_block *b);

static t_sr_block g_sr_block;
static long g_sr_marks[T_SR_WORDS];
static volatile int g_sr_handled;
static volatile long g_sr_wait;

static void on_sr_signal(int sig, void *info, void *context)
{
    (void)sig; (void)info; (void)context;
    g_sr_handled++;
}
static void *sr_spinner(void *arg) { return (void *)t_sr_spin((t_sr_block *)arg); }

long t_signal_regs(int signals)
{
    t_sigaction act = T_SIGACTION(on_sr_signal, 0, 4 | 0x10000000), old;
    pthread_t t;
    void *ret = (void *)-1L;
    long until, spin;
    int i, r = 0;
    for (i = 0; i < T_SR_WORDS; i++)
#if defined(__LP64__)
        g_sr_marks[i] = 0x6d675a5a6d675a00L + i;
#else
        g_sr_marks[i] = 0x6d675a00L + i;
#endif
    memset(&g_sr_block, 0, sizeof(g_sr_block));
    g_sr_block.marks = g_sr_marks;
    g_sr_handled = 0;
    if (sigaction(12, &act, &old)) return -1;
    if (pthread_create(&t, 0, sr_spinner, &g_sr_block) != 0) {
        sigaction(12, &old, 0);
        return -2;
    }
    /* (Signalled once in its loop, not before it is there.) */
    for (until = now_ms() + 2000; !g_sr_block.rounds && now_ms() < until;) usleep(200);
    if (!g_sr_block.rounds) r = -2;
    for (i = 0; i < signals && !r; i++) {
        until = now_ms() + 2000;
        if (pthread_kill(t, 12)) r = -3;
        while (!r && g_sr_handled <= i)
            if (now_ms() > until) r = -4;
        for (spin = (long)(i % 32) * 600; spin > 0; spin--) g_sr_wait++;
    }
    g_sr_block.stop = 1;
    pthread_join(t, &ret);
    sigaction(12, &old, 0);
    return r ? r : (long)ret;
}

const char *t_signal_regs_seen(long print)
{
    static char text[1024];
    int i, n = 0;
    text[0] = 0;
    for (i = 0; i < T_SR_WORDS && g_sr_block.changed; i++)
        if (g_sr_block.first[i] != g_sr_marks[i] && n < (int)sizeof(text) - 64)
            n += snprintf(text + n, sizeof(text) - (size_t)n, "%s%s 0x%lx (its mark 0x%lx)", n ? ", " : "", g_sr_names[i],
                          (unsigned long)g_sr_block.first[i], (unsigned long)g_sr_marks[i]);
    if (!n) snprintf(text, sizeof(text), "none");
    if (print) printf("t_signal_regs_seen: %s\n", text);
    return text;
}

#if defined(__arm__)
/*
 * A thread at a small pc (mg_tests.c, test_small_pc_report), in the library's own state. t_return_smashed ends as DANA's
 * libjabe.so (DexGuard) ends itself when a sum of its own code differs (+0xeed18): 20 put in its frame's saved lr and 24 in
 * the saved r11, and a return through them, lr left pointing into the library's data; t_return_smashed_sp the same with lr
 * on the stack. t_call_small calls 20 through a register: a call through a pointer a little past null, lr a return
 * address.
 */
__attribute__((visibility("hidden"))) int t_rs_word[2] = { 0x7447bf14, 0 };
#if defined(__thumb__)
#define T_RS_STATE ".thumb\n"
#define T_RS_FUNC ".thumb_func\n"
#define T_RS_PC "4"
#else
#define T_RS_STATE ".arm\n"
#define T_RS_FUNC ""
#define T_RS_PC "8"
#endif
__asm__(".text\n"
        ".syntax unified\n" T_RS_STATE
        ".p2align 2\n"
        ".globl t_return_smashed\n.type t_return_smashed, %function\n" T_RS_FUNC
        "t_return_smashed:\n"
        "  push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n"
        "  mov r2, #20\n"
        "  str r2, [sp, #32]\n"
        "  mov r0, #24\n"
        "  str r0, [sp, #28]\n"
        "  ldr lr, 2f\n"
        "1:\n"
        "  add lr, pc\n"
        "  pop {r4, r5, r6, r7, r8, r9, r10, r11, pc}\n"
        "  .p2align 2\n"
        "2:\n"
        "  .word t_rs_word - (1b + " T_RS_PC ")\n"
        ".size t_return_smashed, .-t_return_smashed\n"

        ".globl t_return_smashed_sp\n.type t_return_smashed_sp, %function\n" T_RS_FUNC
        "t_return_smashed_sp:\n"
        "  push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n"
        "  mov r2, #20\n"
        "  str r2, [sp, #32]\n"
        "  mov r0, #24\n"
        "  str r0, [sp, #28]\n"
        "  mov lr, sp\n"
        "  pop {r4, r5, r6, r7, r8, r9, r10, r11, pc}\n"
        ".size t_return_smashed_sp, .-t_return_smashed_sp\n"

        ".globl t_call_small\n.type t_call_small, %function\n" T_RS_FUNC
        "t_call_small:\n"
        "  push {r4, lr}\n"
        "  mov r1, #20\n"
        "  blx r1\n"
        "  pop {r4, pc}\n"
        ".size t_call_small, .-t_call_small\n");

/*
 * An instruction no processor has (mg_tests.c, test_refused_report), in the library's own state: UDF, of a number that is
 * neither one of the loader's traps nor one Windows gives a meaning of its own (a breakpoint, a fast fail, an assertion).
 */
#if defined(__thumb__)
#define T_REFUSED ".inst.n 0xde42\n"
#else
#define T_REFUSED ".inst 0xe7f123f4\n"
#endif
__asm__(".text\n"
        ".syntax unified\n" T_RS_STATE
        ".p2align 2\n"
        ".globl t_refused\n.type t_refused, %function\n" T_RS_FUNC
        "t_refused:\n"
        "  mov r0, #1\n"
        "  mov r1, #2\n"
        "  " T_REFUSED
        "  mov r0, #0\n"
        "  bx lr\n"
        ".size t_refused, .-t_refused\n");

/*
 * SWP and SWPB (mg_tests.c, test_swp), as old ARM code has them and an ARMv8 processor refuses them (arm/mg_kuser.h); in
 * ARM state, which alone has them, so in the ARM-mode library alone (the Thumb-2 one is checked to have no ARM function),
 * and by their encodings, which an assembler for ARMv8 would not write. t_swp_word(at, value) and t_swp_byte(at, value)
 * exchange and return what was there; t_swp_never's is conditional on flags that say no (swpne after a comparison of a
 * register with itself) and returns 77.
 */
#if !defined(__thumb__)
__asm__(".text\n"
        ".syntax unified\n"
        ".arm\n"
        ".p2align 2\n"
        ".globl t_swp_word\n.type t_swp_word, %function\n"
        "t_swp_word:\n"
        "  mov r2, r0\n"
        "  .inst 0xe1020091\n"          /* swp r0, r1, [r2] */
        "  bx lr\n"
        ".size t_swp_word, .-t_swp_word\n"
        ".globl t_swp_byte\n.type t_swp_byte, %function\n"
        "t_swp_byte:\n"
        "  mov r2, r0\n"
        "  .inst 0xe1420091\n"          /* swpb r0, r1, [r2] */
        "  bx lr\n"
        ".size t_swp_byte, .-t_swp_byte\n"
        ".globl t_swp_never\n.type t_swp_never, %function\n"
        "t_swp_never:\n"
        "  mov r2, r0\n"
        "  mov r0, #77\n"
        "  cmp r2, r2\n"
        "  .inst 0x11020091\n"          /* swpne r0, r1, [r2] */
        "  bx lr\n"
        ".size t_swp_never, .-t_swp_never\n");
#endif

/*
 * OpenSSL's probe of what the processor has (OPENSSL_cpuid_setup; bionic/mg_libc_misc.c, mg_signal_illegal): a SIGILL
 * handler of the plain kind that longjmps back, and an undefined instruction run under setjmp -- twice at the same place,
 * as two probes of one library are. Each time the handler is given signal 4 and the setjmp returns its value; the code
 * after the instruction is never reached. 2 for both.
 */
int t_refused(void);
static jmp_buf probe_env;
static volatile int probe_sig;
static void probe_handler(int sig, void *info, void *context)
{
    (void)info;
    (void)context;
    probe_sig = sig;
    longjmp(probe_env, 7);
}
int t_sigill_probe(void)
{
    t_sigaction act = T_SIGACTION(probe_handler, 0, 0), old;
    volatile int got = 0, past = 0, k;
    if (sigaction(4, &act, &old)) return -1;
    for (k = 0; k < 2; k++) {
        probe_sig = 0;
        if (setjmp(probe_env) == 0) {
            t_refused();
            past++;
        } else if (probe_sig == 4) {
            got++;
        }
    }
    sigaction(4, &old, 0);
    return past ? -2 : got;
}
#endif

/* The CPUs' folders as /sys/devices/system/cpu lists them, made up as their files are: a cpu<N> folder for every
   processor and the lists beside them; a processor's folder has its cpufreq and topology folders and its cpu_capacity,
   cpufreq its frequency files. With more than one processor the last one's highest frequency is above the first's: the
   two clusters of a big.LITTLE phone, as a game that sorts its cores by them needs (Asphalt 9 takes the first of each
   group). 1 when so. */
int t_cpu_folders(void)
{
    char all[128], path[96];
    int i, last = 0, cpus = 0, online = 0, freq = 0, topo = 0, cap = 0, leaves = 0;
    void *d;
    t_dirent *e;
    first_line("/sys/devices/system/cpu/possible", all, sizeof(all));
    for (i = 0; all[i] && all[i] != '-'; i++) {}
    if (all[i] == '-') {
        for (i++; all[i] >= '0' && all[i] <= '9'; i++) last = last * 10 + (all[i] - '0');
    }
    d = opendir("/sys/devices/system/cpu");
    if (!d) return -1;
    while ((e = readdir(d)) != 0) {
        if (!strncmp(e->name, "cpu", 3) && e->name[3] >= '0' && e->name[3] <= '9' && e->type == 4) cpus++;     /* DT_DIR */
        if (!strcmp(e->name, "online")) online = 1;
    }
    closedir(d);
    if (cpus != last + 1 || !online) return -2;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d", last);
    d = opendir(path);
    if (!d) return -3;
    while ((e = readdir(d)) != 0) {
        if (!strcmp(e->name, "cpufreq")) freq = 1;
        if (!strcmp(e->name, "topology")) topo = 1;
        if (!strcmp(e->name, "cpu_capacity")) cap = 1;
    }
    closedir(d);
    if (!freq || !topo || !cap) return -4;
    d = opendir("/sys/devices/system/cpu/cpu0/cpufreq");
    if (!d) return -5;
    while ((e = readdir(d)) != 0)
        if (!strcmp(e->name, "cpuinfo_max_freq") || !strcmp(e->name, "scaling_governor")) leaves++;
    closedir(d);
    if (leaves != 2) return -6;
    d = opendir("/sys/devices/system/cpu/cpu0/topology");
    if (!d) return -7;
    leaves = 0;
    while ((e = readdir(d)) != 0)
        if (!strcmp(e->name, "core_siblings_list") || !strcmp(e->name, "core_id")) leaves++;
    closedir(d);
    if (leaves != 2) return -8;
    if (last > 0) {
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", last);
        if (first_number(path) <= first_number("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq")) return -9;
    }
    return 1;
}

/*
 * Named pipes, as Realm uses them (librealm-jni.so: its interprocess condition variables' <file>.<name>.cv and its notifier's
 * <file>.note): mknod(S_IFIFO) beside the database, EEXIST the second time, opened O_RDWR and made non-blocking, a byte
 * written to wake and read back, poll, and an edge-triggered epoll set. Then what Linux says of them besides: every
 * descriptor of a name shares its pipe; stat, lstat, fstat and readdir say a FIFO of no size; a read-only open waits for a
 * writer and a write-only one for a reader, but without blocking a write-only open with no reader is ENXIO; EOF once the
 * writers are gone, and a hang-up only after a writer came; the bytes go with the last end; rename and unlink take the
 * name along or away while an open end keeps its pipe; mkfifoat and mknodat by a directory's descriptor; no device made
 * (EPERM); truncate EINVAL; a write-only end not read (EBADF); mknodat by number. 31, or the negated step that failed.
 */
int mknod(const char *, unsigned, unsigned long);
int mknodat(int, const char *, unsigned, unsigned long);
int mkfifo(const char *, unsigned);
int mkfifoat(int, const char *, unsigned);
int rename(const char *, const char *);
int truncate(const char *, long);
/* (struct stat's inode number as a word, where t_ashmem's ST_* find the rest: the 32-bit ABIs' __st_ino, the 64-bit ones' st_ino.) */
enum { ST_INO = sizeof(long) == 8 ? 2 : 3, FIFO_S_IFMT = 0170000, FIFO_S_IFIFO = 0010000, FIFO_S_IFREG = 0100000 };
#if defined(__arm__)
enum { FIFO_NR_mknodat = 324 };
#elif defined(__aarch64__)
enum { FIFO_NR_mknodat = 33 };
#elif defined(__x86_64__)
enum { FIFO_NR_mknodat = 259 };
#else
enum { FIFO_NR_mknodat = 297 };
#endif

static char g_fifo_path[256];
static volatile int g_fifo_opened;

/* A read-only open that waits for a writer, then everything until EOF: 1 when that was "hi". */
static void *fifo_reader(void *arg)
{
    char buf[8];
    int fd, n, total = 0;
    (void)arg;
    fd = open(g_fifo_path, 0);
    if (fd < 0) return (void *)-1L;
    g_fifo_opened = 1;
    while (total < (int)sizeof(buf) && (n = (int)read(fd, buf + total, sizeof(buf) - total)) > 0) total += n;
    close(fd);
    return (void *)(long)(total == 2 && buf[0] == 'h' && buf[1] == 'i' ? 1 : -2);
}

/* A write-only open that waits for a reader, then "w". */
static void *fifo_writer(void *arg)
{
    int fd;
    (void)arg;
    fd = open(g_fifo_path, 1);
    if (fd < 0) return (void *)-1L;
    g_fifo_opened = 1;
    if (write(fd, "w", 1) != 1) return (void *)-2L;
    close(fd);
    return (void *)1L;
}

static int fifo_mode(const char *path, int follow)
{
    unsigned st[40];
    memset(st, 0, sizeof(st));
    if ((follow ? stat(path, st) : lstat(path, st)) != 0) return -1;
    return st[ST_SIZE] || st[ST_SIZE + 1] ? -2 : (int)(st[ST_MODE] & FIFO_S_IFMT);
}

int t_fifo(const char *dir)
{
    char path[256], moved[256], c = 0, buf[4];
    unsigned st[40], fst[40];
    int fd, fd2, w, r, ep, dfd, n = 0, found = 0;
    t_pollfd p;
    t_epoll_event ev[2];
    void *d, *res = 0;
    t_dirent *e;
    pthread_t t;
    snprintf(path, sizeof(path), "%s/default.realm.cv", dir);
    snprintf(moved, sizeof(moved), "%s/moved.cv", dir);
    unlink(path);
    unlink(moved);
    /* As Realm makes it, mkfifo being mknod in the NDK's headers before Android 5. */
    if (mknod(path, FIFO_S_IFIFO | 0600, 0) != 0) return -1;
    if (mknod(path, FIFO_S_IFIFO | 0600, 0) != -1 || *__errno() != 17 || mkfifo(path, 0600) != -1 || *__errno() != 17) return -2;   /* EEXIST */
    if (fifo_mode(path, 1) != FIFO_S_IFIFO || fifo_mode(path, 0) != FIFO_S_IFIFO) return -3;
    fd = open(path, 2);                                           /* O_RDWR: never waits */
    if (fd < 0 || fcntl(fd, 4, 04000) != 0 || (fcntl(fd, 3) & 04003) != 04002) return -4;   /* F_SETFL O_NONBLOCK; F_GETFL */
    memset(st, 0, sizeof(st));
    memset(fst, 0, sizeof(fst));
    if (stat(path, st) != 0 || fstat(fd, fst) != 0 || (fst[ST_MODE] & FIFO_S_IFMT) != FIFO_S_IFIFO || fst[ST_INO] != st[ST_INO]) return -5;
    if (read(fd, &c, 1) != -1 || *__errno() != 11) return -6;   /* empty, a writer there (itself): EAGAIN */
    /* A second descriptor of the name: the same pipe. */
    fd2 = open(path, 2 | 04000);
    if (fd2 < 0 || write(fd2, "x", 1) != 1) return -7;
    p.fd = fd;
    p.events = 1;
    p.revents = 0;
    if (poll(&p, 1, 0) != 1 || p.revents != 1 || ioctl(fd, 0x541B, &n) != 0 || n != 1) return -8;   /* POLLIN; FIONREAD */
    if (read(fd, &c, 1) != 1 || c != 'x' || poll(&p, 1, 0) != 0) return -9;
    /* Realm's notifier: EPOLLIN | EPOLLET, a report for each write. */
    ep = epoll_create1(0);
    memset(ev, 0, sizeof(ev));
    ev[0].events = 0x80000001u;
    ev[0].data = 5;
    if (ep < 0 || epoll_ctl(ep, 1, fd, ev) != 0 || epoll_wait(ep, ev, 2, 0) != 0) return -10;
    if (write(fd2, "y", 1) != 1 || epoll_wait(ep, ev, 2, 1000) != 1 || ev[0].data != 5 || epoll_wait(ep, ev, 2, 0) != 0) return -11;
    if (write(fd, "z", 1) != 1 || epoll_wait(ep, ev, 2, 1000) != 1) return -12;
    if (read(fd2, buf, sizeof(buf)) != 2 || buf[0] != 'y' || buf[1] != 'z') return -13;
    close(ep);
    /* Opens without blocking: for writing, a reader is there; for reading, always. */
    w = open(path, 1 | 04000);
    r = open(path, 0 | 04000);
    if (w < 0 || r < 0 || read(w, &c, 1) != -1 || *__errno() != 9) return -14;   /* a write-only end: EBADF */
    close(w);
    close(r);
    /* The bytes go with the last end. */
    if (write(fd, "q", 1) != 1) return -15;
    close(fd);
    close(fd2);
    fd = open(path, 2 | 04000);
    if (fd < 0 || read(fd, &c, 1) != -1 || *__errno() != 11) return -16;
    close(fd);
    if (open(path, 1 | 04000) != -1 || *__errno() != 6) return -17;            /* nobody reads: ENXIO */
    /* A hang-up only once a writer has come; then EOF. */
    r = open(path, 0 | 04000);
    p.fd = r;
    p.events = 1;
    p.revents = 0;
    if (r < 0 || poll(&p, 1, 0) != 0 || read(r, &c, 1) != 0) return -18;
    w = open(path, 1 | 04000);
    if (w < 0) return -19;
    close(w);
    if (poll(&p, 1, 0) != 1 || !(p.revents & 0x10) || read(r, &c, 1) != 0) return -20;   /* POLLHUP, EOF */
    close(r);
    /* Blocking opens wait for the other side. */
    snprintf(g_fifo_path, sizeof(g_fifo_path), "%s", path);
    g_fifo_opened = 0;
    if (pthread_create(&t, 0, fifo_reader, 0) != 0) return -21;
    usleep(50000);
    if (g_fifo_opened) return -21;
    w = open(path, 1);
    if (w < 0 || write(w, "hi", 2) != 2) return -21;
    close(w);
    if (pthread_join(t, &res) != 0 || (long)res != 1) return -21;
    g_fifo_opened = 0;
    if (pthread_create(&t, 0, fifo_writer, 0) != 0) return -22;
    usleep(50000);
    if (g_fifo_opened) return -22;
    r = open(path, 0 | 04000);
    if (r < 0 || pthread_join(t, &res) != 0 || (long)res != 1 || read(r, &c, 1) != 1 || c != 'w') return -22;
    close(r);
    /* readdir: DT_FIFO. */
    d = opendir(dir);
    if (!d) return -23;
    while ((e = readdir(d)) != 0)
        if (!strcmp(e->name, "default.realm.cv")) found = e->type;
    closedir(d);
    if (found != 1) return -23;
    /* rename takes the name along, an open end keeps its pipe; unlink takes it away, and a node made anew there has another. */
    fd = open(path, 2 | 04000);
    if (fd < 0 || write(fd, "a", 1) != 1 || rename(path, moved) != 0 || fifo_mode(moved, 1) != FIFO_S_IFIFO || fifo_mode(path, 1) != -1) return -24;
    fd2 = open(moved, 2 | 04000);
    if (fd2 < 0 || read(fd2, &c, 1) != 1 || c != 'a' || write(fd, "b", 1) != 1) return -24;
    close(fd2);
    if (unlink(moved) != 0 || fifo_mode(moved, 1) != -1 || mkfifo(moved, 0600) != 0) return -25;
    fd2 = open(moved, 2 | 04000);
    if (fd2 < 0 || read(fd2, &c, 1) != -1 || read(fd, &c, 1) != 1 || c != 'b') return -25;
    close(fd2);
    close(fd);
    /* By a directory's descriptor, and by AT_FDCWD; a FIFO is no file to cut; no device; a plain file by mknod. */
    unlink(moved);
    dfd = open(dir, 0);
    if (dfd < 0 || mkfifoat(dfd, "moved.cv", 0600) != 0 || fifo_mode(moved, 1) != FIFO_S_IFIFO || unlink(moved) != 0) return -26;
    close(dfd);
    if (mknodat(-100, moved, FIFO_S_IFIFO | 0600, 0) != 0 || fifo_mode(moved, 0) != FIFO_S_IFIFO) return -27;
    if (truncate(moved, 0) != -1 || *__errno() != 22 || fifo_mode(moved, 1) != FIFO_S_IFIFO || unlink(moved) != 0) return -28;   /* EINVAL */
    if (mknod(moved, 0020000 | 0600, 0x0103) != -1 || *__errno() != 1) return -29;                     /* S_IFCHR: EPERM */
    if (mknod(moved, FIFO_S_IFREG | 0600, 0) != 0 || fifo_mode(moved, 1) != FIFO_S_IFREG || unlink(moved) != 0) return -30;
    /* And by number, as syscall(__NR_mknodat) makes one. */
    if (syscall(FIFO_NR_mknodat, -100, moved, FIFO_S_IFIFO | 0600, 0) != 0 || fifo_mode(moved, 1) != FIFO_S_IFIFO || unlink(moved) != 0) return -31;
    return 31;
}

/*
 * Realm's reader view of a database (realm-core's SlabAlloc::update_reader_view): 64 MB reserved with no access, the file's
 * first page mapped shared and read-only over its start (MAP_FIXED), the next page mapped on after it as the file grows;
 * its commits are written through another shared mapping of the file, writable, and msync. The view sees each commit, and
 * what pwrite writes, as a kernel's page cache shows every mapping of a file the same bytes; and a page mapped anonymous over
 * the view's start is that alone, no longer the file's. 7, or the negated step that failed.
 */
int msync(void *, size_t, int);
int t_realm_view(const char *dir)
{
    char path[256];
    unsigned char page[4096];
    unsigned char *view, *window, *anon;
    int fd;
    snprintf(path, sizeof(path), "%s/view.realm", dir);
    unlink(path);
    fd = open(path, 0102, 0600);                                  /* O_RDWR | O_CREAT */
    memset(page, 0, sizeof(page));
    memcpy(page, "T-DB", 4);
    if (fd < 0 || write(fd, page, sizeof(page)) != (long)sizeof(page)) return -1;
    view = (unsigned char *)mmap(0, 64 << 20, 0, 0x22, -1, 0);    /* PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS */
    if (view == (unsigned char *)-1) return -2;
    if (mmap(view, 4096, 1, 0x11, fd, 0) != view || view[0] != 'T' || view[2408] != 0) return -3;   /* PROT_READ, MAP_SHARED | MAP_FIXED */
    /* A commit through a window of its own: the top array at 2408, synced. */
    window = (unsigned char *)mmap(0, 4096, 3, 0x01, fd, 0);       /* PROT_READ | PROT_WRITE, MAP_SHARED */
    if (window == (unsigned char *)-1) return -4;
    window[2408] = 0x41;
    window[2409] = 0x42;
    if (msync(window, 4096, 4) != 0 || view[2408] != 0x41 || view[2409] != 0x42) return -4;          /* MS_SYNC */
    /* Written through the descriptor. */
    if (pwrite(fd, "Z", 1, 100) != 1 || view[100] != 'Z') return -5;
    /* The file grown a page, mapped on after the first; a commit there. */
    memset(page, 0, sizeof(page));
    if (pwrite(fd, page, sizeof(page), 4096) != (long)sizeof(page)) return -6;
    if (mmap(view + 4096, 4096, 1, 0x11, fd, 4096) != view + 4096) return -6;
    munmap(window, 4096);
    window = (unsigned char *)mmap(0, 8192, 3, 0x01, fd, 0);
    if (window == (unsigned char *)-1) return -6;
    window[4096 + 8] = 0x77;
    if (msync(window, 8192, 4) != 0 || view[4096 + 8] != 0x77 || view[2408] != 0x41) return -6;
    /* Anonymous memory mapped over the view's start: its own, zero, and what the file is written after does not reach it. */
    anon = (unsigned char *)mmap(view, 8192, 3, 0x32, -1, 0);     /* MAP_PRIVATE | MAP_FIXED | MAP_ANONYMOUS */
    if (anon != view || view[0] != 0) return -7;
    if (pwrite(fd, "Y", 1, 0) != 1 || view[0] != 0 || view[4096 + 8] != 0) return -7;
    munmap(window, 8192);
    munmap(view, 64 << 20);
    close(fd);
    unlink(path);
    return 7;
}

/*
 * An inline hook on a JNIEnv function, as an app puts one on ART's in libart.so (AppGuard's on FatalError, Ark ReCode's
 * protection): GetVersion's first instructions -- 8 bytes on 32-bit ARM, 16 on ARM64, 14 on x86_64, 5 on x86, what a hook
 * writes there -- copied into a trampoline that runs them and jumps back past them, as a hook that does not look at them
 * copies them; the 16 KB from the 16 KB boundary below made writable by mprotect, as AppGuard asks for FatalError's, and
 * the jump to the hook written over them; the hook calls the original
 * through the trampoline and adds 0x100000. Then GetVersion through the table (the hook's answer, counted), the original
 * through the trampoline, the code put back and GetVersion again. 0 when all went as on Android, a negative step else.
 */
static int (*jni_original)(void **env);
static int jni_hook_calls;
static int jni_hook(void **env)
{
    jni_hook_calls++;
    return jni_original(env) + 0x100000;
}

static void jni_flush(unsigned char *start, unsigned char *end)
{
#if defined(__arm__)
    void *libc = dlopen("libc.so", 0);
    int (*flush)(long, long, long) = libc ? dlsym(libc, "cacheflush") : 0;
    if (flush) flush((long)start, (long)end, 0);
#elif defined(__aarch64__)
    unsigned char *p;
    for (p = (unsigned char *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish" : : : "memory");
    for (p = (unsigned char *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("ic ivau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish\n isb" : : : "memory");
#else
    (void)start;
    (void)end;
#endif
}

/* The jump to `to` a hook writes at `at` (`thumb`: in Thumb state, with `to` a Thumb address); its length. */
static size_t jni_jump(unsigned char *at, size_t to, int thumb)
{
#if defined(__arm__)
    unsigned op = 0xe51ff004u;                                      /* ldr pc, [pc, #-4] */
    unsigned short op16[2] = { 0xf8df, 0xf000 };                    /* ldr.w pc, [pc, #0] */
    unsigned addr = (unsigned)to;
    if (thumb) memcpy(at, op16, 4);
    else memcpy(at, &op, 4);
    memcpy(at + 4, &addr, 4);
    return 8;
#elif defined(__aarch64__)
    static const unsigned op[2] = { 0x58000051u, 0xd61f0220u };     /* ldr x17, #8; br x17; the address after them */
    (void)thumb;
    memcpy(at, op, 8);
    memcpy(at + 8, &to, 8);
    return 16;
#elif defined(__x86_64__)
    (void)thumb;
    at[0] = 0xff;                                                   /* jmp *0(%rip), the address after it */
    at[1] = 0x25;
    memset(at + 2, 0, 4);
    memcpy(at + 6, &to, 8);
    return 14;
#else
    int rel = (int)(to - ((size_t)at + 5));                         /* jmp rel32 */
    (void)thumb;
    at[0] = 0xe9;
    memcpy(at + 1, &rel, 4);
    return 5;
#endif
}

int t_jni_hook(void **env)
{
    int (*volatile get_version)(void **) = (int (*)(void **))((void **)*env)[4];
    size_t at = (size_t)get_version, n;
    int thumb = 0, result = 0, want;
    unsigned char *code, *tramp, saved[16], jump[16];
    void *page;
#if defined(__arm__)
    thumb = (int)(at & 1);
#endif
    code = (unsigned char *)(at & ~(size_t)1);
    page = (void *)((size_t)code & ~(size_t)16383);
    want = get_version(env);
    if (want != 0x10006) return -1;
    /* The trampoline: the instructions the jump will cover, then a jump back past them. */
    n = jni_jump(jump, (size_t)jni_hook, thumb);
    if (((size_t)code & 4095) + n > 4096 || (thumb && ((size_t)code & 3))) return -2;
    tramp = mmap(0, 4096, 3, 0x22, -1, 0);
    if (tramp == (void *)-1) return -3;
    memcpy(saved, code, n);
    memcpy(tramp, saved, n);
    jni_jump(tramp + n, ((size_t)(code + n)) | (size_t)thumb, thumb);
    jni_flush(tramp, tramp + 32);
    if (mprotect(tramp, 4096, 5)) result = -4;
    jni_original = (int (*)(void **))((size_t)tramp | (size_t)thumb);
    if (!result && jni_original(env) != want) result = -5;
    /* The hook: the page writable, the jump written, made executable again. */
    if (!result && mprotect(page, 16384, 7)) result = -6;
    if (!result) {
        memcpy(code, jump, n);
        jni_flush(code, code + n);
        if (mprotect(page, 16384, 5)) result = -7;
    }
    jni_hook_calls = 0;
    if (!result && get_version(env) != want + 0x100000) result = -8;
    if (!result && ((int (*)(void **))((void **)*env)[4])(env) != want + 0x100000) result = -9;
    if (!result && (jni_hook_calls != 2 || jni_original(env) != want)) result = -10;
    /* Put back as the file had it, and called as before. */
    if (!result) {
        if (mprotect(page, 16384, 7)) return -11;
        memcpy(code, saved, n);
        jni_flush(code, code + n);
        if (mprotect(page, 16384, 5)) return -12;
        if (get_version(env) != want || jni_hook_calls != 2) result = -13;
    }
    munmap(tramp, 4096);
    return result;
}

/* GetVersion through the table `times` times, for its cost: how many answered JNI 1.6. */
int t_jni_calls(void **env, int times)
{
    int (*get_version)(void **) = (int (*)(void **))((void **)*env)[4], sum = 0, i;
    for (i = 0; i < times; i++) sum += get_version(env) == 0x10006;
    return sum;
}

/*
 * dirfd, as Rust's std reads a directory's entries (fs::read_dir, then DirEntry::metadata: fstatat(dirfd(dir), name,
 * AT_SYMLINK_NOFOLLOW)): a file of five bytes written in `dir`, found by readdir, and stat'ed by name through the
 * listing's descriptor, which stays the same at a second call; fdopendir's descriptor is its dirfd. AnkiDroid's media sync
 * failed with EOPNOTSUPP there (compatibility report #128). 3, or the negated step that failed.
 */
int dirfd(void *);
void *fdopendir(int);
int t_dirfd(const char *dir)
{
    char path[256];
    unsigned st[40];
    void *d;
    t_dirent *e;
    int fd, found = 0, r = 3;
    snprintf(path, sizeof(path), "%s/t_dirfd.txt", dir);
    fd = open(path, 0101 | 01000, 0600);                /* O_WRONLY | O_CREAT | O_TRUNC */
    if (fd < 0) return -1;
    if (write(fd, "hello", 5) != 5) r = -2;
    close(fd);
    d = opendir(dir);
    if (!d) r = -3;
    while (r > 0 && (e = readdir(d)) != 0)
        if (!strcmp(e->name, "t_dirfd.txt")) found = 1;
    if (r > 0 && !found) r = -4;
    if (r > 0 && ((fd = dirfd(d)) < 0 || dirfd(d) != fd)) r = -5;
    memset(st, 0, sizeof(st));
    if (r > 0 && (fstatat(fd, "t_dirfd.txt", st, 0x100) != 0 || st[ST_SIZE] != 5 || (st[ST_MODE] & 0170000) != 0100000)) r = -6;
    if (d) closedir(d);
    if (r > 0) {
        fd = open(dir, 0);                              /* O_RDONLY: a directory opens so on Linux */
        d = fd >= 0 ? fdopendir(fd) : 0;
        if (!d) r = -7;
        else {
            if (dirfd(d) != fd) r = -8;
            closedir(d);
        }
    }
    unlink(path);
    return r;
}

/* /proc as a folder, listed: the process's own by getpid's number, and self. 1 when both are there. */
int t_proc_dir(void)
{
    char own[16];
    void *d = opendir("/proc");
    t_dirent *e;
    int pid = 0, self = 0;
    if (!d) return -1;
    snprintf(own, sizeof(own), "%d", getpid());
    while ((e = readdir(d)) != 0) {
        if (!strcmp(e->name, own)) pid = 1;
        if (!strcmp(e->name, "self")) self = 1;
    }
    closedir(d);
    return pid && self;
}

/*
 * Threads' stacks as each thread finds its own (bionic/mg_pthread.c: on 32-bit ARM a stack of the threads' stacks' region,
 * region_main): `n` threads of `want` bytes of stack (0: the default), each reading its stack with pthread_getattr_np, as
 * ART and a collector read it, and finding its own locals in it and at least `expect` bytes (what it asked for, or the
 * cap on a native thread's stack, mg_pthread.c); `seen` (the host's, may be 0)
 * told the bounds and a local's address on the thread, for its own look; and, `deep_kb` not 0, that many frames of a
 * kilobyte each written on the way down. The stacks' bases and sizes into los and sizes (may be 0). How many threads did
 * not find all of it so; a negative number where one could not be started. Each thread waits for all of them to have
 * looked before it ends, so that all their stacks are there at once.
 */
int pthread_getattr_np(pthread_t, pthread_attr_t *);
int pthread_attr_getstack(const pthread_attr_t *, void **, size_t *);
int pthread_attr_init(pthread_attr_t *);
int pthread_attr_destroy(pthread_attr_t *);
int pthread_attr_setstacksize(pthread_attr_t *, size_t);
int pthread_attr_setdetachstate(pthread_attr_t *, int);
void pthread_exit(void *) __attribute__((noreturn));
typedef int (*t_stack_seen_fn)(void *lo, size_t size, void *sp);

typedef struct t_stack_job {
    size_t want, expect;
    int deep_kb, ok, depth, n;
    t_stack_seen_fn seen;
    void *lo;
    size_t size;
} t_stack_job;

/* How many of t_stack_threads's threads have looked: each waits for all of them (two seconds at most), all alive at once. */
static volatile int g_stack_looked;

__attribute__((noinline)) static int stack_down(int kb)
{
    volatile unsigned char frame[1024];
    __asm__ volatile("" : : "r"((const void *)frame) : "memory");
    frame[0] = (unsigned char)kb;
    frame[sizeof(frame) - 1] = (unsigned char)kb;
    return kb > 1 ? stack_down(kb - 1) + (frame[0] == frame[sizeof(frame) - 1]) : 1;
}

static void *stack_job_run(void *p)
{
    t_stack_job *j = (t_stack_job *)p;
    pthread_attr_t a;
    void *lo = 0;
    size_t size = 0;
    volatile char here = 0;
    if (!pthread_getattr_np(pthread_self(), &a)) {
        pthread_attr_getstack(&a, &lo, &size);
        pthread_attr_destroy(&a);
    }
    j->lo = lo;
    j->size = size;
    j->ok = lo && (char *)&here > (char *)lo && (char *)&here < (char *)lo + size && size >= j->expect && (!j->seen || j->seen(lo, size, (void *)&here));
    if (j->deep_kb) j->depth = stack_down(j->deep_kb);
    __sync_fetch_and_add(&g_stack_looked, 1);
    {
        long until;
        for (until = now_ms() + 2000; g_stack_looked < j->n && now_ms() < until;) usleep(1000);
    }
    return 0;
}

int t_stack_threads(int n, size_t want, size_t expect, int deep_kb, t_stack_seen_fn seen, void **los, size_t *sizes)
{
    pthread_t t[64];
    t_stack_job *j;
    pthread_attr_t a;
    int i, bad = 0;
    if (n > 64) n = 64;
    j = (t_stack_job *)calloc((size_t)n, sizeof(*j));
    if (!j) return -100;
    g_stack_looked = 0;
    for (i = 0; i < n; i++) {
        j[i].n = n;
        j[i].want = want;
        j[i].expect = expect;
        j[i].deep_kb = deep_kb;
        j[i].seen = seen;
        pthread_attr_init(&a);
        if (want) pthread_attr_setstacksize(&a, want);
        if (pthread_create(&t[i], &a, stack_job_run, &j[i]) != 0) {
            pthread_attr_destroy(&a);
            while (i-- > 0) pthread_join(t[i], 0);
            free(j);
            return -1;
        }
        pthread_attr_destroy(&a);
    }
    for (i = 0; i < n; i++) {
        pthread_join(t[i], 0);
        if (!j[i].ok || (deep_kb && j[i].depth != deep_kb)) bad++;
        if (los) los[i] = j[i].lo;
        if (sizes) sizes[i] = j[i].size;
    }
    free(j);
    return bad;
}

/* pthread_exit from 200 frames down: the thread's value is what it gave pthread_exit (42), its frames left as they were. */
__attribute__((noinline)) static int exit_down(int n)
{
    volatile unsigned char frame[512];
    __asm__ volatile("" : : "r"((const void *)frame) : "memory");
    frame[0] = 1;
    if (!n) pthread_exit((void *)42L);
    return exit_down(n - 1) + frame[0];
}

static void *exit_down_run(void *p) { (void)p; return (void *)(long)exit_down(200); }

int t_stack_exit(void)
{
    pthread_t t;
    void *r = 0;
    if (pthread_create(&t, 0, exit_down_run, 0) != 0) return -1;
    pthread_join(t, &r);
    return (int)(long)r;
}

/*
 * `rounds` rounds of 16 threads started and joined, their stacks of 640 KB to 1 MB by turns, and `detached` threads that
 * nobody joins, each ending as it starts: how many of all of them ran (rounds * 16 + detached when all did; the detached
 * waited for up to five seconds).
 */
static volatile int g_stack_ran;

static void *stack_ran(void *p)
{
    volatile unsigned char frame[256];
    __asm__ volatile("" : : "r"((const void *)frame) : "memory");
    frame[0] = (unsigned char)(long)p;
    __sync_fetch_and_add(&g_stack_ran, 1);
    return 0;
}

int t_stack_churn(int rounds, int detached)
{
    pthread_t t[16];
    pthread_attr_t a;
    int r, i, started = 0;
    long until;
    g_stack_ran = 0;
    for (r = 0; r < rounds; r++) {
        int n = 0;
        for (i = 0; i < 16; i++) {
            pthread_attr_init(&a);
            pthread_attr_setstacksize(&a, (size_t)(640 + 64 * ((r + i) % 7)) * 1024);
            if (pthread_create(&t[n], &a, stack_ran, (void *)(long)i) == 0) n++;
            pthread_attr_destroy(&a);
        }
        for (i = 0; i < n; i++) pthread_join(t[i], 0);
        started += n;
    }
    for (i = 0; i < detached; i++) {
        pthread_t d;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, 1);
        if (pthread_create(&d, &a, stack_ran, (void *)(long)i) == 0) started++;
        pthread_attr_destroy(&a);
    }
    for (until = now_ms() + 5000; g_stack_ran < started && now_ms() < until;) usleep(1000);
    return g_stack_ran;
}

/*
 * A stack that a thread has used, as the next thread of its size finds it: the first writes 300 KB of its stack with a mark
 * and ends; the second, of the same size, looks at its stack from its lowest 16 KB up to 8 KB below its own frame. The words
 * there that are not 0, and the two stacks' bases into lo (two). (A thread's stack of the threads' stacks' region is the
 * same stack again, decommitted in between: none. A C library's cache of stacks may give one back as it was.)
 */
static void *stack_dirty(void *p)
{
    volatile unsigned char frame[300 * 1024];
    pthread_attr_t a;
    void *lo = 0;
    size_t size = 0, i;
    __asm__ volatile("" : : "r"((const void *)frame) : "memory");
    for (i = 0; i < sizeof(frame); i++) frame[i] = 0xA5;
    if (!pthread_getattr_np(pthread_self(), &a)) {
        pthread_attr_getstack(&a, &lo, &size);
        pthread_attr_destroy(&a);
    }
    *(void **)p = lo;
    return 0;
}

static void *stack_clean(void *p)
{
    pthread_attr_t a;
    void *lo = 0;
    size_t size = 0;
    volatile char here = 0;
    long dirty = 0;
    const unsigned *w, *end;
    if (!pthread_getattr_np(pthread_self(), &a)) {
        pthread_attr_getstack(&a, &lo, &size);
        pthread_attr_destroy(&a);
    }
    ((void **)p)[0] = lo;
    if (!lo) return (void *)-1L;
    end = (const unsigned *)(((unsigned long)&here - 8192) & ~3ul);
    for (w = (const unsigned *)((char *)lo + 16384); w < end; w++) dirty += *w != 0;
    return (void *)dirty;
}

long t_stack_reused(size_t want, void **lo)
{
    pthread_attr_t a;
    pthread_t t;
    void *r = 0;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, want);
    if (pthread_create(&t, &a, stack_dirty, &lo[0]) != 0) return -1;
    pthread_join(t, 0);
    usleep(200000);                                   /* (the first's stack given back after its join returned) */
    if (pthread_create(&t, &a, stack_clean, &lo[1]) != 0) return -2;
    pthread_join(t, &r);
    pthread_attr_destroy(&a);
    return (long)r;
}
