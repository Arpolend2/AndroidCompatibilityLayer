typedef unsigned long long u64;

extern u64 megler_probe_host_add(u64 left, u64 right);

static volatile u64 counter;
static volatile u64 *volatile location = &counter;

__attribute__((constructor)) static void initialise(void)
{
    *location = 19;
}

__attribute__((visibility("default"))) u64 megler_probe_guest(u64 input)
{
    *location = megler_probe_host_add(*location, input);
    return *location + 1;
}
