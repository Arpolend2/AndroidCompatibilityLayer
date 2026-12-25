/*
 * A library whose code and read-only data are many pages (ld/mg_ld_text.c): copies of it in two scopes share them, and
 * its pages are filled as they are touched. What core/tests/mg_tests.c (test_shared_text) checks with it:
 *
 *   tx_walk          a call through 96 functions, each on a page of its own (and so in granules of their own on Windows,
 *                    64 KB), each calling the next: what it comes to says every one ran, in order
 *   tx_table_sum     128 KB of read-only data summed, read on pages nothing has touched yet
 *   tx_tp            the thread pointer as compiled code reads it, on a page of its own far into the code: patched (a
 *                    branch to the island and back on 32-bit ARM and Linux's ARM64, the TEB's slot in place on Windows'
 *                    ARM64, the host's segment on the x86s), in a copy whose code is another copy's
 *   tx_svc           0 when a system call by number of the library's own (getpid, by svc or syscall) gives what libc's
 *                    getpid gives: led out to the core through the island, or a trap the fault handler answers
 *   tx_ctr           ARM64: CTR_EL0 as code reads it, made a constant's by the patch (MG_ARM64_CTR_EL0); 0 elsewhere
 *   tx_strlen        a call through the PLT (32-bit ARM: an entry rewritten, which holds an address of the copy's own)
 */
#include "t_abi.h"

size_t strlen(const char *s);
int getpid(void);

#define PAGE_FN __attribute__((noinline, aligned(4096)))

/* 128 KB of read-only data, of a pattern the test sums. */
#define V4(b) (b), (b) + 1u, (b) + 2u, (b) + 3u
#define V16(b) V4(b), V4((b) + 4u), V4((b) + 8u), V4((b) + 12u)
#define V64(b) V16(b), V16((b) + 16u), V16((b) + 32u), V16((b) + 48u)
#define V256(b) V64(b), V64((b) + 64u), V64((b) + 128u), V64((b) + 192u)
#define V1K(b) V256(b), V256((b) + 256u), V256((b) + 512u), V256((b) + 768u)
#define V4K(b) V1K(b), V1K((b) + 1024u), V1K((b) + 2048u), V1K((b) + 3072u)
#define V16K(b) V4K(b), V4K((b) + 4096u), V4K((b) + 8192u), V4K((b) + 12288u)
const unsigned tx_table[32768] = { V16K(7u), V16K(16391u) };

unsigned tx_table_sum(void)
{
    const volatile unsigned *t = tx_table;
    unsigned s = 0, i;
    for (i = 0; i < 32768; i++) s += t[i] * (i & 7u);
    return s;
}

/* The chain: tx_0 calls tx_1, ... tx_95 returns. Each adds its number times the depth's parity to what it gets back. */
#define DECL(n) int tx_##n(int x);
#define DECL8(a) DECL(a##0) DECL(a##1) DECL(a##2) DECL(a##3) DECL(a##4) DECL(a##5) DECL(a##6) DECL(a##7)
DECL8(0) DECL8(1) DECL8(2) DECL8(3) DECL8(4) DECL8(5) DECL8(6) DECL8(7) DECL8(8) DECL8(9) DECL8(10) DECL8(11)

#define FN(n, next) PAGE_FN int tx_##n(int x) { volatile int v = x; return (int)((unsigned)next(v + 1) * 3u + n); }
#define FN8(a, b) FN(a##0, tx_##a##1) FN(a##1, tx_##a##2) FN(a##2, tx_##a##3) FN(a##3, tx_##a##4) FN(a##4, tx_##a##5) \
                  FN(a##5, tx_##a##6) FN(a##6, tx_##a##7) FN(a##7, tx_##b##0)
FN8(0, 1) FN8(1, 2) FN8(2, 3) FN8(3, 4) FN8(4, 5) FN8(5, 6) FN8(6, 7) FN8(7, 8) FN8(8, 9) FN8(9, 10) FN8(10, 11)
FN(110, tx_111) FN(111, tx_112) FN(112, tx_113) FN(113, tx_114) FN(114, tx_115) FN(115, tx_116) FN(116, tx_117)
PAGE_FN int tx_117(int x) { return x; }

/* (Octal-looking names aside: tx_00 .. tx_07, tx_10 .. tx_117, 96 functions, a page each.) */
int tx_walk(int x) { return tx_00(x); }

/* The thread pointer as compiled code reads it, on a page of its own. */
PAGE_FN void *tx_tp(void)
{
    void *tp;
#if defined(__arm__)
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
#elif defined(__aarch64__)
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
#elif defined(__x86_64__)
    __asm__ volatile("mov %%fs:0, %0" : "=r"(tp));
#else
    __asm__ volatile("mov %%gs:0, %0" : "=r"(tp));
#endif
    return tp;
}

/*
 * The same read across a page's end: its first half the last two bytes of one page, the rest on the next (Thumb-2's
 * 32-bit mrc; x86's 9-byte mov, after one-byte nops, which x86's patcher walks as the code they are). The patch is made over the two at once (a branch to the island, the segment's prefix
 * and slot in place); each page, filled as it is touched, gets its half. ARM64's instructions never straddle: tx_tp.
 */
#if defined(__arm__)
__attribute__((naked, aligned(4096))) void *tx_tp_straddle(void)
{
    __asm__ volatile("b.w 1f\n.space 4090\n1: mrc p15, 0, r0, c13, c0, 3\nbx lr\n");
}
#elif defined(__x86_64__)
__attribute__((naked, aligned(4096))) void *tx_tp_straddle(void)
{
    __asm__ volatile("jmp 1f\n.space 4087, 0x90\n1: mov %fs:0, %rax\nret\n");
}
#elif defined(__i386__)
__attribute__((naked, aligned(4096))) void *tx_tp_straddle(void)
{
    __asm__ volatile("jmp 1f\n.space 4087, 0x90\n1: mov %gs:0, %eax\nret\n");
}
#else
void *tx_tp_straddle(void) { return tx_tp(); }
#endif

/* getpid by a system call of the library's own, on a page of its own. */
#if defined(__arm__)
__attribute__((naked, aligned(4096))) int tx_getpid_svc(void)
{
    __asm__ volatile("push {r7}\nmovw r7, #20\nsvc 0\npop {r7}\nbx lr\n");
}
#elif defined(__aarch64__)
__attribute__((naked, aligned(4096))) long tx_getpid_svc(void)
{
    __asm__ volatile("mov x8, #172\nsvc #0\nret\n");
}
#elif defined(__x86_64__)
__attribute__((naked, aligned(4096))) long tx_getpid_svc(void)
{
    __asm__ volatile("mov $39, %eax\nsyscall\nret\n");
}
#endif

int tx_svc(void)
{
#if defined(__arm__) || defined(__aarch64__) || defined(__x86_64__)
    long a = (long)tx_getpid_svc(), b = getpid();
    return a == b ? 0 : 1;
#else
    return 0;
#endif
}

/* CTR_EL0 as code reads it, on a page of its own. */
PAGE_FN unsigned long tx_ctr(void)
{
#if defined(__aarch64__)
    unsigned long v;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(v));
    return v;
#else
    return 0;
#endif
}

/* A call through the PLT. */
int tx_strlen(const char *s) { return (int)strlen(s) + 1; }
