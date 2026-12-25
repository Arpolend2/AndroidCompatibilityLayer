#include "../../src/host/mg_host.h"
#include "../../src/mg_core.h"
#include <assert.h>
#include <string.h>

#include "../../src/mg_api.c"

static u64 physical, limit;
static const char *memory_flag;

u64 mg_mem_physical(void) { return physical; }
u64 mg_mem_limit(void) { return limit; }
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST); }
void mg_sleep_ns(u64 ns) { (void)ns; assert(0); }
void mg_log(int level, const char *format, ...) { (void)level; (void)format; }
bool mg_path_list(const char *path, mg_dir_cb callback, void *user, int *err)
{
    char name[64];
    (void)path;
    (void)err;
    if (memory_flag) {
        snprintf(name, sizeof(name), "memory-%s", memory_flag);
        callback(name, false, user);
    }
    return true;
}

int main(int argc, char **argv)
{
    if (argc > 1) memory_flag = argv[1];
    g_data_dir[0] = 'x';
    if (memory_flag && strcmp(memory_flag, "2048") == 0) {
        assert(mg_mem_told() == (2048ull << 20));
        physical = 8;
        limit = 4;
        assert(mg_mem_told() == (2048ull << 20));
    } else {
        assert(mg_mem_told() == 0);
        physical = 4096;
        assert(mg_mem_told() == 4096);
        limit = 1024;
        assert(mg_mem_told() == 1024);
        limit = 8192;
        assert(mg_mem_told() == 4096);
        physical = 0;
        assert(mg_mem_told() == 8192);
    }
    return 0;
}
