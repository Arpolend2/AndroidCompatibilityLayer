#include "../../src/mg_core.c"
#include <assert.h>
#include <sys/mman.h>
#include <unistd.h>

static int observed_signal;
static int trap_checks;

bool mg_mmap_app_trap(mg_addr pc)
{
    ++trap_checks;
    return *(const u8 *)pc == 0x0f || *(const u8 *)pc == 0xfb;
}

bool mg_signal_fault(int sig, mg_fault *fault)
{
    (void)fault;
    observed_signal = sig;
    return true;
}

int main(void)
{
    mg_addr regs[MG_REG_COUNT] = {0};
    u8 ud2[] = {0x0f, 0x0b};
    u8 sti[] = {0xfb};
    mg_fault fault = {0};
    size_t page_size = (size_t)sysconf(_SC_PAGESIZE);
    void *unreadable = mmap(NULL, page_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(unreadable != MAP_FAILED);

    fault.regs = regs;
    fault.kind = MG_FAULT_ACCESS;
    fault.exec = true;
    assert(!app_trap_fault(&fault, (mg_addr)unreadable));
    assert(trap_checks == 0);

    fault.kind = MG_FAULT_ILLEGAL;
    fault.exec = false;
    assert(app_trap_fault(&fault, (mg_addr)ud2));
    assert(observed_signal == 4);

    fault.kind = MG_FAULT_ACCESS;
    assert(app_trap_fault(&fault, (mg_addr)sti));
#if MG_ARCH_X86 || MG_ARCH_X86_64
    assert(observed_signal == 11);
#else
    assert(observed_signal == 4);
#endif
    assert(munmap(unreadable, page_size) == 0);
    puts("App trap fault checks passed");
    return 0;
}
