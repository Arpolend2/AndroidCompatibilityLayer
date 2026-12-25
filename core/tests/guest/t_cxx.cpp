/*
 * C++ exceptions from one library caught in another, through the unwinder of libc.so (bionic/mg_unwind.c), as Microsoft
 * Office's libraries throw and catch them (issue #47). Two libraries of this file:
 *
 *   libt_cxx.so       the C++ runtime's half -- libc++abi and libc++ linked in and exported, as libc++_shared.so exports
 *                     them -- and a function that throws. It takes _Unwind_RaiseException and the rest from libc.so.
 *   libt_cxx_user.so  (-DUSER) needs it, and catches what it throws, with destructors to run in the frames between:
 *                     each such cleanup ends in a call of libc.so's _Unwind_Resume, as Office's do. It rethrows from a
 *                     catch, and walks its own stack with _Unwind_Backtrace and _Unwind_GetIP, as Office's libplat.so
 *                     does when it throws.
 *
 * The NDK's clang builds them (tools/build-guest.sh), for x86_64, arm64-v8a and x86: armeabi-v7a's exceptions go by ARM's
 * own tables (.ARM.exidx), which this unwinder does not read.
 */
#include <stdexcept>
#include <string.h>
#include <unwind.h>

#define EXPORT extern "C" __attribute__((visibility("default")))

EXPORT int t_cxx_throw(int v);

#ifndef USER

/* An int for a positive v, a std::runtime_error for a negative one, nothing for 0. */
EXPORT __attribute__((noinline)) int t_cxx_throw(int v)
{
    if (v > 0) throw v;
    if (v < 0) throw std::runtime_error("negative");
    return 0;
}

#else

static int g_dtors;

struct Guard {
    int add;
    ~Guard() { g_dtors += add; }
};

/* Frames with something to destroy on the way out: their cleanups end in _Unwind_Resume. */
static __attribute__((noinline)) int middle(int v)
{
    Guard g = { 1 };
    return t_cxx_throw(v) + 100;
}

static __attribute__((noinline)) int middle2(int v)
{
    Guard g = { 10 };
    return middle(v) + 1000;
}

/* 1100 when nothing is thrown; v * 100 + 11 for an int, both destructors run; -811 for the runtime_error ("negative"). */
EXPORT int t_cxx_catch(int v)
{
    g_dtors = 0;
    try {
        return middle2(v);
    } catch (int e) {
        return e * 100 + g_dtors;
    } catch (const std::exception &e) {
        return -(int)strlen(e.what()) * 100 - g_dtors;
    }
}

/* Caught, rethrown with `throw;` and caught again further out: v * 10000 + 1001. */
EXPORT int t_cxx_rethrow(int v)
{
    g_dtors = 0;
    try {
        try {
            middle(v);
        } catch (int) {
            g_dtors += 1000;
            throw;
        }
    } catch (int e) {
        return e * 10000 + g_dtors;
    }
    return -1;
}

struct Trace {
    void **out;
    int n, max;
};

static _Unwind_Reason_Code trace(struct _Unwind_Context *c, void *arg)
{
    Trace *t = (Trace *)arg;
    if (t->n >= t->max) return _URC_END_OF_STACK;
    t->out[t->n++] = (void *)_Unwind_GetIP(c);
    return _URC_NO_REASON;
}

static __attribute__((noinline)) int walk(void **out, int max)
{
    Trace t = { out, 0, max };
    _Unwind_Backtrace(trace, &t);
    return t.n;
}

/* The pcs of walk's frame, of this one's, then of whoever called it: how many. */
EXPORT int t_cxx_backtrace(void **out, int max)
{
    int n = walk(out, max);
    __asm__ volatile("" ::: "memory");
    return n;
}

#endif
