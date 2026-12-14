#include <assert.h>
#include <signal.h>
#include <sys/mman.h>

#include "../../../src/host/mg_host.h"
#include "../../../src/ld/mg_ld_internal.h"

extern const u8 thumb_begin[], thumb_end[], arm_begin[], arm_end[];
static mg_lib fixture;
static volatile sig_atomic_t traps;
static int island_requests;

mg_lib *mg_ld_lib_of(const void *address)
{
    mg_addr offset = (mg_addr)address - (mg_addr)fixture.base;
    return offset < fixture.map_size ? &fixture : NULL;
}

bool __wrap_mg_guest_tp_where(u32 *opc2, u32 *offset)
{
    *opc2 = 3;
    *offset = 0;
    return true;
}

u8 *mg_island_alloc(mg_lib *lib, mg_addr near_addr, size_t size, size_t reach)
{
    assert(lib == &fixture && near_addr && size && reach);
    ++island_requests;
    return NULL;
}

void *mg_alloc(size_t size) { void *p = calloc(1, size); assert(p); return p; }
bool mg_ld_exports_function(const mg_lib *lib, const char *name) { (void)lib; (void)name; return false; }
bool mg_flag(const char *name) { (void)name; return false; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void *mg_stub(int which) { (void)which; abort(); }
void mg_tls_syscall_stacks(void) { abort(); }
void mg_gthreads_arm_breakpoints(void) { abort(); }

static MG_HOSTCB bool handle(mg_fault *fault)
{
    int reg;
    mg_addr target;
    if (fault->kind != MG_FAULT_ILLEGAL || !fault->regs ||
        !mg_patch_tp_trap_target(MG_CODE_ADDR(fault->regs[MG_REG_PC]), fault->cpsr, &reg, &target))
        return false;
    fault->regs[reg] = 123;
    ++traps;
    mg_fault_resume_at(fault, target);
    return true;
}

int main(void)
{
    typedef int (*guest_fn)(int);
    size_t thumb_size = (mg_addr)thumb_end - (mg_addr)thumb_begin;
    size_t arm_size = (mg_addr)arm_end - (mg_addr)arm_begin;
    size_t page = 4096;
    u8 *memory = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    const mg_svc_site *thumb_site;
    mg_addr target, pc;
    u32 cpsr = 0x20;
    int reg;
    assert(memory != MAP_FAILED);
    fixture.name = "tp-test.so";
    fixture.map = fixture.base = memory;
    fixture.map_size = page;
    memcpy(memory, thumb_begin, thumb_size);
    memcpy(memory + 64, arm_begin, arm_size);
    mg_patch_segment(&fixture, memory, thumb_size);
    thumb_site = fixture.svc_sites;
    mg_patch_segment(&fixture, memory + 64, arm_size);
    assert(island_requests == 2 && fixture.stats.tp_trapped == 2 && fixture.stats.tp_reads == 2);
    assert(fixture.stats.tp_reads_failed == 0 && thumb_site && (thumb_site->pc & 1));
    pc = thumb_site->pc & ~(mg_addr)1;
    assert(!mg_patch_tp_target(pc, &reg, &target));
    ((u8 *)pc)[2] ^= 1;
    assert(!mg_patch_tp_trap_target(pc, &cpsr, &reg, &target));
    ((u8 *)pc)[2] ^= 1;
    memcpy(memory + 96, (const void *)pc, 4);
    assert(!mg_patch_tp_trap_target((mg_addr)memory + 96, &cpsr, &reg, &target));
    assert(mprotect(memory, page, PROT_READ | PROT_EXEC) == 0);
    __builtin___clear_cache((char *)memory, (char *)memory + page);
    mg_fault_set_handler(handle);
    assert(((guest_fn)((mg_addr)memory | 1))(0) == 123 && traps == 1);
    assert(((guest_fn)((mg_addr)memory | 1))(1) == 9 && traps == 1);
    assert(((guest_fn)(mg_addr)(memory + 64))(0) == 123 && traps == 2);
    return 0;
}
