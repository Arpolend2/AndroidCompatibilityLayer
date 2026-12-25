#include "mg_store_idle.h"
#include "../../include/megler.h"
#include "../mg_base.h"
#include "../host/mg_host.h"

enum { STORE_ACTIVITY_COUNT_BITS = 20 };
#define STORE_ACTIVITY_COUNT_MASK ((1LL << STORE_ACTIVITY_COUNT_BITS) - 1)
#define STORE_ACTIVITY_CLOSED (1LL << 62)
#define STORE_ACTIVITY_INVALID UINT64_MAX
static volatile i64 store_activity;
static volatile i64 notification_tracking;

void megler_store_enable_notification_tracking(void)
{
    mg_atomic_cas64(&notification_tracking, 0, 1);
}

bool mg_store_notification_tracking_enabled(void)
{
    return mg_atomic_cas64(&notification_tracking, 0, 0) != 0;
}

bool mg_store_activity_enter(void)
{
    i64 old;
    do {
        old = mg_atomic_cas64(&store_activity, 0, 0);
        if ((old & STORE_ACTIVITY_CLOSED) || (old & STORE_ACTIVITY_COUNT_MASK) == STORE_ACTIVITY_COUNT_MASK)
            return false;
    } while (mg_atomic_cas64(&store_activity, old, old + 1) != old);
    return true;
}

void mg_store_activity_leave(void)
{
    i64 old;
    do {
        old = mg_atomic_cas64(&store_activity, 0, 0);
        if (!(old & STORE_ACTIVITY_COUNT_MASK)) {
            mg_info("java: unmatched store activity completion");
            return;
        }
    } while (mg_atomic_cas64(&store_activity, old,
                              ((old + (1LL << STORE_ACTIVITY_COUNT_BITS)) & (STORE_ACTIVITY_CLOSED - 1)) - 1) != old);
}

uint64_t megler_store_idle_snapshot(void)
{
    i64 value = mg_atomic_cas64(&store_activity, 0, 0);
    return (value & (STORE_ACTIVITY_CLOSED | STORE_ACTIVITY_COUNT_MASK)) ? STORE_ACTIVITY_INVALID : (uint64_t)value;
}

bool megler_store_idle_commit(uint64_t snapshot)
{
    if (snapshot == STORE_ACTIVITY_INVALID || (snapshot & (STORE_ACTIVITY_CLOSED | STORE_ACTIVITY_COUNT_MASK)))
        return false;
    return mg_atomic_cas64(&store_activity, (i64)snapshot, (i64)snapshot | STORE_ACTIVITY_CLOSED) == (i64)snapshot;
}
