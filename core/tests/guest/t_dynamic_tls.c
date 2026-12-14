#include <stdint.h>

static __thread volatile unsigned char initial = 42;
static __thread volatile unsigned char work[20000] __attribute__((aligned(32)));

int t_dynamic_tls(unsigned char write)
{
    int previous = initial + work[sizeof(work) - 1];
    if (((uintptr_t)work & 31) != 0 || work[0] != 0) return -1;
    if (write) work[sizeof(work) - 1] = write;
    return previous;
}
