#include "mg_ld_internal.h"
#include "../host/mg_host.h"

#if MG_GUEST_LP64
#define EXE_PATH "/system/bin/app_process64"
#define INTERP_PATH "/system/bin/linker64"
#else
#define EXE_PATH "/system/bin/app_process32"
#define INTERP_PATH "/system/bin/linker"
#endif

static struct {
    i32 version;
    mg_ld_link_map *map;
    mg_addr breakpoint;
    i32 state;
    mg_addr linker_bias;
} g_debug;

typedef struct executable_image {
    ElfW(Ehdr) ehdr;
    ElfW(Phdr) phdr[4];
    ElfW(Dyn) dynamic[7];
    u32 hash[4];
    ElfW(Sym) symbol;
    char empty_name;
    char interpreter[sizeof(INTERP_PATH)];
    u32 entry_marker;
} executable_image;

static mg_lock g_debug_lock = MG_LOCK_INIT;
static executable_image *g_exe;
static mg_ld_link_map g_exe_link, *g_tail;
static bool g_tried;

/* The image is read-only metadata; its entry is an address marker, not executable code. */
static void make_executable(void)
{
    executable_image *e;
    if (g_tried) return;
    g_tried = true;
    e = (executable_image *)mg_mem_alloc(MG_PAGE);
    if (!e) return;
    memcpy(e->ehdr.e_ident, "\177ELF", 4);
    e->ehdr.e_ident[4] = MG_ELFCLASS;
    e->ehdr.e_ident[5] = 1;
    e->ehdr.e_ident[6] = 1;
    e->ehdr.e_type = ET_DYN;
    e->ehdr.e_machine = MG_EM;
    e->ehdr.e_version = 1;
    e->ehdr.e_entry = offsetof(executable_image, entry_marker);
    e->ehdr.e_flags = MG_ARCH_ARM32 ? 0x05000200u : 0;
    e->ehdr.e_ehsize = sizeof(e->ehdr);
    e->ehdr.e_phoff = offsetof(executable_image, phdr);
    e->ehdr.e_phentsize = sizeof(e->phdr[0]);
    e->ehdr.e_phnum = MG_COUNT(e->phdr);
    e->phdr[0].p_type = PT_PHDR;
    e->phdr[0].p_offset = e->phdr[0].p_vaddr = e->ehdr.e_phoff;
    e->phdr[0].p_filesz = e->phdr[0].p_memsz = sizeof(e->phdr);
    e->phdr[0].p_flags = PF_R;
    e->phdr[0].p_align = sizeof(mg_addr);
    e->phdr[1].p_type = PT_INTERP;
    e->phdr[1].p_offset = e->phdr[1].p_vaddr = offsetof(executable_image, interpreter);
    e->phdr[1].p_filesz = e->phdr[1].p_memsz = sizeof(e->interpreter);
    e->phdr[1].p_flags = PF_R;
    e->phdr[1].p_align = 1;
    e->phdr[2].p_type = PT_LOAD;
    e->phdr[2].p_filesz = e->phdr[2].p_memsz = MG_PAGE;
    e->phdr[2].p_flags = PF_R;
    e->phdr[2].p_align = MG_PAGE;
    e->phdr[3].p_type = PT_DYNAMIC;
    e->phdr[3].p_offset = e->phdr[3].p_vaddr = offsetof(executable_image, dynamic);
    e->phdr[3].p_filesz = e->phdr[3].p_memsz = sizeof(e->dynamic);
    e->phdr[3].p_flags = PF_R;
    e->phdr[3].p_align = sizeof(mg_addr);
    e->dynamic[0] = (ElfW(Dyn)){DT_DEBUG, (mg_addr)&g_debug};
    e->dynamic[1] = (ElfW(Dyn)){DT_HASH, offsetof(executable_image, hash)};
    e->dynamic[2] = (ElfW(Dyn)){DT_SYMTAB, offsetof(executable_image, symbol)};
    e->dynamic[3] = (ElfW(Dyn)){DT_STRTAB, offsetof(executable_image, empty_name)};
    e->dynamic[4] = (ElfW(Dyn)){DT_SYMENT, sizeof(e->symbol)};
    e->dynamic[5] = (ElfW(Dyn)){DT_STRSZ, 1};
    e->hash[0] = e->hash[1] = 1;
    memcpy(e->interpreter, INTERP_PATH, sizeof(e->interpreter));
    if (!mg_mem_protect(e, MG_PAGE, MG_PROT_R)) {
        mg_mem_release(e, MG_PAGE);
        return;
    }
    g_exe_link = (mg_ld_link_map){(mg_addr)e, EXE_PATH, e->dynamic, NULL, NULL};
    g_debug.version = 1;
    g_debug.map = g_tail = &g_exe_link;
    g_exe = e;
}

const char *mg_ld_executable_path(void) { return EXE_PATH; }

bool mg_ld_executable_info(mg_addr *bias, const void **phdr, unsigned *phnum, mg_addr *entry)
{
    executable_image *e;
    bool first;
    mg_lock_acquire(&g_debug_lock);
    first = !g_tried;
    make_executable();
    e = g_exe;
    mg_lock_release(&g_debug_lock);
    if (first) {
        if (e) mg_info("ACL linker: guest executable metadata available");
        else mg_err("ld: cannot create read-only guest executable metadata");
    }
    if (!e) return false;
    if (bias) *bias = (mg_addr)e;
    if (phdr) *phdr = e->phdr;
    if (phnum) *phnum = e->ehdr.e_phnum;
    if (entry) *entry = (mg_addr)e + e->ehdr.e_entry;
    return true;
}

void mg_ld_debug_publish(mg_lib *lib)
{
    mg_ld_link_map *node = &lib->debug_link;
    if (!mg_ld_executable_info(NULL, NULL, NULL, NULL)) return;
    mg_lock_acquire(&g_debug_lock);
    *node = (mg_ld_link_map){(mg_addr)lib->base, lib->guest_path, lib->dyn, NULL, g_tail};
    mg_atomic_fence();
    g_tail->next = node;
    g_tail = node;
    mg_lock_release(&g_debug_lock);
}
