#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/drivers/mg_java_bluetooth.c"

static int soon_state;
static int radio_state;
static int state_calls;
static bool power_argument;
static bool power_result;
static mg_jobj string_object;
static char string_value[128];

int mg_bluetooth_state_soon(void) { return soon_state; }

int mg_bluetooth_state(char *name, size_t size)
{
    state_calls++;
    snprintf(name, size, "%s", "Test Radio");
    return radio_state;
}

bool mg_bluetooth_power(bool on)
{
    power_argument = on;
    return power_result;
}

mg_jobj *mg_dvm_new_string(const char *text)
{
    snprintf(string_value, sizeof(string_value), "%s", text);
    return &string_object;
}

int main(void)
{
    mg_jcall call = {0};
    mg_jvalue arg = {0};
    call.args = &arg;

    soon_state = -1;
    Bt_state(&call);
    assert(call.ret.i == -1);
    Bt_name(&call);
    assert(call.ret.l == NULL && state_calls == 0);

    soon_state = MEGLER_BT_RADIO_ON;
    radio_state = MEGLER_BT_RADIO_UNKNOWN;
    Bt_name(&call);
    assert(call.ret.l == NULL && state_calls == 1);

    radio_state = MEGLER_BT_RADIO_ON;
    Bt_state(&call);
    assert(call.ret.i == MEGLER_BT_RADIO_ON);
    Bt_name(&call);
    assert(call.ret.l == &string_object && !strcmp(string_value, "Test Radio"));

    power_result = true;
    arg.z = 1;
    Bt_power(&call);
    assert(power_argument && call.ret.z);
    power_result = false;
    arg.z = 0;
    Bt_power(&call);
    assert(!power_argument && !call.ret.z);

    puts("Bluetooth JNI host checks passed");
    return 0;
}
