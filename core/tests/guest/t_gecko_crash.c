#include <stdint.h>

const char *gMozCrashReason;
static volatile uintptr_t fault_address;

int t_gecko_crash(void *env, void *receiver)
{
    (void)env;
    (void)receiver;
    *(volatile unsigned *)fault_address = 1;
    return 0;
}
