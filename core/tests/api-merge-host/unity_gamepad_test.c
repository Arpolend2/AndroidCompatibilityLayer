#include <assert.h>

#include "../../src/drivers/mg_unity.c"

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
u64 mg_time_monotonic_ns(void) { return 1000000; }
bool mg_run_gamepad_axes_now(int id, float *axes)
{
    int i;
    if (id == MEGLER_DEVICE_ID_GAMEPADS + 2) return false;
    for (i = 0; i < MEGLER_GAMEPAD_AXES; i++) axes[i] = (float)(id + i);
    return true;
}

int main(void)
{
    const int first = MEGLER_DEVICE_ID_GAMEPADS, second = first + 1;
    mg_jobj object = {0};
    mg_jcall call = {0};
    un_device_axes(first);
    un_device_axes(first);
    assert(IN.count == 1);
    un_device_axes(second);
    assert(IN.count == 2);
    un_device_axes(second + 1);
    assert(IN.count == 2);
    assert(IN.queue[0].device_id == first && IN.queue[0].axes[0] == first);
    assert(IN.queue[1].device_id == second && IN.queue[1].axes[0] == second);
    object.native = &IN.queue[1];
    call.self = &object;
    ev_device(&call);
    assert(call.ret.i == second);
    ev_source(&call);
    assert(call.ret.i == 0x1000010);
    un_device_key(first, 96, true, 0);
    assert(IN.count == 3 && IN.queue[2].is_key && IN.queue[2].device_id == first);
    object.native = &IN.queue[2];
    ev_device(&call);
    assert(call.ret.i == first);
    ev_source(&call);
    assert(call.ret.i == 0x401);
    un_key(4, true);
    object.native = &IN.queue[3];
    ev_device(&call);
    assert(call.ret.i == -1);
    return 0;
}
