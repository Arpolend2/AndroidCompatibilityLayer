#include "../../src/bionic/mg_pthread.c"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>

static pthread_mutex_t test_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int in_scope, release_scope, cleanup_started, cleanup_finished, forgotten;
static int new_key, other_key;
static _Thread_local int test_scope;
static _Thread_local int pause_scope;

int mg_ld_scope(void)
{
    if (pause_scope) {
        pthread_mutex_lock(&test_lock);
        in_scope = 1;
        pthread_cond_broadcast(&changed);
        while (!release_scope) pthread_cond_wait(&changed, &test_lock);
        pthread_mutex_unlock(&test_lock);
    }
    return test_scope;
}

bool mg_ld_lib_holds(const mg_lib *lib, mg_addr addr) { (void)lib; (void)addr; return false; }
void mg_lock_acquire(mg_lock *lock) { assert(pthread_mutex_lock(&lock->m) == 0); }
void mg_lock_release(mg_lock *lock) { assert(pthread_mutex_unlock(&lock->m) == 0); }
i32 mg_atomic_cas(volatile i32 *p, i32 expected, i32 value)
{
    __atomic_compare_exchange_n(p, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST); }

static void *create_key(void *unused)
{
    (void)unused;
    test_scope = 9;
    pause_scope = 1;
    assert(g_key_create(&new_key, 0) == 0);
    return NULL;
}

static void *cleanup_scope(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&test_lock);
    cleanup_started = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&test_lock);
    forgotten = mg_pthread_forget_keys(7, NULL, 0);
    pthread_mutex_lock(&test_lock);
    cleanup_finished = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&test_lock);
    return NULL;
}

int main(void)
{
    pthread_t creator, cleaner;
    struct timespec until;
    int old_key;
    test_scope = 7;
    assert(g_key_create(&old_key, 0) == 0);
    assert(g_key_delete(old_key) == 0);
    assert(pthread_create(&creator, NULL, create_key, NULL) == 0);
    pthread_mutex_lock(&test_lock);
    while (!in_scope) pthread_cond_wait(&changed, &test_lock);
    pthread_mutex_unlock(&test_lock);
    assert(pthread_create(&cleaner, NULL, cleanup_scope, NULL) == 0);
    pthread_mutex_lock(&test_lock);
    while (!cleanup_started) pthread_cond_wait(&changed, &test_lock);
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 100000000;
    if (until.tv_nsec >= 1000000000) { until.tv_sec++; until.tv_nsec -= 1000000000; }
    while (!cleanup_finished && pthread_cond_timedwait(&changed, &test_lock, &until) == 0) {}
    release_scope = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&test_lock);
    assert(pthread_join(creator, NULL) == 0);
    assert(pthread_join(cleaner, NULL) == 0);
    assert(forgotten == 0 && g_keys[new_key].used && g_keys[new_key].scope == 9);
    test_scope = 9;
    assert(g_key_create(&other_key, 0) == 0 && other_key != new_key);
    assert(mg_pthread_forget_keys(9, NULL, 0) == 2);
    assert(g_key_delete(new_key) == G_EINVAL && g_key_delete(other_key) == G_EINVAL);
    puts("pthread key scope race test passed");
    return 0;
}
