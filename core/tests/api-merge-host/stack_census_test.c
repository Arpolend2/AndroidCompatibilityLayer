#include <assert.h>
#include <string.h>

#include "../../src/bionic/mg_bionic.c"

static unsigned char stacks[3][65536];
static mg_gthread threads[3];

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
void mg_holder_take(mg_holder *h, const char *what) { (void)h; (void)what; }
void mg_holder_let_go(mg_holder *h) { (void)h; }
i64 mg_mem_touched_from(const void *lo, const void *hi)
{
    (void)hi;
    if (lo == stacks[0]) return 16 * 1024;
    if (lo == stacks[1]) return 48 * 1024;
    return -1;
}
size_t mg_pthread_stack_cap_said(char *out, size_t cap)
{
    return (size_t)snprintf(out, cap, "stack cap test");
}

int main(void)
{
    char out[1024], tiny[2] = { 'x', 'y' };
    int i;
    for (i = 0; i < 3; i++) {
        threads[i].tid = i + 1;
        threads[i].stack_lo = stacks[i];
        threads[i].stack_hi = stacks[i] + sizeof(stacks[i]);
        g_tid_thread[i + 1] = &threads[i];
    }
    strcpy(threads[0].name, "main");
    strcpy(threads[1].name, "worker");
    strcpy(threads[2].name, "unknown");
    mg_stacks_census(tiny, 0);
    assert(tiny[0] == 'x' && tiny[1] == 'y');
    mg_stacks_census(tiny, 1);
    assert(tiny[0] == '\0' && tiny[1] == 'y');
    mg_stacks_census(out, sizeof(out));
    assert(strstr(out, "3 threads' stacks") != NULL);
    assert(strstr(out, "some the host could not say") != NULL);
    assert(strstr(out, "worker (2) 48 KB") != NULL);
    assert(strstr(out, "main (1) 16 KB") != NULL);
    assert(strstr(out, "worker (2) 48 KB") < strstr(out, "main (1) 16 KB"));
    assert(strstr(out, "stack cap test") != NULL);
    mg_gthread_hide_tid(2);
    mg_stacks_census(out, sizeof(out));
    assert(strstr(out, "2 threads' stacks") != NULL);
    assert(strstr(out, "worker") == NULL);
    return 0;
}
