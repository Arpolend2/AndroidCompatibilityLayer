#include "../../src/ndk/mg_ndk.c"
#include <assert.h>
#include <stdarg.h>

static u64 clock_ns;
static mg_looper looper;
static int calls;
static i64 first_frame, second_frame, delayed_frame;

void *mg_alloc(size_t n) { void *p = calloc(1, n); assert(p); return p; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
u64 mg_time_monotonic_ns(void) { return clock_ns; }
i32 mg_fd_write(int fd, const void *buf, u32 n) { (void)fd; (void)buf; return (i32)n; }
mg_addr mg_code_entry(mg_addr fn) { return fn; }

static void callback(i64 frame, void *data)
{
    calls++;
    if (data == (void *)1) {
        first_frame = frame;
        g_choreo_post64(&looper, (mg_addr)callback, (void *)2);
    } else if (data == (void *)2) second_frame = frame;
    else if (data == (void *)3) delayed_frame = frame;
    else assert(0);
}

int main(void)
{
    u64 first, second, delayed;
    clock_ns = 100000000000ull;
    g_choreo_post64(&looper, (mg_addr)callback, (void *)1);
    g_choreo_post_delayed64(&looper, (mg_addr)callback, (void *)3, 60);
    first = looper.frames->frame;
    delayed = looper.frames->next->frame;
    assert(first > clock_ns && delayed >= clock_ns + 60000000ull);
    assert(choreo_timeout(&looper, -1) > 0);
    assert(!choreo_dispatch(&looper, first - 1));
    clock_ns = first;
    assert(choreo_dispatch(&looper, clock_ns));
    assert(calls == 1 && first_frame == (i64)first && first_frame > UINT32_MAX);
    second = looper.frames->frame;
    assert(second > first && second < delayed);
    clock_ns = second;
    assert(choreo_dispatch(&looper, clock_ns));
    assert(calls == 2 && second_frame == (i64)second);
    clock_ns = delayed;
    assert(choreo_dispatch(&looper, clock_ns));
    assert(calls == 3 && delayed_frame == (i64)delayed && !looper.frames);
    assert(choreo_timeout(&looper, 37) == 37);
    puts("Choreographer 64-bit host checks passed");
    return 0;
}
