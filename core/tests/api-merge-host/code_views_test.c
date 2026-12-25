#include "../../src/host/mg_host.h"
#include "../../src/ld/mg_ld_internal.h"
#include "../../src/mg_core.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <sys/mman.h>

static bool deny_rx;
static int rx_attempts;

void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
bool mg_flag(const char *name) { (void)name; return false; }

int __real_mprotect(void *p, size_t size, int prot);
int __wrap_mprotect(void *p, size_t size, int prot)
{
    if (prot == (PROT_READ | PROT_EXEC)) {
        rx_attempts++;
        if (deny_rx) {
            errno = EACCES;
            return -1;
        }
    }
    return __real_mprotect(p, size, prot);
}

int main(int argc, char **argv)
{
    mg_lib lib = {0};
    lib_source src = { .path = "base.apk", .keyed = true, .refill = true };
    (void)argv;
    deny_rx = argc > 1;
    assert(mg_ld_text_wanted(&lib, &src) == !deny_rx);
    src.keyed = false;
    assert(mg_ld_text_wanted(&lib, &src) == !deny_rx);
    assert(rx_attempts == 1);
    assert(mg_views_kb() == 0);
    puts(deny_rx ? "Denied RX: private library copies" : "Allowed RX: shared library views");
    return 0;
}
