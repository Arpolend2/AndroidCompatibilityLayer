#include "../../include/megler.h"
#include "../../src/host/mg_host.h"

#include <assert.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

void *mg_alloc(size_t size) { void *p = calloc(1, size); assert(p); return p; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void mg_note_once(const char *fmt, ...) { (void)fmt; }

static int running = 1;
static unsigned long count;

static void worker(void *arg)
{
    (void)arg;
    while (__atomic_load_n(&running, __ATOMIC_RELAXED))
        __atomic_add_fetch(&count, 1, __ATOMIC_RELAXED);
}

int main(void)
{
    mg_thread *thread;
    mg_thread_regs regs;
    int i;
    alarm(20);
    thread = mg_thread_start(worker, NULL, 0, "suspend-test");
    assert(thread);
    while (__atomic_load_n(&count, __ATOMIC_RELAXED) == 0) sched_yield();
    for (i = 0; i < 100; ++i) {
        unsigned long stopped;
        assert(mg_thread_suspend_ask(thread));
        assert(mg_thread_suspend_wait(thread, &regs));
        stopped = __atomic_load_n(&count, __ATOMIC_RELAXED);
        usleep(1000);
        assert(__atomic_load_n(&count, __ATOMIC_RELAXED) == stopped);
        assert(mg_thread_resume_ask(thread));
        mg_thread_resume_wait(thread);
        while (__atomic_load_n(&count, __ATOMIC_RELAXED) == stopped) sched_yield();
        assert(mg_thread_suspend_ask(thread));
        mg_thread_suspend_cancel(thread);
    }
    __atomic_store_n(&running, 0, __ATOMIC_RELAXED);
    mg_thread_join(thread);
    alarm(0);
    puts("POSIX suspension checks passed");
    return 0;
}
