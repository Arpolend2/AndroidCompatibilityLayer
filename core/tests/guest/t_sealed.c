/*
 * A library that unpacks its own code as it runs, as a protection's loader does (x86/mg_patch_x86.c, "Code a library
 * unpacks as it runs"; Clash of Clans' libsupercell_clashofclans.so): two pages of its .text enciphered in the file -- each
 * byte XORed with a keystream, bits 16-23 of an LCG's word -- and deciphered in place by t_sealed_open, between an
 * mprotect that makes them writable and one that makes them executable again, as that loader's init function does.
 *
 * What they hold deciphered: three functions as compiled code has them, a read of bionic's stack guard through the
 * segment (x86_64's `mov %fs:0x28, %rax`, x86's `mov %gs:0x14, %eax`), one of the thread pointer itself (%fs:0, %gs:0)
 * and getpid by number (x86_64's syscall, x86's int 0x80). And what they hold enciphered, at three places: bytes a walk
 * at load would take for a system call and two reads of the slots (decoys), which must be left as the file has them.
 *
 * And a read of the stack guard in code written into anonymous memory of the library's own (t_sealed_written), which no
 * walk sees: on Windows x64 it faults at the slot's offset and is done there, its bytes left (mg_patch_tp_fault). (x86's under WOW64
 * reads what is at its %gs, which has a base of its own there, without a fault: the tests call it on x64 alone.)
 *
 * Built for x86_64 and x86 alone (tools/build-guest.sh), without a stack protector: its own C code reads no slot.
 */
#include "t_abi.h"

extern int mprotect(void *addr, size_t len, int prot);
extern void *mmap(void *addr, size_t len, int prot, int flags, int fd, long off);
extern int munmap(void *addr, size_t len);
extern int getpid(void);

#define T_PAGE 4096
#define T_SEALED (2 * T_PAGE)

/* Where things are in the two pages (by offset), as the macros below lay them out. */
enum { AT_GUARD = 0, AT_SELF = 16, AT_PID = 32, AT_DECOY_SYSCALL = 1024, AT_DECOY_GUARD = 2048, AT_DECOY_SELF = 5000 };

/*
 * T_ENC b: the next keystream byte XORed with b, the plain byte there; T_RAW b: b itself as the enciphered byte (a decoy),
 * the keystream moved on as well.
 */
__asm__(".set t_seed, 1\n"
        ".macro T_ENC b\n"
        "  .set t_seed, (t_seed * 1103515245 + 12345) & 0xffffffff\n"
        "  .byte (((t_seed >> 16) & 0xff) ^ (\\b))\n"
        ".endm\n"
        ".macro T_RAW b\n"
        "  .set t_seed, (t_seed * 1103515245 + 12345) & 0xffffffff\n"
        "  .byte (\\b)\n"
        ".endm\n"
        ".macro T_ZEROS n\n"
        "  .rept \\n\n"
        "  T_ENC 0\n"
        "  .endr\n"
        ".endm\n"
        ".section .text.t_sealed, \"ax\", @progbits\n"
        ".p2align 12\n"
        ".globl t_sealed_pages\n"
        "t_sealed_pages:\n"
#if defined(__x86_64__)
        /* AT_GUARD: mov %fs:0x28, %rax; ret */
        "T_ENC 0x64\n T_ENC 0x48\n T_ENC 0x8b\n T_ENC 0x04\n T_ENC 0x25\n T_ENC 0x28\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0xc3\n"
        "T_ZEROS 6\n"
        /* AT_SELF: mov %fs:0, %rax; ret */
        "T_ENC 0x64\n T_ENC 0x48\n T_ENC 0x8b\n T_ENC 0x04\n T_ENC 0x25\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0xc3\n"
        "T_ZEROS 6\n"
        /* AT_PID: mov $39, %eax; syscall; ret */
        "T_ENC 0xb8\n T_ENC 39\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0x0f\n T_ENC 0x05\n T_ENC 0xc3\n"
        "T_ZEROS 984\n"
#else
        /* AT_GUARD: mov %gs:0x14, %eax; ret; nop -- an even length, so that the zeros after it are add %al, (%eax) each and
           the walk takes the next function's first byte as one (an odd zero took it as a ModRM's: `add %ah, -0x5f(%ebp)`) */
        "T_ENC 0x65\n T_ENC 0xa1\n T_ENC 0x14\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0xc3\n T_ENC 0x90\n"
        "T_ZEROS 8\n"
        /* AT_SELF: mov %gs:0, %eax; ret; nop */
        "T_ENC 0x65\n T_ENC 0xa1\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0xc3\n T_ENC 0x90\n"
        "T_ZEROS 8\n"
        /* AT_PID: mov $20, %eax; int $0x80; ret */
        "T_ENC 0xb8\n T_ENC 20\n T_ENC 0\n T_ENC 0\n T_ENC 0\n T_ENC 0xcd\n T_ENC 0x80\n T_ENC 0xc3\n"
        "T_ZEROS 984\n"
#endif
        /* AT_DECOY_SYSCALL (1024): syscall */
        "T_RAW 0x0f\n T_RAW 0x05\n"
        "T_ZEROS 1022\n"
#if defined(__x86_64__)
        /* AT_DECOY_GUARD (2048): mov %fs:0x28, %rax */
        "T_RAW 0x64\n T_RAW 0x48\n T_RAW 0x8b\n T_RAW 0x04\n T_RAW 0x25\n T_RAW 0x28\n T_RAW 0\n T_RAW 0\n T_RAW 0\n"
        "T_ZEROS 2943\n"
        /* AT_DECOY_SELF (5000): mov %fs:0, %rax */
        "T_RAW 0x64\n T_RAW 0x48\n T_RAW 0x8b\n T_RAW 0x04\n T_RAW 0x25\n T_RAW 0\n T_RAW 0\n T_RAW 0\n T_RAW 0\n"
        "T_ZEROS 3183\n"
#else
        /* AT_DECOY_GUARD (2048): mov %gs:0x14, %eax */
        "T_RAW 0x65\n T_RAW 0xa1\n T_RAW 0x14\n T_RAW 0\n T_RAW 0\n T_RAW 0\n"
        "T_ZEROS 2946\n"
        /* AT_DECOY_SELF (5000): mov %gs:0, %eax */
        "T_RAW 0x65\n T_RAW 0xa1\n T_RAW 0\n T_RAW 0\n T_RAW 0\n T_RAW 0\n"
        "T_ZEROS 3186\n"
#endif
        ".globl t_sealed_end\n"
        "t_sealed_end:\n"
        ".text\n");

extern unsigned char t_sealed_pages[], t_sealed_end[];

/* The plain bytes of the decoys, as the file has them. */
#if defined(__x86_64__)
static const unsigned char decoy_guard[] = { 0x64, 0x48, 0x8b, 0x04, 0x25, 0x28, 0, 0, 0 };
static const unsigned char decoy_self[] = { 0x64, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0, 0 };
/* The stack guard's read as code written at run time has it, and a return. */
static const unsigned char written_guard[] = { 0x64, 0x48, 0x8b, 0x04, 0x25, 0x28, 0, 0, 0, 0xc3 };
#else
static const unsigned char decoy_guard[] = { 0x65, 0xa1, 0x14, 0, 0, 0 };
static const unsigned char decoy_self[] = { 0x65, 0xa1, 0, 0, 0, 0 };
static const unsigned char written_guard[] = { 0x65, 0xa1, 0x14, 0, 0, 0, 0xc3 };
#endif

static unsigned keystream_next(unsigned *seed)
{
    *seed = *seed * 1103515245u + 12345u;
    return (*seed >> 16) & 0xff;
}

static int same(const unsigned char *a, const unsigned char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (a[i] != b[i]) return 0;
    return 1;
}

/* The pages as they are: 0 when the decoys are as the file has them and they are two whole pages of the image, else what differs. */
int t_sealed_intact(void)
{
    if (t_sealed_end - t_sealed_pages != T_SEALED || ((unsigned long)t_sealed_pages & (T_PAGE - 1))) return 1;
    if (t_sealed_pages[AT_DECOY_SYSCALL] != 0x0f || t_sealed_pages[AT_DECOY_SYSCALL + 1] != 0x05) return 2;
    if (!same(t_sealed_pages + AT_DECOY_GUARD, decoy_guard, sizeof(decoy_guard))) return 3;
    if (!same(t_sealed_pages + AT_DECOY_SELF, decoy_self, sizeof(decoy_self))) return 4;
    return 0;
}

/* Deciphered in place, as the loader's init function does it: 0, or the step that failed. */
int t_sealed_open(void)
{
    unsigned seed = 1;
    size_t i;
    if (mprotect(t_sealed_pages, T_SEALED, 1 | 2)) return 1;              /* PROT_READ | PROT_WRITE */
    for (i = 0; i < T_SEALED; i++) {
        unsigned k = keystream_next(&seed);
        if (i >= AT_DECOY_SYSCALL && i < AT_DECOY_SYSCALL + 2) continue;   /* (decoys stay as they are: never run) */
        if (i >= AT_DECOY_GUARD && i < AT_DECOY_GUARD + sizeof(decoy_guard)) continue;
        if (i >= AT_DECOY_SELF && i < AT_DECOY_SELF + sizeof(decoy_self)) continue;
        t_sealed_pages[i] ^= (unsigned char)k;
    }
    /* (The decoys, deciphered, would be noise among the zeros; made the zeros they stand among, so that nothing reads as a site.) */
    t_sealed_pages[AT_DECOY_SYSCALL] = t_sealed_pages[AT_DECOY_SYSCALL + 1] = 0;
    for (i = 0; i < sizeof(decoy_guard); i++) t_sealed_pages[AT_DECOY_GUARD + i] = 0;
    for (i = 0; i < sizeof(decoy_self); i++) t_sealed_pages[AT_DECOY_SELF + i] = 0;
    if (mprotect(t_sealed_pages, T_SEALED, 1 | 4)) return 2;              /* PROT_READ | PROT_EXEC */
    return 0;
}

/* The deciphered functions, called: the stack guard, the thread pointer and getpid as they give them. */
long t_sealed_guard(void) { return ((long (*)(void))(void *)(t_sealed_pages + AT_GUARD))(); }
void *t_sealed_self(void) { return ((void *(*)(void))(void *)(t_sealed_pages + AT_SELF))(); }
int t_sealed_pid(void) { return (int)((long (*)(void))(void *)(t_sealed_pages + AT_PID))(); }
int t_sealed_libc_pid(void) { return getpid(); }
/* The first bytes of a deciphered function, as they are now: what the walk rewrote there. */
unsigned t_sealed_byte(int at) { return t_sealed_pages[at]; }

/*
 * The stack guard's read written into an anonymous page of the library's own and made executable, then called twice:
 * what each call gave in out[0] and out[1], the instruction's first byte after them in out[2]. 0, or the step that failed.
 */
int t_sealed_written(long out[3])
{
    unsigned char *page = (unsigned char *)mmap(0, T_PAGE, 1 | 2, 0x02 | 0x20, -1, 0);   /* MAP_PRIVATE | MAP_ANONYMOUS */
    size_t i;
    if (page == (unsigned char *)-1L) return 1;
    for (i = 0; i < sizeof(written_guard); i++) page[i] = written_guard[i];
    if (mprotect(page, T_PAGE, 1 | 4)) return 2;
    out[0] = ((long (*)(void))(void *)page)();
    out[1] = ((long (*)(void))(void *)page)();
    out[2] = page[0];
    munmap(page, T_PAGE);
    return 0;
}
