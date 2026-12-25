/*
 * The threads' stacks' region (mg_base.c, "the threads' stacks' region") and a stack told to the host as the calling
 * thread's (mg_host.h, mg_thread_stack_tell), which bionic/mg_pthread.c runs a guest thread on (region_main). The guest
 * threads themselves on the region's stacks are tested with the guest code (mg_tests.c, test_guest: t_stack_*).
 */
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "mg_stack_tests.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../src/mg_base.h"
#include "../src/host/mg_host.h"

static int t_checks, t_failed;
static mg_test_sink t_sink;
static void *t_sink_user;

static void say(const char *fmt, ...) MG_PRINTF(1, 2);
static void say(const char *fmt, ...)
{
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (t_sink) t_sink(line, t_sink_user);
    else {
        fputs(line, stdout);
        fputc('\n', stdout);
        fflush(stdout);
    }
}

#define CHECK(cond)                                                \
    do {                                                           \
        t_checks++;                                                \
        if (!(cond)) {                                             \
            t_failed++;                                            \
            say("  FAIL %s:%d: %s", __FILE__, __LINE__, #cond);    \
        }                                                          \
    } while (0)

#define CHECK_INT(expr, want)                                                                      \
    do {                                                                                           \
        long long got_ = (long long)(expr), want_ = (long long)(want);                             \
        t_checks++;                                                                                \
        if (got_ != want_) {                                                                       \
            t_failed++;                                                                            \
            say("  FAIL %s:%d: %s = %lld, expected %lld", __FILE__, __LINE__, #expr, got_, want_); \
        }                                                                                          \
    } while (0)

#define KB ((size_t)1 << 10)
#define MB ((size_t)1 << 20)

/* The region's stacks given back and its pieces released, waited for a little where a thread is still leaving one (its own, a guest thread's). */
static bool region_fresh(u32 mb)
{
    int i;
    for (i = 0; i < 200; i++) {
        if (mg_stack_region_for_tests(mb, true)) return true;
        mg_sleep_ns(10000000ull);
    }
    return false;
}

static mg_stack_region_info stats(void)
{
    mg_stack_region_info r;
    (void)mg_stack_region_stats(&r);
    return r;
}

/*
 * In a region of 32 MB at most (two pieces): a stack of 1 MB at the top of the first piece, laid out as a thread's stack
 * for Android code (its lowest page reserved, the next the page that ends it, the rest committed, where the host says);
 * stacks of 832 and 640 KB below it; the 832 KB one given back and asked for again, had again in its place (the smallest
 * run that holds it, not the larger one below), its memory zero; one of 9 MB never in the region; the first piece filled
 * with stacks of 1 MB, the next of them in a second piece at its top, that one filled, then one more going past (the
 * region at its most), while one of 512 KB still finds the rest of the first. All given back: nothing in use, the most
 * there was said, and of the two pieces left empty one released.
 */
static void test_region_pieces(void)
{
    mg_stack_region_info r;
    u8 *a_lo = NULL, *a_hi = NULL, *b_lo = NULL, *b_hi = NULL, *c_lo = NULL, *c_hi = NULL, *d_lo = NULL, *d_hi = NULL;
    void *lo[40], *hi[40], *x, *y, *s_lo = NULL, *s_hi = NULL;
    u64 most = 0;
    int n = 0, i, in_second = 0, past_before;
    bool committed = false, zero = true;
    int prot = -1;
    say("the threads' stacks' region: stacks best fit in pieces of 16 MB, reused by size, the region grown to its most");
    CHECK(mg_stack_region_take(MB, (void **)&a_lo, (void **)&a_hi));
    r = stats();
    CHECK_INT(r.pieces, 1);
    CHECK_INT(r.stacks, 1);
    CHECK_INT((u32)(r.used >> 10), 1024);
    CHECK_INT((u32)r.size_mb, 32);
    CHECK(a_lo && a_hi == a_lo + MB);
    /* (At the top of its piece: the piece's last byte is the stack's, the byte after it no piece's.) */
    CHECK(a_hi && mg_stack_region_has(a_hi - 1) && !mg_stack_region_has(a_hi) && mg_stack_region_has(a_lo - 1));
    /* (Its pages as the host says them, where it does: Windows.) */
    if (a_lo && mg_mem_page_state(a_lo, &committed, &prot)) {
        CHECK(!committed);
        CHECK(mg_mem_page_state(a_lo + MG_PAGE, &committed, &prot) && committed);
        CHECK(mg_mem_page_state(a_lo + 2 * MG_PAGE, &committed, &prot) && committed && prot == MG_PROT_RW);
        CHECK(mg_mem_page_state(a_hi - MG_PAGE, &committed, &prot) && committed && prot == MG_PROT_RW);
    }
    if (a_lo) {
        a_hi[-1] = 0x5a;
        a_lo[2 * MG_PAGE] = 0xa5;
        CHECK(a_hi[-1] == 0x5a && a_lo[2 * MG_PAGE] == 0xa5);
    }
    CHECK(mg_stack_region_take(832 * KB, (void **)&b_lo, (void **)&b_hi));
    CHECK(mg_stack_region_take(640 * KB, (void **)&c_lo, (void **)&c_hi));
    CHECK(b_hi == a_lo && b_lo == b_hi - 832 * KB && c_hi == b_lo && c_lo == c_hi - 640 * KB);
    if (b_lo) memset(b_lo + 2 * MG_PAGE, 0x77, 832 * KB - 2 * MG_PAGE);
    mg_stack_region_give(b_lo);
    CHECK_INT(stats().stacks, 2);
    CHECK(mg_stack_region_take(832 * KB, (void **)&d_lo, (void **)&d_hi));
    CHECK(d_lo && d_lo == b_lo && d_hi == b_hi);
    for (i = 2 * (int)MG_PAGE; d_lo && i < (int)(832 * KB); i += (int)MG_PAGE) zero = zero && d_lo[i] == 0 && d_lo[i + MG_PAGE - 1] == 0;
    CHECK(zero);
    /* (More than 8 MB: Windows' own, as before.) */
    past_before = (int)stats().past;
    CHECK(!mg_stack_region_take(9 * MB, &x, &y));
    CHECK_INT((int)stats().past, past_before + 1);
    /*
     * The first piece's 217 grains left: thirteen stacks of 1 MB, nine grains over; the fourteenth makes the second piece,
     * at its top, and fifteen more fill it from there down.
     */
    for (i = 0; i < 40; i++) {
        if (!mg_stack_region_take(MB, &lo[n], &hi[n])) break;
        if ((u8 *)lo[n] < a_hi - 16 * MB || (u8 *)lo[n] >= a_hi) in_second++;
        n++;
    }
    r = stats();
    CHECK_INT(n, 13 + 16);
    CHECK_INT(in_second, 16);
    for (i = 14; i < n; i++) CHECK(hi[i] == lo[i - 1]);
    CHECK(n == 29 && (size_t)((u8 *)hi[13] - (u8 *)lo[28]) == 16 * MB);
    CHECK_INT(r.pieces, 2);
    CHECK_INT((int)r.past, past_before + 2);
    CHECK_INT((u32)(r.largest_free >> 10), 9 * 64);
    CHECK(mg_stack_region_take(512 * KB, &s_lo, &s_hi));
    CHECK(s_hi && (u8 *)s_hi <= c_lo && (u8 *)s_lo >= a_hi - 16 * MB);
    r = stats();
    CHECK_INT(r.stacks, 3 + 29 + 1);
    CHECK_INT((u32)(r.largest_free >> 10), 64);
    most = r.used;
    CHECK(r.most == most && r.reserved == 32 * MB);
    say("  stacks of 1 MB, 832 and 640 KB from the first piece's top, the 832 KB one given back and had again in its place; %d of "
        "1 MB filling both pieces, two going past (9 MB, and the region at its most), 512 KB in the first's last nine grains", n);
    mg_stack_region_give(a_lo);
    mg_stack_region_give(c_lo);
    mg_stack_region_give(d_lo);
    mg_stack_region_give(s_lo);
    for (i = 0; i < n; i++) mg_stack_region_give(lo[i]);
    r = stats();
    CHECK_INT(r.stacks, 0);
    CHECK_INT((u32)r.used, 0);
    CHECK(r.most == most);
    CHECK_INT(r.pieces, 1);
    CHECK_INT(r.released, 1);
    CHECK_INT((u32)(r.largest_free >> 20), 16);
    /* (A stack given back twice, or an address that begins none, changes nothing.) */
    mg_stack_region_give(a_lo);
    mg_stack_region_give(a_lo + 4096);
    CHECK_INT(stats().stacks, 0);
}

/*
 * A piece only where the largest free stretch keeps what it is to keep (mg_mem_reserve_largest; Windows, which walks the
 * space, alone looks): keeping more than any stretch has, no piece is had and the stack goes past the region, counted, and
 * no piece is looked for again within the second; keeping nothing, a piece is had at a free stretch's top.
 */
static void test_region_keep(void)
{
    const u32 keep = mg_stack_region_keep();
    void *lo = NULL, *hi = NULL, *p;
    mg_stack_region_info r;
    p = mg_mem_reserve_largest(16 * MB, 0);
    CHECK(p != NULL);
    if (p) mg_mem_release(p, 16 * MB);
    if (!MG_HOST_WINDOWS) return;
    CHECK(mg_mem_reserve_largest(16 * MB, (size_t)-1 - 16 * MB) == NULL);
    CHECK(mg_stack_region_for_tests(32, true));
    mg_stack_region_set_keep(0xFFFFFFFFu);
    CHECK(!mg_stack_region_take(MB, &lo, &hi));
    CHECK(!mg_stack_region_take(MB, &lo, &hi));
    r = stats();
    CHECK_INT(r.pieces, 0);
    CHECK_INT(r.declined, 1);
    CHECK_INT(r.past, 2);
    mg_stack_region_set_keep(keep);
    say("  keeping more free than any stretch has: no piece, %u stacks past the region, one look in the second", (unsigned)r.past);
}

/* Eight threads taking and giving back stacks of 64 KB to 1 MB at once, each marking its stacks' ends and finding its marks: no two given the same grains. */
typedef struct churn {
    u32 seed;
    int rounds, overlaps, taken;
} churn;

static MG_HOSTCB void churn_main(void *p)
{
    churn *c = (churn *)p;
    void *lo[4] = { NULL, NULL, NULL, NULL }, *hi[4] = { NULL, NULL, NULL, NULL };
    u32 mark[4] = { 0, 0, 0, 0 };
    int i, k;
    for (i = 0; i < c->rounds; i++) {
        k = i & 3;
        if (lo[k]) {
            if (((u32 *)hi[k])[-1] != mark[k] || ((u32 *)((u8 *)lo[k] + 2 * MG_PAGE))[0] != ~mark[k]) c->overlaps++;
            mg_stack_region_give(lo[k]);
            lo[k] = NULL;
        }
        c->seed = c->seed * 1103515245u + 12345u;
        if (mg_stack_region_take((size_t)(1 + ((c->seed >> 16) % 16)) * 64 * KB, &lo[k], &hi[k])) {
            mark[k] = c->seed;
            ((u32 *)hi[k])[-1] = mark[k];
            ((u32 *)((u8 *)lo[k] + 2 * MG_PAGE))[0] = ~mark[k];
            c->taken++;
        } else {
            lo[k] = NULL;
        }
    }
    for (k = 0; k < 4; k++)
        if (lo[k]) mg_stack_region_give(lo[k]);
}

static void test_region_threads(void)
{
    churn c[8];
    mg_thread *t[8];
    mg_stack_region_info r;
    int i, overlaps = 0, taken = 0;
    /* (Room for all at once, in eight pieces: what is tested is that no two have the same grains.) */
    CHECK(mg_stack_region_for_tests(128, true));
    for (i = 0; i < 8; i++) {
        c[i].seed = 1000u + (u32)i;
        c[i].rounds = 400;
        c[i].overlaps = c[i].taken = 0;
        t[i] = mg_thread_start(churn_main, &c[i], 256 * KB, "stack churn");
        CHECK(t[i] != NULL);
    }
    for (i = 0; i < 8; i++) {
        if (t[i]) mg_thread_join(t[i]);
        overlaps += c[i].overlaps;
        taken += c[i].taken;
    }
    r = stats();
    CHECK_INT(overlaps, 0);
    CHECK_INT(taken, 8 * 400);
    CHECK_INT(r.stacks, 0);
    CHECK_INT(r.pieces, 1);
    say("  8 threads at once, 400 stacks each of 64 KB to 1 MB taken and given back: %d taken, %d found another's, %u pieces after, "
        "%u MB the most in use", taken, overlaps, (unsigned)r.pieces, (unsigned)(r.most >> 20));
}

#if defined(_WIN32) && defined(_M_X64)
#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP)
#define STACK_TESTS_X64 1
#endif
#endif
#if defined(STACK_TESTS_X64)
/*
 * x64: a function run on a stack of the region with the stack told (a few bytes of code of the test's own move the call
 * there and back, as arm/mg_stubs.S's on_stack does on 32-bit ARM), and the first touch of its guard page.
 */
typedef void (*run_on_fn)(void *arg, void (*fn)(void *), void *top);
typedef int (*touch_fn)(const void *p);
static u8 *g_code;
static volatile LONG g_expect;
static volatile DWORD g_seen_code;
static volatile ULONG_PTR g_seen_address;

/* (push rbx; mov rbx, rsp; mov rsp, r8; sub rsp, 32; call rdx; mov rsp, rbx; pop rbx; ret) and (mov eax, [rcx]; ret) */
static const u8 k_run_on[] = { 0x53, 0x48, 0x89, 0xE3, 0x4C, 0x89, 0xC4, 0x48, 0x83, 0xEC, 0x20, 0xFF, 0xD2, 0x48, 0x89, 0xDC, 0x5B, 0xC3 };
static const u8 k_touch[] = { 0x8B, 0x01, 0xC3 };
#define TOUCH_AT 32

static LONG CALLBACK touch_seen(EXCEPTION_POINTERS *ep)
{
    if (!g_expect || ep->ContextRecord->Rip != (DWORD64)(g_code + TOUCH_AT)) return EXCEPTION_CONTINUE_SEARCH;
    g_seen_code = ep->ExceptionRecord->ExceptionCode;
    g_seen_address = ep->ExceptionRecord->NumberParameters >= 2 ? ep->ExceptionRecord->ExceptionInformation[1] : 0;
    ep->ContextRecord->Rip += 2;
    ep->ContextRecord->Rax = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

typedef struct on_region {
    u8 *lo, *hi;
    int in_bounds, limits, slept, caught, deep;
    DWORD first, second;
    ULONG_PTR first_at;
} on_region;

static MG_NOINLINE int deep_frames(int n)
{
    volatile u8 frame[4096];
    frame[0] = (u8)n;
    frame[sizeof(frame) - 1] = (u8)n;
    return n ? deep_frames(n - 1) + frame[0] - frame[sizeof(frame) - 1] + 1 : 0;
}

static void on_region_run(void *p)
{
    on_region *o = (on_region *)p;
    volatile u8 here = 0;
    ULONG_PTR low = 0, high = 0;
    void *lo = NULL, *hi = NULL;
    mg_thread_stack_bounds(&lo, &hi);
    o->in_bounds = &here > o->lo && &here < o->hi && lo == o->lo && hi == o->hi;
    GetCurrentThreadStackLimits(&low, &high);
    o->limits = low == (ULONG_PTR)o->lo && high == (ULONG_PTR)o->hi;
    Sleep(1);
    o->slept = 1;
    __try {
        RaiseException(0xE0000123u, 0, 0, NULL);
    } __except (GetExceptionCode() == 0xE0000123u ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        o->caught = 1;
    }
    /* (600 KB of frames of 4 KB each, written as they go: the stack's pages committed below sp all the way down.) */
    o->deep = deep_frames(150);
    InterlockedExchange(&g_expect, 1);
    g_seen_code = 0;
    ((touch_fn)(void *)(g_code + TOUCH_AT))(o->lo + MG_PAGE);
    o->first = g_seen_code;
    o->first_at = g_seen_address;
    /* (Its guard taken off by the first touch, as a stack's is: guarded again, the second touch is the same.) */
    mg_mem_stack_end(o->lo + MG_PAGE, MG_PAGE);
    g_seen_code = 0;
    ((touch_fn)(void *)(g_code + TOUCH_AT))(o->lo + MG_PAGE);
    o->second = g_seen_code;
    InterlockedExchange(&g_expect, 0);
}

static MG_NOINLINE void host_room(void)
{
    volatile u8 room[16384];
    room[0] = 0;
    room[sizeof(room) - 1] = 0;
}

static MG_HOSTCB void told_main(void *p)
{
    on_region *o = (on_region *)p;
    mg_stack_told was;
    void *own_lo = NULL, *own_hi = NULL, *lo = NULL, *hi = NULL;
    PVOID veh;
    host_room();
    mg_thread_stack_bounds(&own_lo, &own_hi);
    CHECK(mg_thread_stack_can_tell());
    /* Told while still on its own stack: what Windows says, and its own back after. */
    mg_thread_stack_tell(o->lo, o->lo + 2 * MG_PAGE, o->hi, &was);
    mg_thread_stack_bounds(&lo, &hi);
    mg_thread_stack_untell(&was);
    CHECK(lo == o->lo && hi == o->hi);
    mg_thread_stack_bounds(&lo, &hi);
    CHECK(lo == own_lo && hi == own_hi && was.lo == own_lo && was.hi == own_hi);
    /* Its guard page touched while the stack is not told: a guard page like any other's to Windows, not a stack's end. */
    veh = AddVectoredExceptionHandler(1, touch_seen);
    CHECK(veh != NULL);
    InterlockedExchange(&g_expect, 1);
    g_seen_code = 0;
    ((touch_fn)(void *)(g_code + TOUCH_AT))(o->lo + MG_PAGE);
    InterlockedExchange(&g_expect, 0);
    CHECK_INT((long long)g_seen_code, (long long)STATUS_GUARD_PAGE_VIOLATION);
    mg_mem_stack_end(o->lo + MG_PAGE, MG_PAGE);
    /* And run there, told. */
    mg_thread_stack_tell(o->lo, o->lo + 2 * MG_PAGE, o->hi, &was);
    ((run_on_fn)(void *)g_code)(o, on_region_run, o->hi);
    mg_thread_stack_untell(&was);
    if (veh) RemoveVectoredExceptionHandler(veh);
    mg_thread_stack_bounds(&lo, &hi);
    CHECK(lo == own_lo && hi == own_hi);
}

static void test_told_x64(void)
{
    on_region o;
    mg_thread *t;
    memset(&o, 0, sizeof(o));
    g_code = (u8 *)VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(g_code != NULL);
    if (!g_code) return;
    memcpy(g_code, k_run_on, sizeof(k_run_on));
    memcpy(g_code + TOUCH_AT, k_touch, sizeof(k_touch));
    FlushInstructionCache(GetCurrentProcess(), g_code, 4096);
    CHECK(mg_stack_region_take(MB, (void **)&o.lo, (void **)&o.hi));
    if (o.lo) {
        t = mg_thread_start(told_main, &o, 256 * KB, "stack told");
        CHECK(t != NULL);
        if (t) mg_thread_join(t);
        CHECK(o.in_bounds && o.limits && o.slept && o.caught);
        CHECK_INT(o.deep, 150);
        CHECK_INT((long long)o.first, (long long)STATUS_STACK_OVERFLOW);
        CHECK(o.first_at >= (ULONG_PTR)(o.lo + MG_PAGE) && o.first_at < (ULONG_PTR)(o.lo + 2 * MG_PAGE));
        CHECK_INT((long long)o.second, (long long)STATUS_STACK_OVERFLOW);
        say("  x64, a stack of the region told as the thread's: Windows says it, Sleep and an exception caught by a frame's handler "
            "there, 600 KB of frames, its guard page's first touch 0x%lx (0x%lx untold), again once guarded again 0x%lx",
            (unsigned long)o.first, (unsigned long)STATUS_GUARD_PAGE_VIOLATION, (unsigned long)o.second);
        mg_stack_region_give(o.lo);
    }
    VirtualFree(g_code, 0, MEM_RELEASE);
    g_code = NULL;
}
#endif

int mg_stack_tests_run(mg_test_sink sink, void *user, int *checks)
{
    t_checks = t_failed = 0;
    t_sink = sink;
    t_sink_user = user;
    if (!region_fresh(32)) {
        say("the threads' stacks' region: a stack of it still in use by a thread after two seconds; its tests skipped");
        return 0;
    }
    test_region_pieces();
    test_region_keep();
    test_region_threads();
#if defined(STACK_TESTS_X64)
    test_told_x64();
#endif
    CHECK(mg_stack_region_for_tests(0, false));
    say("the threads' stacks' region: %d checks made, %d of them not as they should be", t_checks, t_failed);
    *checks += t_checks;
    return t_failed;
}
