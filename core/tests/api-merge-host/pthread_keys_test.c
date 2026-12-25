#include <assert.h>
#include <pthread.h>
#include <stdint.h>

#include "../../src/bionic/mg_pthread.c"

static pthread_mutex_t test_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread mg_gthread self;

void mg_lock_acquire(mg_lock *l) { (void)l; assert(pthread_mutex_lock(&test_lock) == 0); }
void mg_lock_release(mg_lock *l) { (void)l; assert(pthread_mutex_unlock(&test_lock) == 0); }
i32 mg_atomic_cas(volatile i32 *p, i32 expected, i32 value)
{
    __atomic_compare_exchange_n(p, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST); }
int mg_ld_scope(void) { return 1; }
mg_gthread *mg_gthread_self(void) { return &self; }

static void *exercise(void *unused)
{
    int i, key, value = 42;
    (void)unused;
    for (i = 0; i < 2000; i++) {
        assert(g_key_create(&key, 0) == 0);
        assert((key & KEY_VALID_FLAG) != 0);
        assert(g_setspecific(key, &value) == 0);
        assert(g_getspecific(key) == &value);
        assert(g_key_delete(key) == 0);
    }
    return NULL;
}

int main(void)
{
    pthread_t threads[4];
    int i, key, next, value = 42;
    assert(g_key_create(&key, 0) == 0);
    assert(g_setspecific(key, &value) == 0);
    assert(g_setspecific(0, &value) == G_EINVAL);
    assert(g_key_delete(key & ~KEY_VALID_FLAG) == G_EINVAL);
    assert(g_key_delete(key) == 0);
    assert(g_key_delete(key) == G_EINVAL);
    assert(g_key_create(&next, 0) == 0 && next == key);
    assert(g_getspecific(next) == NULL);
    assert(g_key_delete(next) == 0);
    for (i = 0; i < 4; i++) assert(pthread_create(&threads[i], NULL, exercise, NULL) == 0);
    for (i = 0; i < 4; i++) assert(pthread_join(threads[i], NULL) == 0);
    return 0;
}
