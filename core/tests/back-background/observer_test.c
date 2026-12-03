#include "../../src/drivers/mg_java.c"
#include <assert.h>

void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void mg_lock_init(mg_lock *lock) { pthread_mutex_init(&lock->m, NULL); }
void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }
void mg_cond_init(mg_cond *cond) { pthread_cond_init(&cond->c, NULL); cond->monotonic = false; }
void mg_cond_broadcast(mg_cond *cond) { pthread_cond_broadcast(&cond->c); }
void mg_thread_yield(void) { sched_yield(); }
u64 mg_time_monotonic_ns(void) { return 123; }
i32 mg_atomic_cas(volatile i32 *p, i32 expect, i32 value)
{
    return __sync_val_compare_and_swap(p, expect, value);
}
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __sync_lock_test_and_set(p, value); }

static void MEGLER_CB notified(void *user) { ++*(int *)user; }

int main(void)
{
    int calls = 0, other = 0;
    mg_jcall call = {0};
    Native_toBack(&call);
    assert(B.late_ns == 123);
    assert(megler_set_background_observer(&calls, notified));
    assert(!megler_set_background_observer(&other, notified));
    assert(!megler_set_background_observer(&other, NULL));
    B.waiting = true;
    B.sent = 42;
    Native_toBack(&call);
    assert(B.left == 42 && calls == 0);
    B.waiting = false;
    Native_toBack(&call);
    assert(calls == 1 && B.late_ns == 0);
    assert(megler_set_background_observer(&calls, NULL));
    Native_toBack(&call);
    assert(calls == 1 && B.late_ns == 123);
    return 0;
}
