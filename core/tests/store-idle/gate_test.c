#include "../../include/megler.h"
#include "../../src/drivers/mg_store_idle.h"
#include "../../src/host/mg_host.h"
#include <assert.h>
#include <stdint.h>

i64 mg_atomic_cas64(volatile i64 *p, i64 expected, i64 value)
{
    return __sync_val_compare_and_swap(p, expected, value);
}

void mg_log(int level, const char *format, ...)
{
    (void)level;
    (void)format;
}

int main(void)
{
    assert(!mg_store_notification_tracking_enabled());
    megler_store_enable_notification_tracking();
    assert(mg_store_notification_tracking_enabled());
    uint64_t before = megler_store_idle_snapshot();
    assert(before != UINT64_MAX);
    assert(mg_store_activity_enter());
    assert(mg_store_activity_enter());
    assert(megler_store_idle_snapshot() == UINT64_MAX);
    assert(!megler_store_idle_commit(before));
    mg_store_activity_leave();
    assert(megler_store_idle_snapshot() == UINT64_MAX);
    mg_store_activity_leave();
    assert(!megler_store_idle_commit(before));
    uint64_t after = megler_store_idle_snapshot();
    assert(after != UINT64_MAX && after != before);
    assert(megler_store_idle_commit(after));
    assert(!mg_store_activity_enter());
    assert(megler_store_idle_snapshot() == UINT64_MAX);
    return 0;
}
