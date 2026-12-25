#include <assert.h>

#include "../../src/mg_api.c"

static int mkdir_calls, stat_calls, warning_calls;
static bool mkdir_ok, flag_present;
static u64 fake_time = 1;

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
u64 mg_time_monotonic_ns(void) { return fake_time; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; warning_calls++; }
bool mg_path_mkdirs(const char *path) { (void)path; mkdir_calls++; return mkdir_ok; }
bool mg_path_stat(const char *path, mg_stat *st, int *err)
{
    (void)path; (void)st; (void)err;
    stat_calls++;
    return flag_present;
}
size_t mg_strlcpy(char *dst, const char *src, size_t cap)
{
    size_t n = strlen(src);
    if (cap) {
        size_t copied = n < cap - 1 ? n : cap - 1;
        memcpy(dst, src, copied);
        dst[copied] = 0;
    }
    return n;
}

int main(void)
{
    strcpy(g_data_dir, "first");
    assert(!mg_flag(NULL) && warning_calls == 1 && !stat_calls);
    assert(!mg_flag_kept(NULL) && warning_calls == 2 && !stat_calls);
    assert(!mg_flag("one") && mkdir_calls == 1);
    assert(!mg_flag("one") && mkdir_calls == 2);
    mkdir_ok = true;
    assert(!mg_flag("one") && mkdir_calls == 3);
    assert(!mg_flag("one") && mkdir_calls == 3);
    flag_present = true;
    assert(mg_flag_kept("one"));
    flag_present = false;
    assert(mg_flag_kept("one"));
    fake_time += 1000000000ull;
    assert(!mg_flag_kept("one"));
    flag_present = true;
    flags_reset();
    assert(mg_flag_kept("one"));
    strcpy(g_data_dir, "second");
    flag_present = false;
    flags_reset();
    assert(!mg_flag_kept("one") && mkdir_calls == 5);
    return 0;
}
