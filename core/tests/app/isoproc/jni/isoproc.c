/*
 * The native library of the test app `isoproc`. Each process has its own copy of it, as each of Chrome's renderers has its
 * own libchrome.so: its count starts at 0 in each, its getpid is its process's, and a thread it makes finds this copy's
 * symbols by dlsym. exitSoon _exits from a thread of its own, as Chrome's renderer does when its browser lets it go.
 */
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static int g_count;
__attribute__((visibility("default"))) int isoproc_marker;

JNIEXPORT jint JNICALL Java_megler_test_isoproc_Lib_bump(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return ++g_count;
}

JNIEXPORT jint JNICALL Java_megler_test_isoproc_Lib_pid(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return getpid();
}

static void *thread_check(void *arg)
{
    int *out = (int *)arg;
    out[0] = dlsym(RTLD_DEFAULT, "isoproc_marker") == (void *)&isoproc_marker;
    out[1] = getpid();
    return NULL;
}

/* 1 when a thread made here finds this copy's marker and has this process's pid. */
JNIEXPORT jint JNICALL Java_megler_test_isoproc_Lib_threadOwn(JNIEnv *env, jclass cls)
{
    pthread_t t;
    int out[2] = { 0, 0 };
    (void)env;
    (void)cls;
    if (pthread_create(&t, NULL, thread_check, out) != 0) return -1;
    pthread_join(t, NULL);
    return out[0] && out[1] == getpid();
}

static void *exiter(void *arg)
{
    usleep(50000);
    _exit((int)(intptr_t)arg);
    return NULL;
}

/*
 * What a renderer holds when it ends, which the end of its process gives back (bionic/mg_libc_misc.c, mg_bionic_end_process):
 * 4 MB it mapped, an exit function and a thread key with a destructor of this copy's, and four threads -- one waiting on a
 * condition for good, one sleeping by turns, one in timed waits, one spinning in its own code. Answers the mapping's address.
 */
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static volatile unsigned g_spins;
static pthread_key_t g_key;

static void at_exit(void) { g_spins++; }
static void key_gone(void *v) { (void)v; g_spins++; }

static void *forever(void *arg)
{
    (void)arg;
    pthread_setspecific(g_key, (void *)1);
    pthread_mutex_lock(&g_mu);
    for (;;) pthread_cond_wait(&g_cv, &g_mu);
    return NULL;
}

static void *sleeper(void *arg)
{
    (void)arg;
    for (;;) usleep(20000);
    return NULL;
}

static void *timed(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_mu);
    for (;;) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 10000000;
        if (ts.tv_nsec >= 1000000000) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000;
        }
        pthread_cond_timedwait(&g_cv, &g_mu, &ts);
    }
    return NULL;
}

static void *spinner(void *arg)
{
    (void)arg;
    for (;;) {
        unsigned i;
        for (i = 0; i < 100000; i++) g_spins++;
        sched_yield();
    }
    return NULL;
}

JNIEXPORT jint JNICALL Java_megler_test_isoproc_Lib_hold(JNIEnv *env, jclass cls)
{
    void *(*fns[4])(void *) = { forever, sleeper, timed, spinner };
    size_t size = 4u << 20, i;
    unsigned char *p = (unsigned char *)mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    (void)env;
    (void)cls;
    if (p == MAP_FAILED) return 0;
    for (i = 0; i < size; i += 4096) p[i] = 1;
    atexit(at_exit);
    pthread_key_create(&g_key, key_gone);
    for (i = 0; i < 4; i++) {
        pthread_t t;
        if (pthread_create(&t, NULL, fns[i], NULL) != 0) return 0;
        pthread_detach(t);
    }
    return (jint)(intptr_t)p;
}

/*
 * The resident size /proc/self/statm says, in KB: this process's own, as Chrome's renderer reads it to judge its page's
 * memory -- not the whole app's, which Windows counts as one process (bionic/mg_libc_io.c, process_sizes). -1 unread.
 */
JNIEXPORT jint JNICALL Java_megler_test_isoproc_Lib_statmKb(JNIEnv *env, jclass cls)
{
    unsigned long size = 0, resident = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    (void)env;
    (void)cls;
    if (!f) return -1;
    if (fscanf(f, "%lu %lu", &size, &resident) != 2) resident = 0;
    fclose(f);
    return (jint)(resident * 4);
}

JNIEXPORT void JNICALL Java_megler_test_isoproc_Lib_exitSoon(JNIEnv *env, jclass cls, jint status)
{
    pthread_t t;
    (void)env;
    (void)cls;
    if (pthread_create(&t, NULL, exiter, (void *)(intptr_t)status) == 0) pthread_detach(t);
}

static void *crasher(void *arg)
{
    usleep(50000);
    if ((intptr_t)arg == 1) abort();
    /* An undefined instruction, as Chromium's IMMEDIATE_CRASH ends a renderer that ran out of memory. */
    __builtin_trap();
    return NULL;
}

/*
 * A thread of its own that ends on a fatal signal: 0 an undefined instruction (SIGILL), 1 abort() (SIGABRT). On Android the
 * signal ends this process alone; here too (bionic/mg_libc_misc.c, mg_bionic_fault_process), and the app runs on.
 */
JNIEXPORT void JNICALL Java_megler_test_isoproc_Lib_crashSoon(JNIEnv *env, jclass cls, jint how)
{
    pthread_t t;
    (void)env;
    (void)cls;
    if (pthread_create(&t, NULL, crasher, (void *)(intptr_t)how) == 0) pthread_detach(t);
}
