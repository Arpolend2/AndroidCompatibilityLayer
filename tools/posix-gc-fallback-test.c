#include "../core/src/host/mg_host.h"
#include <stdio.h>
#include <sys/mman.h>

static int protections, failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int __real_mprotect(void *p, size_t size, int prot);
int __wrap_mprotect(void *p, size_t size, int prot)
{
    protections++;
    return __real_mprotect(p, size, prot);
}

int main(void)
{
    u8 *p = mg_mem_alloc(2 * MG_PAGE);
    u32 pages[2] = { 17, 29 };
    int before = protections;
    CHECK(p != NULL);
    if (!p) return 1;
    CHECK(mg_mem_alloc_watched(2 * MG_PAGE) == NULL);
    CHECK(mg_mem_written_pages(p, 2 * MG_PAGE, pages, 2, true) == -1);
    CHECK(mg_mem_written_pages(p, 2 * MG_PAGE, pages, 2, false) == -1);
    CHECK(protections == before && pages[0] == 17 && pages[1] == 29);
    memset(p + MG_PAGE - 16, 0x5a, 32);
    CHECK(p[MG_PAGE - 1] == 0x5a && p[MG_PAGE] == 0x5a);
    mg_mem_release(p, 2 * MG_PAGE);
    printf("POSIX GC fallback: %d failures; no protection resets or intentional faults\n", failures);
    return failures != 0;
}
