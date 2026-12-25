/*
 * The Dalvik runtime's tests (src/dvm), run with the core's own by
 * mg_tests_run: on the PC, under qemu-arm and in the phone's Self-test.
 *
 * The fixtures are DEX files, in the folder `dvm` beside the guest test
 * libraries. tools/build-dvm-fixtures.sh makes them: a.dex to d.dex are
 * assembled by tools/dexasm.py from the .smali files under
 * core/tests/dvm/fixtures (a.dex holds nearly everything, b.dex what needs a
 * second file, c.dex the instructions that are refused, d.dex classes that
 * cannot be linked); the arithmetic part is generated, with its expected
 * values, by tools/dvm-ops.py; d8t.dex is a program javac and d8 compiled. An
 * APK, when one is given, is a real app's: its classes.dex is read, linked and
 * partly run.
 *
 * The runtime is started once in a process and cannot be stopped, and the
 * fixtures count on finding their classes untouched: a second run in the same
 * process says so and checks nothing.
 */
#include <math.h>
#include <stdio.h>

#include "../src/dvm/mg_dvm_internal.h"
#include "../src/ld/mg_ld.h"
#include "mg_dvm_ops_cases.h"
#include "mg_dvm_tests.h"
#include "zlib.h"

int g_checks, g_failed;
bool g_libcore;
static mg_test_sink g_sink;
static void *g_sink_user;

void say(const char *fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (g_sink) g_sink(line, g_sink_user);
    else {
        fputs(line, stdout);
        fputc('\n', stdout);
        fflush(stdout);
    }
}

mg_jvalue A[16];

mg_jvalue call(const char *cls, const char *name, const char *sig)
{
    mg_jvalue r;
    r.j = 0;
    mg_dvm_call_static(cls, name, sig, A, &r);
    memset(A, 0, sizeof(A));
    return r;
}

mg_jvalue vcall(mg_jobj *self, const char *name, const char *sig)
{
    mg_jvalue r;
    r.j = 0;
    mg_dvm_call_virtual(self, name, sig, A, &r);
    memset(A, 0, sizeof(A));
    return r;
}

const char *thrown(void)
{
    static char text[4][600];
    static int next;
    char *buf = text[next++ & 3];
    if (!mg_dvm_describe_pending(buf, sizeof(text[0]))) buf[0] = 0;
    mg_dvm_clear_pending();
    return buf;
}

const char *text_of(mg_jobj *s)
{
    const char *t = mg_dvm_string_utf8(s);
    return t ? t : "(null)";
}

/* ------------------------------------------------------- generated: t.Ops */

/* Each case through t.Ops' method of its name with `suffix` after it. */
static void ops_cases(const char *suffix)
{
    size_t i;
    int before = g_failed;
    for (i = 0; i < MG_COUNT(k_ops_cases); i++) {
        const ops_case *c = &k_ops_cases[i];
        mg_jvalue args[2], r;
        const char *p = c->sig + 1;
        char ret = c->sig[strlen(c->sig) - 1], name[96];
        bool ok, good;
        int k;
        for (k = 0; *p != ')'; p++, k++) {
            args[k].j = 0;
            if (*p == 'J' || *p == 'D') args[k].j = c->a[k];
            else args[k].i = (i32)c->a[k];
        }
        snprintf(name, sizeof(name), "%s%s", c->name, suffix);
        r.j = 0;
        ok = mg_dvm_call_static("t/Ops", name, c->sig, args, &r);
        g_checks++;
        if (c->throws) {
            good = !ok && mg_dvm_pending() && !strcmp(mg_dvm_class_name(mg_dvm_pending()), c->throws);
        } else if (!ok) {
            good = false;
        } else if (c->want_nan) {
            good = ret == 'F' ? mg_f((u32)r.i) != mg_f((u32)r.i) : mg_d((u64)r.j) != mg_d((u64)r.j);
        } else if (ret == 'J' || ret == 'D') {
            good = r.j == c->want;
        } else {
            good = r.i == (i32)c->want;
        }
        if (!good) {
            g_failed++;
            if (g_failed - before <= 20)
                say("  FAIL t.Ops.%s%s (%#llx, %#llx): got %#llx%s, expected %#llx%s%s", name, c->sig, (unsigned long long)c->a[0], (unsigned long long)c->a[1],
                    (unsigned long long)r.j, ok ? "" : " and an exception", (unsigned long long)c->want, c->want_nan ? " (a NaN)" : "", c->throws ? c->throws : "");
        }
        mg_dvm_clear_pending();
    }
}

static void test_ops(void)
{
    say("every arithmetic instruction (%u cases worked out by tools/dvm-ops.py)", (unsigned)MG_COUNT(k_ops_cases));
    ops_cases("");
}

/*
 * The same cases through each method's twin for the JIT (tools/dvm-ops.py), which does the instruction in the second turn of
 * a loop: with the threshold at 1 the loop is compiled at its first jump back, and the instruction is the JIT's own code
 * (mg_dvm_jit.c) where it has a back end. Its answers must be Java's all the same -- where a processor's own arithmetic
 * is not Java's at the edges: shifts by 32 and more, MIN_VALUE / -1, conversions of NaN and of what is out of range, a
 * float's remainder, a divisor of zero (handed back to the interpreter, which throws). And there each twin's loop must
 * have been compiled whole: its head, pc 1, an entry of its code.
 */
static void test_ops_jit(void)
{
    u32 was = g_dvm_jit_threshold;
    say("every arithmetic instruction again, compiled (%u cases)", (unsigned)MG_COUNT(k_ops_cases));
    mg_dvm_jit_start(true, 1, false);
    ops_cases("_jit");
#if MG_DVM_JIT
    {
        mg_dvm_class *c = mg_dvm_find_class("t/Ops");
        u32 twins = 0, missed = 0;
        int k;
        for (k = 0; c && k < c->ndirect; k++) {
            const mg_dvm_method *m = &c->direct[k];
            size_t n = strlen(m->name);
            if (n < 4 || strcmp(m->name + n - 4, "_jit")) continue;
            /* (A division by a literal 0 is the interpreter's, which throws: its loop is not compiled whole.) */
            if ((!strncmp(m->name, "div_lit", 7) || !strncmp(m->name, "rem_lit", 7)) && strstr(m->name, "_0_jit")) continue;
            twins++;
            if (m->jit && mg_dvm_jit_entry(m->jit, 1)) continue;
            if (++missed <= 10) say("  t.Ops.%s%s: its loop was not compiled", m->name, m->sig);
        }
        CHECK(twins > 100);
        CHECK_INT(missed, 0);
    }
#endif
    g_dvm_jit_threshold = was;
}

/* ---------------------------------------------------------------- t.Arith */

static void test_arith(void)
{
    say("constants, loops, recursion");
    A[0].i = 2;
    A[1].i = 3;
    CHECK_INT(call("t/Arith", "sum", "(II)I").i, 5);
    CHECK_INT(call("t/Arith", "consts", "()I").i, 0x11373bb4);
    CHECK(call("t/Arith", "wideConsts", "()J").j == (i64)0xadcba98708880885ull);
    CHECK(call("t/Arith", "floatConsts", "()F").f == 40.0f);
    CHECK(call("t/Arith", "doubleConsts", "()D").d == 2.5 + 0.1);
    A[0].i = 20;
    CHECK(call("t/Arith", "factorial", "(I)J").j == 2432902008176640000ll);
    A[0].i = 1000;
    CHECK_INT(call("t/Arith", "sumTo", "(I)I").i, 500500);
    A[0].i = 1071;
    A[1].i = 462;
    CHECK_INT(call("t/Arith", "gcd", "(II)I").i, 21);
    A[0].i = 20;
    CHECK_INT(call("t/Arith", "fib", "(I)I").i, 6765);
    CHECK_STR(thrown(), "");
    /* What is not there says so. */
    CHECK(!mg_dvm_call_static("t/Arith", "nothing", "()V", NULL, NULL));
    CHECK_STR(thrown(), "java.lang.NoSuchMethodError: t/Arith.nothing()V");
    CHECK(!mg_dvm_call_static("t/Nowhere", "nothing", "()V", NULL, NULL));
    CHECK_STR(thrown(), "java.lang.NoClassDefFoundError: t/Nowhere");
}

/* ---------------------------------------------------------------- t.Jit */

/* What t.Jit.mix computes, in C with Java's wrapping arithmetic: the answer its compiled code must give. */
static i32 jit_mix(i32 n, i32 k)
{
    u32 v0 = (u32)k, v2, v3, v4, v5, v6;
    i32 v1;
    for (v1 = 0; v1 < n; v1++) {
        u32 s = (u32)v1 & 31;
        v2 = v0 + (u32)v1;
        v3 = v2 - (u32)k;
        v2 = v3 * v2;
        v2 ^= v0;
        v3 = (u32)v1 | 1;
        v4 = (u32)((i32)v2 / (i32)v3);
        v5 = (u32)((i32)v2 % (i32)v3);
        v4 += v5;
        v5 = v4 << s;
        v3 = (u32)((i32)v2 >> s);
        v6 = v2 >> s;
        v5 ^= v3;
        v5 += v6;
        v3 = v5 & 0x7f;
        v6 = ~v5;
        v6 = 0u - v6;
        v6 -= v3;
        v3 = 0x1234u - v6;
        v3 = 0x11u - v3;
        v3 = v3 * (u32)-3;
        v4 = (u32)((i32)v3 / 7);
        v5 = (u32)((i32)v3 % 0x65);
        v4 += v5;
        v5 = v4 << 1;
        v6 = (u32)((i32)v4 >> 3);
        v3 = v4 >> 31;
        v5 += v6;
        v5 += v3;
        v0 = v5 & v2;
        v0 |= v5;
    }
    return (i32)v0;
}

static mg_jobj *jit_array(const char *cls, i32 len) { return mg_dvm_new_array(cls, len); }

#if MG_DVM_JIT
static mg_addr *jit_stale_object;
static void jit_stale_remember(mg_jcall *call) { *jit_stale_object = (mg_addr)call->args[0].l; }
static void jit_stale_forget(mg_jcall *call) { (void)call; }
static MG_NOINLINE void jit_clear_old_stack(void)
{
    volatile u8 bytes[16384];
    size_t i;
    for (i = 0; i < sizeof(bytes); i++) bytes[i] = 0;
}
static void jit_stale_probe(mg_jcall *call)
{
    mg_dvm_gc_result result;
    jit_clear_old_stack();
    call->ret.i = mg_dvm_gc_census(&result) ? mg_dvm_gc_marked((mg_jobj *)*jit_stale_object) : -1;
}
static const mg_jhle jit_stale_natives[] = {
    { "t/Jit", "staleRemember", "(Ljava/lang/Object;)V", jit_stale_remember },
    { "t/Jit", "staleForget", "(I)V", jit_stale_forget },
    { "t/Jit", "staleProbe", "()Z", jit_stale_probe },
    { NULL, NULL, NULL, NULL }
};
#endif

/* What t.Jit's call, long and switch loops return, computed here with Java's arithmetic. */
static i32 jit_call_kinds(i32 n)
{
    u32 v2 = 0;
    i32 i;
    for (i = 0; i < n; i++) {
        v2 += 3;                       /* area() */
        v2 += 3;                       /* hashCode() */
        v2 += (u32)i + v2;             /* sum(i, v2) */
        v2 ^= (u32)i + v2;             /* sum/range */
        v2 += 4;                       /* "abcd".length() */
        v2 += (u32)i;                  /* (int) wide(i) */
    }
    return (i32)v2;
}

static i32 jit_catch_in_loop(i32 n)
{
    i32 s = 0, i;
    for (i = 0; i < n; i++) s += i == 2 ? 1000 : 100 / (i - 2);
    return s;
}

static i32 jit_inlined(i32 n)
{
    i32 s = 0, i;
    for (i = 0; i < n; i++) s += i == 50 ? 1000 : i + ((i & 3) == 3 ? 100 : 0) + 7 + 5 + i + 0x1234;
    return s;
}

/* Java's conversions of floating point to int: toward zero, saturated, NaN 0. */
static i32 java_d2i(double v) { return v != v ? 0 : v >= 2147483647.0 ? 2147483647 : v <= -2147483648.0 ? (i32)0x80000000u : (i32)v; }

static i32 jit_intrinsics(const char *s)
{
    i32 n = (i32)strlen(s), i;
    u32 sum = 0;
    for (i = 0; i <= n; i++) {
        if (i == n) {
            sum += 1000;
            continue;
        }
        sum += (u8)s[i];
        sum += (u32)n;
        sum += n == 0;
        sum += (u32)(i - 5 < 0 ? 5 - i : i - 5);
        sum += (u32)(i - 5);
        sum ^= (u32)i;
        sum += (u32)java_d2i(sqrt((double)i) * 10.0);
    }
    return (i32)sum;
}

/* t.Jit.directCalls in C: Math.floor, String.hashCode and equals, System.arraycopy of an int[4] over itself. */
static i32 jit_direct_calls(const char *s, i32 n)
{
    u32 sum = 0, h = 0;
    i32 a[4] = { 0, 0, 0, 0 }, i;
    for (i = 0; s[i]; i++) h = h * 31u + (u8)s[i];
    for (i = 0; i < n; i++) {
        sum += (u32)(i32)floor((double)i * 0.5);
        sum ^= h;
        sum += 1;
        a[3] = a[2];
        a[2] = a[1];
        a[1] = a[0];
        a[0] = i;
        sum += (u32)a[3];
    }
    return (i32)sum;
}

static i64 java_d2l(double v) { return v != v ? 0 : v >= 9223372036854775808.0 ? INT64_MAX : v <= -9223372036854775808.0 ? INT64_MIN : (i64)v; }
static i64 java_ldiv(i64 a, i64 b) { return a == INT64_MIN && b == -1 ? a : a / b; }
static i64 java_lrem(i64 a, i64 b) { return a == INT64_MIN && b == -1 ? 0 : a % b; }

static i64 jit_by_calls(i32 n, i64 seed)
{
    u64 a = (u64)seed, s = 0;
    i32 i;
    for (i = 0; i < n; i++) {
        i64 dv = (i64)(i - 7);
        if (!dv) {
            s += 1000;
            continue;
        }
        s += (u64)java_ldiv((i64)a, dv);
        s ^= (u64)java_lrem((i64)a, dv);
        s -= (u64)java_ldiv((i64)a, dv);
        s += (u64)java_lrem((i64)a, dv);
        s += (u64)java_d2l((double)(float)(i64)a);
        s ^= (u64)java_d2l((double)(i64)a);
        s += (u64)java_d2l((double)fmodf((float)i, 3.0f));
        s ^= (u64)java_d2l((double)fmodf((float)i, 7.0f));
        s += (u64)java_d2l(fmod((double)i, 8.0));
        s -= (u64)java_d2l(fmod((double)i, 5.0));
        a = a * 0x5851f42d4c957f2dull + 0x14057b7ef767814full;
    }
    return (i64)s;
}

static double jit_floats(i32 n)
{
    float f = 0.5f, x, g, h;
    double d = 0.25, y, e, arr[4] = { 0, 0, 0, 0 };
    u32 k = 0;
    i32 i;
    for (i = 0; i < n; i++) {
        x = (float)i;
        f = f * 0.75f;
        f = f + x / 3.0f;
        f = f - 0.25f;
        y = (double)i;
        d = d * 0.5;
        d = d + y / 7.0;
        d = d - (double)f;
        k += (u32)java_d2i(f);
        k += (u32)java_d2i(d * 3.0);
        k += (u32)(f < x ? -1 : f > x ? 1 : f == x ? 0 : -1);
        k += (u32)(d < y ? -1 : d > y ? 1 : d == y ? 0 : 1);
        g = (float)d;
        k += (u32)-1;                  /* cmpl-float g, NaN */
        k += 1;                        /* cmpg-float NaN, g */
        h = g * g;
        h = h - g;
        k += (u32)java_d2i(h);
        arr[i & 3] = d;
        e = arr[(i + 1) & 3] * 0.25;
        d = d + e;
        e = d - e;
        d = d + e;
        d = d * 0.25;
        d = d / 4.0;
    }
    return d + (double)f + (double)(i32)k;
}

static i64 jit_longs(i32 n, i64 seed)
{
    u64 v0 = (u64)seed, v2 = 0, v6, v8;
    i32 i, c;
    for (i = 0; i < n; i++) {
        u32 s = (u32)i & 63;
        v0 = v0 * 0x5851f42d4c957f2dull + 0x14057b7ef767814full;
        v2 ^= v0 >> s;
        v2 += v0 << s;
        v2 -= (u64)((i64)v0 >> s);
        v8 = v0 | v2;
        v6 = v8 & v0;
        v2 ^= v6;
        v6 = (u64)0 - v2;
        v8 = ~v6;
        v2 += v8;
        v2 += (u64)(i64)i;
        v2 ^= (u64)(i64)(i32)(u32)v2;
        c = (i64)v0 < (i64)v2 ? -1 : (i64)v0 > (i64)v2 ? 1 : 0;
        v2 += (u64)(i64)c;
        c = (i64)v2 < (i64)0x4000000000000000ll ? -1 : (i64)v2 > (i64)0x4000000000000000ll ? 1 : 0;
        v2 += (u64)(i64)c;
    }
    return (i64)(v0 + v2);
}

/* What t.Jit.bigFrame computes, in C. */
static i64 jit_big_frame(i32 n, i64 seed)
{
    u64 a = (u64)seed;
    i32 i;
    for (i = 0; i < n; i++) {
        u32 s = (u32)i + 7, s2 = s * s;
        a = a * 0x5851f42d4c957f2dull + 0x14057b7ef767814full;
        a ^= a << (s2 & 63);
        a ^= a >> (s & 63);
        a -= 0x14057b7ef767814full;
    }
    return (i64)a;
}

static i32 jit_switches(i32 n)
{
    i32 s = 0, i;
    for (i = 0; i < n; i++) {
        i32 k;
        switch (i % 6 - 1) {
        case -1: s += 10; break;
        case 0: s += 20 + 30; break;
        case 1: s += 30; break;
        case 2: s += 40; break;
        default: s += 1; break;
        }
        k = i * 7 % 50;
        s += k == 0 ? 100 : k == 7 ? 200 : k == 49 ? 300 : 2;
    }
    return s;
}

/*
 * The JIT (mg_dvm_jit.c, docs/JIT.md) with its threshold at 1: each of t.Jit's loops compiled at its first jump back,
 * and what they return as Java says. Exits too: a divisor of zero, an index out of bounds and a null array inside a
 * compiled loop throw as interpreted; calls made from compiled code, their exceptions and deep recursion through them; long
 * arithmetic and switches. Where the JIT has no back end (MG_DVM_JIT) nothing is compiled and the same answers are the
 * interpreter's.
 */
static void test_jit(void)
{
    u32 was = g_dvm_jit_threshold;
    mg_jobj *ints, *bytes, *chars, *shorts, *flags;
    mg_dvm_class *c;
    i32 i, want;
    say("the JIT: loops compiled at their first jump back");
    mg_dvm_jit_start(true, 1, false);
    ints = jit_array("[I", 40);
    bytes = jit_array("[B", 40);
    chars = jit_array("[C", 40);
    shorts = jit_array("[S", 40);
    flags = jit_array("[Z", 7);
    CHECK(ints && bytes && chars && shorts && flags);
    if (!ints || !bytes || !chars || !shorts || !flags) return;
#if MG_DVM_JIT
    jit_stale_object = (mg_addr *)malloc(sizeof(*jit_stale_object));
    CHECK(jit_stale_object != NULL);
    if (jit_stale_object) {
        mg_dvm_register(jit_stale_natives);
        CHECK_INT(call("t/Jit", "staleFrame", "()I").i, 0);
        CHECK_STR(thrown(), "");
        free(jit_stale_object);
        jit_stale_object = NULL;
    }
#endif
    /* Every loop compiled, those of calls that cost more compiled too (MG_DVM_JIT_CALL_WORK): the measure is seen last. */
    g_dvm_jit_call_work = 0;
    /* Filled by the compiled loop at k = 1000: ints i*1000, bytes, chars and shorts their truncations. */
    A[0].l = ints;
    A[1].l = bytes;
    A[2].l = chars;
    A[3].l = shorts;
    A[4].i = 1000;
    want = 0;
    for (i = 0; i < 40; i++) want += i * 1000 + (i8)(i * 1000) + (u16)(i * 1000) + (i16)(i * 1000);
    CHECK_INT(call("t/Jit", "fill", "([I[B[C[SI)I").i, want);
    CHECK_INT(((i32 *)ints->u.arr.data)[39], 39000);
    CHECK_INT(((i8 *)bytes->u.arr.data)[39], (i8)39000);
    CHECK_INT(((u16 *)chars->u.arr.data)[39], (u16)39000);
    CHECK_INT(((i16 *)shorts->u.arr.data)[39], (i16)39000);
    for (i = 0; i < 7; i++) ((u8 *)flags->u.arr.data)[i] = (u8)(i % 3 == 0);
    A[0].l = flags;
    CHECK_INT(call("t/Jit", "countTrue", "([Z)I").i, 3);
    A[0].i = 300;
    A[1].i = 12345;
    CHECK_INT(call("t/Jit", "mix", "(II)I").i, jit_mix(300, 12345));
    A[0].i = 77;
    A[1].i = -9;
    CHECK_INT(call("t/Jit", "mix", "(II)I").i, jit_mix(77, -9));
    A[0].i = 3;
    CHECK_INT(call("t/Jit", "minOverMinusOne", "(I)I").i, (i32)(3u * 0x80000000u));
    for (want = 0, i = -5; i <= 5; i++)
        want += (i < 0 ? 1 : 0) + (i > 0 ? 2 : 0) + (i == 0 ? 4 : 0) + (i >= 0 ? 8 : 0) + (i <= 0 ? 0x10 : 0) + (i != 0 ? 0x20 : 0) +
                (i >= 0 ? 0x40 : 0) + (i > 0 ? 0x80 : 0) + (i != 0 ? 0x100 : 0) + (i == 0 ? 0x200 : 0) + (i < 0 ? 0x400 : 0);
    A[0].i = 5;
    CHECK_INT(call("t/Jit", "conditions", "(I)I").i, want);
    /* A divisor of zero among them, the index past the end, a null array: thrown from inside the compiled loops. */
    for (i = 0; i < 40; i++) ((i32 *)ints->u.arr.data)[i] = i < 30 ? i + 1 : 0;
    A[0].i = 100000;
    A[1].l = ints;
    CHECK_INT(call("t/Jit", "divideAll", "(I[I)I").i, 0);
    CHECK_STR(thrown(), "java.lang.ArithmeticException: divide by zero");
    A[0].l = ints;
    A[1].i = 41;
    CHECK_INT(call("t/Jit", "readTo", "([II)I").i, 0);
    CHECK_STR(thrown(), "java.lang.ArrayIndexOutOfBoundsException: length=40; index=40");
    A[0].l = NULL;
    A[1].i = 3;
    call("t/Jit", "readTo", "([II)I");
    CHECK_STR(thrown(), "java.lang.NullPointerException: Attempt to read from a null array");
    A[0].l = ints;
    A[1].i = 30;
    CHECK_INT(call("t/Jit", "readTo", "([II)I").i, 465);
    /* A return from inside a compiled loop: the code ends the call itself. */
    A[0].l = ints;
    A[1].i = 20;
    CHECK_INT(call("t/Jit", "firstAbove", "([II)I").i, 20);
    A[0].l = ints;
    A[1].i = 100;
    CHECK_INT(call("t/Jit", "firstAbove", "([II)I").i, -1);
    A[0].i = 50;
    CHECK_INT(call("t/Jit", "callsInLoop", "(I)I").i, 1225);
    /* Fields of every width, an object one and static ones, read and written by a compiled loop. */
    {
        i32 n = 300, k, ii = 0, total = 0;
        i8 b = 0;
        u16 ch = 0;
        i16 sh = 0;
        u8 z = 0;
        for (k = 0; k < n; k++) {
            ii += k;
            b = (i8)(b + 7);
            ch = (u16)(ch + 1000);
            sh = (i16)(sh + 1000);
            z ^= 1;
            total += k;
        }
        A[0].i = n;
        CHECK_INT(call("t/Jit", "fields", "(I)I").i, ii + b + ch + sh + z + total);
    }
    /* Calls of each kind from a compiled loop, a callee's exception caught by the loop's own handler, recursion through
       compiled calls deeper than the host's stack takes loops for, long arithmetic, and both switches. */
    A[0].i = 200;
    CHECK_INT(call("t/Jit", "callKinds", "(I)I").i, jit_call_kinds(200));
    A[0].i = 9;
    CHECK_INT(call("t/Jit", "catchInLoop", "(I)I").i, jit_catch_in_loop(9));
    CHECK_STR(thrown(), "");
    A[0].i = 3000;
    CHECK_INT(call("t/Jit", "deepCalls", "(I)I").i, 3000);
    CHECK_STR(thrown(), "");
    A[0].i = 500;
    A[1].j = (i64)0x0123456789abcdefll;
    CHECK(call("t/Jit", "longs", "(IJ)J").j == jit_longs(500, (i64)0x0123456789abcdefll));
    A[0].i = 777;
    CHECK_INT(call("t/Jit", "switches", "(I)I").i, jit_switches(777));
    /* Objects made, cast, locked and stored from a compiled loop; a store and a cast that fail thrown from it. */
    for (want = 0, i = 0; i < 100; i++) want += 3 + i + (i & 7);
    A[0].i = 100;
    CHECK_INT(call("t/Jit", "objects", "(I)I").i, want);
    A[0].i = 10;
    CHECK_INT(call("t/Jit", "storeFails", "(I)I").i, 1003);
    A[0].i = 10;
    CHECK_INT(call("t/Jit", "castFails", "(I)I").i, 2005);
    CHECK_STR(thrown(), "");
    A[0].i = 10;
    A[1].j = (i64)0x123456789abcdef0ll;
    CHECK(call("t/Jit", "wideMoves", "(IJ)J").j == (i64)0x123456789abcdef0ll);
    CHECK_STR(thrown(), "");
    /* Floating point in a compiled loop, against C; what it does by calls, a divisor of zero among them. */
    A[0].i = 300;
    CHECK(call("t/Jit", "floats", "(I)D").d == jit_floats(300));
    A[0].i = 40;
    A[1].j = (i64)0x0123456789abcdefll;
    CHECK(call("t/Jit", "byCalls", "(IJ)J").j == jit_by_calls(40, (i64)0x0123456789abcdefll));
    CHECK_STR(thrown(), "");
    /* Intrinsics in the code; charAt past the end goes by the call, which throws. */
    A[0].l = mg_dvm_new_string("compiled code reads this string");
    CHECK_INT(call("t/Jit", "intrinsics", "(Ljava/lang/String;)I").i, jit_intrinsics("compiled code reads this string"));
    CHECK_STR(thrown(), "");
    {
#if MG_DVM_JIT
        mg_dvm_costs before, after;
        mg_dvm_thread_costs(&before);
#endif
        A[0].l = chars;
        CHECK_INT(call("t/Jit", "newStringsAliased", "([C)I").i, 8000);
        CHECK_STR(thrown(), "");
#if MG_DVM_JIT
        mg_dvm_thread_costs(&after);
        CHECK(after.executed - before.executed < 100);
#endif
        A[0].l = NULL;
        call("t/Jit", "newStringsAliased", "([C)I");
        CHECK(strstr(thrown(), "java.lang.NullPointerException") != NULL);
    }
    /* Trivial methods called from a compiled loop, done in the code: an override and a null object go by the call instead. */
    {
        u32 in_place = g_dvm_jit_in_place;
        A[0].i = 120;
        CHECK_INT(call("t/Jit", "inlined", "(I)I").i, jit_inlined(120));
        CHECK_STR(thrown(), "");
#if MG_DVM_JIT
        {
            /*
             * setI, getI, seven, total, setC, getC, touch, getJ, getO: inlined's own (the methods it calls are compiled as
             * well, and since a name not resolved yet is no hand-back one of them has a call done in place too).
             */
            mg_dvm_class *jc = mg_dvm_find_class("t/Jit");
            mg_dvm_method *inl = jc ? mg_dvm_find_method(jc, "inlined", "(I)I", true) : NULL;
            CHECK(g_dvm_jit_in_place - in_place >= 9);
            CHECK(inl && inl->jit);
            if (inl && inl->jit) CHECK_INT(inl->jit->in_place, 9);
        }
#else
        (void)in_place;
#endif
    }
    /*
     * Ints compiled code makes, kept zero-extended as the interpreter keeps them (if-eq and if-nez compare whole registers):
     * compared in the compiled loop and, handed back, in the interpreter; and one a compiled method returns to an interpreted
     * caller.
     */
    A[0].i = 3;
    CHECK_INT(call("t/Jit", "upperHalves", "(I)I").i, 0);
    CHECK_INT(call("t/Jit", "upperCaller", "()I").i, 0);
    CHECK_STR(thrown(), "");
    /* A frame of 300 registers, compiled. */
    A[0].i = 50;
    A[1].j = (i64)0x0123456789abcdefll;
    CHECK(call("t/Jit", "bigFrame", "(IJ)J").j == jit_big_frame(50, (i64)0x0123456789abcdefll));
    CHECK_STR(thrown(), "");
    /*
     * A loop compiled before its later turns meet a string, a class, its constructor, fields, statics and methods for the
     * first time: compiled whole all the same, each of them the table's once the interpreter, handed the frame there or
     * called the general way, has resolved, made or initialised it (mg_dvm_jit.c, "the table"). Before, each was a hand-back
     * and the loop was never entered compiled.
     */
    {
        i32 n = 50, want = 0, k;
        i64 sum = 0;
        mg_dvm_class *jc = mg_dvm_find_class("t/Jit");
        mg_dvm_method *late = jc ? mg_dvm_find_method(jc, "lateNames", "(I)I", true) : NULL;
        for (k = 3; k < n; k++) {
            want += 11 + (k - 2) + (i8)(3 * (k - 2)) + 100 + 2 * k + (k - 2) + k;
            sum += k;
        }
        A[0].i = n;
        CHECK_INT(call("t/Jit", "lateNames", "(I)I").i, want);
        CHECK_STR(thrown(), "");
        CHECK(call("t/JitLate", "state", "()J").j == sum * 1000 + (n - 1));
#if MG_DVM_JIT
        if (late && (!late->jit || !mg_dvm_jit_entry(late->jit, 3))) {
            char explanation[512];
            mg_dvm_jit_explain(late, explanation, sizeof(explanation));
            say("  t.Jit.lateNames: %s", explanation);
        }
        CHECK(late && late->jit && mg_dvm_jit_entry(late->jit, 3));
#else
        (void)late;
#endif
    }
    A[0].i = 5;
    call("t/Jit", "nullObjectStore", "(I)I");
    CHECK(strstr(thrown(), "java.lang.NullPointerException") != NULL);
#if MG_DVM_JIT
    {
        mg_dvm_class *jc = mg_dvm_find_class("t/Jit");
        mg_dvm_method *store = jc ? mg_dvm_find_method(jc, "nullObjectStore", "(I)I", true) : NULL;
        CHECK(store && store->jit && mg_dvm_jit_entry(store->jit, 3));
    }
#endif
    /* A loop with a throw no turn reaches and its handler inside it: entered compiled at its head all the same. */
    {
        mg_dvm_class *jc = mg_dvm_find_class("t/Jit");
        mg_dvm_method *cold = jc ? mg_dvm_find_method(jc, "coldThrow", "(I)I", true) : NULL;
        A[0].i = 40;
        CHECK_INT(call("t/Jit", "coldThrow", "(I)I").i, 780);
        CHECK_STR(thrown(), "");
#if MG_DVM_JIT
        CHECK(cold && cold->jit && mg_dvm_jit_entry(cold->jit, 2));
#else
        (void)cold;
#endif
    }
    /* A negative index, and a null object, met by compiled loops: thrown as interpreted. */
    A[0].l = ints;
    call("t/Jit", "readDown", "([I)I");
    CHECK_STR(thrown(), "java.lang.ArrayIndexOutOfBoundsException: length=40; index=-1");
    {
        mg_jobj *points = jit_array("[Lt/JitPoint;", 6);
        CHECK(points != NULL);
        if (points) {
            for (i = 0; i < 6; i++)
                mg_dvm_ref_store(&points->u.oarr.v[i],
                                 i == 4 ? NULL : mg_dvm_new("t/JitPoint", "()V", NULL));
            A[0].l = points;
            call("t/Jit", "fieldOfNull", "([Lt/JitPoint;)I");
            CHECK_STR(thrown(), "java.lang.NullPointerException: Attempt to read from field 't/JitPoint.i' on a null object reference");
        }
    }
    /* Compiled, where the JIT has a back end. */
    c = mg_dvm_find_class("t/Jit");
#if MG_DVM_JIT
    {
        static const struct { const char *name, *sig; } compiled[] = {
            { "sum", "([I)I" }, { "fill", "([I[B[C[SI)I" }, { "mix", "(II)I" }, { "conditions", "(I)I" }, { "divideAll", "(I[I)I" },
            { "readTo", "([II)I" }, { "wideMoves", "(IJ)J" }, { "fields", "(I)I" }, { "callsInLoop", "(I)I" },
            { "callKinds", "(I)I" }, { "catchInLoop", "(I)I" }, { "deepCalls", "(I)I" }, { "longs", "(IJ)J" }, { "switches", "(I)I" },
            { "objects", "(I)I" }, { "storeFails", "(I)I" }, { "castFails", "(I)I" }, { "inlined", "(I)I" }, { "firstAbove", "([II)I" },
            { "floats", "(I)D" }, { "byCalls", "(IJ)J" }, { "intrinsics", "(Ljava/lang/String;)I" }, { "upperHalves", "(I)I" },
            { "bigFrame", "(IJ)J" }, { "readDown", "([I)I" }, { "fieldOfNull", "([Lt/JitPoint;)I" },
        };
        size_t k;
        for (k = 0; k < MG_COUNT(compiled); k++) {
            mg_dvm_method *m = c ? mg_dvm_find_method(c, compiled[k].name, compiled[k].sig, true) : NULL;
            CHECK(m && m->jit_state == 1 && m->jit);
            if (!m || !m->jit) say("  t.Jit.%s%s was not compiled", compiled[k].name, compiled[k].sig);
        }
    }
    /* A method without loops that compiled loops call, compiled for its calls: entered at its start, its return compiled. */
    {
        mg_dvm_class *ac = mg_dvm_find_class("t/Arith");
        mg_dvm_method *sum = ac ? mg_dvm_find_method(ac, "sum", "(II)I", true) : NULL;
        mg_dvm_method *minus = c ? mg_dvm_find_method(c, "minusOne", "(I)I", true) : NULL;
        CHECK(sum && sum->jit && mg_dvm_jit_entry(sum->jit, 0));
        CHECK(minus && minus->jit && mg_dvm_jit_entry(minus->jit, 0));
    }
    {
        mg_dvm_costs before, after;
        mg_dvm_thread_costs(&before);
        A[0].i = 7;
        CHECK_INT(call("t/Jit", "minusOne", "(I)I").i, -1);
        mg_dvm_thread_costs(&after);
        CHECK_INT(after.executed - before.executed, 0);
    }
    /*
     * Called from C now, the same method goes into its code at its start: none of its instructions interpreted (it began
     * interpreted, and ran so to its end).
     */
    {
        mg_dvm_costs k0, k1;
        mg_dvm_thread_costs(&k0);
        A[0].i = 7;
        CHECK_INT(call("t/Jit", "minusOne", "(I)I").i, -1);
        mg_dvm_thread_costs(&k1);
        CHECK_INT(k1.executed - k0.executed, 0);
    }
    /*
     * new String(char[]) in a compiled loop, done by the compiled call as the interpreter does it: the loop's hundred turns
     * run compiled (each handed the frame back at the constructor before, and turned in the interpreter to its jump back).
     */
    {
        mg_jobj *five = jit_array("[C", 5);
        mg_dvm_costs k0, k1;
        CHECK(five != NULL);
        if (five) {
            mg_dvm_thread_costs(&k0);
            A[0].l = five;
            CHECK_INT(call("t/Jit", "newStrings", "([C)I").i, 500);
            CHECK_STR(thrown(), "");
            mg_dvm_thread_costs(&k1);
            CHECK(k1.executed - k0.executed < 100);
            if (k1.executed - k0.executed >= 100) say("  t.Jit.newStrings: %u instructions interpreted", (unsigned)(k1.executed - k0.executed));
        }
    }
    /*
     * A method with a handler called from a compiled loop, the quick way (mg_dvm_jit_fast; the general way before, which
     * began it interpreted at pc 0 every call): its frame goes into its compiled code at its start.
     */
    {
        mg_dvm_costs k0, k1;
        mg_dvm_thread_costs(&k0);
        A[0].i = 200;
        CHECK_INT(call("t/Jit", "callsHandled", "(I)I").i, 19900);
        CHECK_STR(thrown(), "");
        mg_dvm_thread_costs(&k1);
        CHECK(k1.executed - k0.executed < 200);
        if (k1.executed - k0.executed >= 200) say("  t.Jit.callsHandled: %u instructions interpreted", (unsigned)(k1.executed - k0.executed));
    }
    /*
     * A method with handlers called the quick way from a compiled loop, whose code throws: what it catches itself caught by
     * the interpreter from where its code threw (t->throw_at), what it does not passed on to its caller's handler.
     */
    {
        const u64 general = g_dvm_calls_general, fast = g_dvm_calls_fast;
        i32 expect = 0, k;
        for (k = 0; k < 60; k++) expect += k % 3 == 0 ? -1 : k % 5 == 0 ? 1000 : k / (k % 3);
        A[0].i = 60;
        CHECK_INT(call("t/Jit", "callsThrowing", "(I)I").i, expect);
        CHECK_STR(thrown(), "");
#if MG_DVM_JIT
        /*
         * Fewer general calls than its 60 calls of throwsHandled, each of which went the general way before: those left are
         * the null object's 8 and what the 28 exceptions' constructors call (Throwable.fillInStackTrace, a virtual native:
         * 38 on the built-in java.lang, 10 on libcore under qemu-arm).
         */
        CHECK(g_dvm_calls_general - general < 60 && g_dvm_calls_fast - fast >= 50);
        if (g_dvm_calls_general - general >= 60 || g_dvm_calls_fast - fast < 50)
            say("  t.Jit.callsThrowing: %u calls the general way, %u the quick way", (unsigned)(g_dvm_calls_general - general),
                (unsigned)(g_dvm_calls_fast - fast));
#else
        (void)general;
        (void)fast;
#endif
    }
    /*
     * Natives and intrinsics a compiled loop's call sites name, called the direct way (mg_dvm_jit_direct): its 300 turns'
     * Math.floor, String.hashCode and equals and System.arraycopy, none of them the general way once the loop is compiled.
     */
    {
        const u64 general = g_dvm_calls_general, fast = g_dvm_calls_fast;
        A[0].l = mg_dvm_new_string("compiled code calls natives");
        A[1].i = 300;
        CHECK_INT(call("t/Jit", "directCalls", "(Ljava/lang/String;I)I").i, jit_direct_calls("compiled code calls natives", 300));
        CHECK_STR(thrown(), "");
#if MG_DVM_JIT
        CHECK(g_dvm_calls_general - general < 8 && g_dvm_calls_fast - fast >= 4 * 290);
        if (g_dvm_calls_general - general >= 8 || g_dvm_calls_fast - fast < 4 * 290)
            say("  t.Jit.directCalls: %u calls the general way, %u the quick or direct way", (unsigned)(g_dvm_calls_general - general),
                (unsigned)(g_dvm_calls_fast - fast));
#else
        (void)general;
        (void)fast;
#endif
    }
    /*
     * The measure of calls as the JIT has it (mg_dvm_jit.c, worth_entering): a loop whose turns are mostly a call of a
     * synchronized method with its handler, whose body runs in an interpreter loop of its own when compiled code calls it,
     * entered compiled where such a call costs no more than the interpreter's, and left to the interpreter where it does
     * (MG_DVM_JIT_CALL_WORK: x86 and x86-64). Run once interpreted first, so that its call is resolved when it is compiled,
     * as the JIT's own threshold's turns would have it.
     */
    {
        mg_dvm_method *mc = c ? mg_dvm_find_method(c, "mostlyCalls", "(I)I", true) : NULL;
        bool loop = false;
        u32 k;
        g_dvm_jit_call_work = MG_DVM_JIT_CALL_WORK;
        mg_dvm_jit_start(false, 0, false);
        A[0].i = 2;
        CHECK_INT(call("t/Jit", "mostlyCalls", "(I)I").i, 1);
        mg_dvm_jit_start(true, 1, false);
        A[0].i = 100;
        CHECK_INT(call("t/Jit", "mostlyCalls", "(I)I").i, 4950);
        for (k = 0; mc && mc->jit && k < mc->jit->nentries; k++) loop |= mc->jit->entries[k].pc != 0;
        CHECK(mc && loop == !MG_DVM_JIT_CALL_WORK);
    }
    /*
     * With the threshold above 1, a small method's code waits on the page being filled, interpreted meanwhile, until the
     * page is made executable: here once 200 ms have passed, at its next threshold's worth of calls. Where pages may be
     * writable and executable at once (mg_mem_rwx: here, and on phones that allow it), the page is so from its start and
     * the method has its code at once.
     */
    {
        mg_dvm_method *w = c ? mg_dvm_find_method(c, "waits", "(I)I", true) : NULL;
        mg_dvm_jit_start(true, 2, false);
        for (i = 0; i < 2; i++) {
            A[0].i = i;
            CHECK_INT(call("t/Jit", "callWaits", "(I)I").i, ((i + 1) * 3) ^ 5);
        }
        if (mg_mem_rwx()) CHECK(w && w->jit_state == 1 && w->jit);
        else CHECK(w && w->jit_state == 3 && !w->jit);
        mg_sleep_ns(250000000ull);
        for (i = 0; i < 2; i++) {
            A[0].i = i + 10;
            CHECK_INT(call("t/Jit", "callWaits", "(I)I").i, ((i + 11) * 3) ^ 5);
        }
        CHECK(w && w->jit_state == 1 && w->jit && mg_dvm_jit_entry(w->jit, 0));
    }
#else
    (void)c;
#endif
    g_dvm_jit_threshold = was;
    g_dvm_jit_call_work = MG_DVM_JIT_CALL_WORK;
}

/* ------------------------------------------------------------ the JIT's caches */

#if MG_DVM_JIT
/* The calls test_jit_cache makes of t.Jit's compiled loops, as test_jit makes them: fields, statics, objects, casts, calls of every kind, in place and by intrinsics. */
static void jit_cache_calls(void)
{
    i32 n = 300, k, ii = 0, total = 0, want, i;
    i8 b = 0;
    u16 ch = 0;
    i16 sh = 0;
    u8 z = 0;
    A[0].i = 300;
    A[1].i = 12345;
    CHECK_INT(call("t/Jit", "mix", "(II)I").i, jit_mix(300, 12345));
    for (k = 0; k < n; k++) {
        ii += k;
        b = (i8)(b + 7);
        ch = (u16)(ch + 1000);
        sh = (i16)(sh + 1000);
        z ^= 1;
        total += k;
    }
    A[0].i = n;
    CHECK_INT(call("t/Jit", "fields", "(I)I").i, ii + b + ch + sh + z + total);
    A[0].i = 200;
    CHECK_INT(call("t/Jit", "callKinds", "(I)I").i, jit_call_kinds(200));
    A[0].i = 3000;
    CHECK_INT(call("t/Jit", "deepCalls", "(I)I").i, 3000);
    A[0].i = 500;
    A[1].j = (i64)0x0123456789abcdefll;
    CHECK(call("t/Jit", "longs", "(IJ)J").j == jit_longs(500, (i64)0x0123456789abcdefll));
    A[0].i = 777;
    CHECK_INT(call("t/Jit", "switches", "(I)I").i, jit_switches(777));
    for (want = 0, i = 0; i < 100; i++) want += 3 + i + (i & 7);
    A[0].i = 100;
    CHECK_INT(call("t/Jit", "objects", "(I)I").i, want);
    A[0].i = 10;
    CHECK_INT(call("t/Jit", "castFails", "(I)I").i, 2005);
    A[0].i = 300;
    CHECK(call("t/Jit", "floats", "(I)D").d == jit_floats(300));
    A[0].i = 40;
    A[1].j = (i64)0x0123456789abcdefll;
    CHECK(call("t/Jit", "byCalls", "(IJ)J").j == jit_by_calls(40, (i64)0x0123456789abcdefll));
    A[0].l = mg_dvm_new_string("compiled code reads this string");
    CHECK_INT(call("t/Jit", "intrinsics", "(Ljava/lang/String;)I").i, jit_intrinsics("compiled code reads this string"));
    A[0].i = 120;
    CHECK_INT(call("t/Jit", "inlined", "(I)I").i, jit_inlined(120));
    A[0].i = 50;
    A[1].j = (i64)0x0123456789abcdefll;
    CHECK(call("t/Jit", "bigFrame", "(IJ)J").j == jit_big_frame(50, (i64)0x0123456789abcdefll));
    CHECK_STR(thrown(), "");
}

/* How many of jit_cache_calls' methods have code from where (MG_DVM_JIT_*), and how many have none. */
static void jit_cache_origins(u32 *compiled, u32 *cached, u32 *none)
{
    static const struct { const char *name, *sig; } ms[] = {
        { "mix", "(II)I" }, { "fields", "(I)I" }, { "callKinds", "(I)I" }, { "deepCalls", "(I)I" }, { "longs", "(IJ)J" }, { "switches", "(I)I" },
        { "objects", "(I)I" }, { "castFails", "(I)I" }, { "floats", "(I)D" }, { "byCalls", "(IJ)J" }, { "intrinsics", "(Ljava/lang/String;)I" },
        { "inlined", "(I)I" }, { "bigFrame", "(IJ)J" },
    };
    mg_dvm_class *c = mg_dvm_find_class("t/Jit");
    size_t k;
    *compiled = *cached = *none = 0;
    for (k = 0; k < MG_COUNT(ms); k++) {
        mg_dvm_method *m = c ? mg_dvm_find_method(c, ms[k].name, ms[k].sig, true) : NULL;
        if (!m || !m->jit) ++*none;
        else if (m->jit->origin == MG_DVM_JIT_COMPILED) ++*compiled;
        else ++*cached;
    }
}

/* The name of the framework's cache file in `dir` (framework-<isa>-<build>.jit), malloc'd; NULL when there is none. */
static MG_HOSTCB void jit_cache_name(const char *name, bool is_dir, void *user)
{
    char **found = (char **)user;
    size_t n = strlen(name);
    if (!is_dir && !strncmp(name, "framework-", 10) && n > 4 && !strcmp(name + n - 4, ".jit") && !*found) *found = mg_strdup(name);
}

/* The file's header as mg_dvm_jit_cache.c writes it: where its tables are, and its sum (a CRC-32 of the header with it 0 and of both tables). */
enum { JC_NDEX = 28, JC_NMETH = 32, JC_DEX_OFF = 40, JC_METH_OFF = 44, JC_DATA_OFF = 48, JC_CODE_OFF = 56, JC_CODE_SIZE = 60, JC_SUM = 68, JC_HEADER = 72, JC_DEX = 28, JC_METHOD = 48 };

static u32 jc_rd(const u8 *b, u32 at) { return mg_dvm_rd32(b + at); }
static void jc_wr(u8 *b, u32 at, u32 v)
{
    b[at] = (u8)v;
    b[at + 1] = (u8)(v >> 8);
    b[at + 2] = (u8)(v >> 16);
    b[at + 3] = (u8)(v >> 24);
}

/* The header's sum made again after the tables were changed. */
static void jc_resum(u8 *b)
{
    u32 sum;
    jc_wr(b, JC_SUM, 0);
    sum = (u32)crc32(0, b, JC_HEADER);
    sum = (u32)crc32(sum, b + jc_rd(b, JC_DEX_OFF), jc_rd(b, JC_NDEX) * JC_DEX);
    sum = (u32)crc32(sum, b + jc_rd(b, JC_METH_OFF), jc_rd(b, JC_NMETH) * JC_METHOD);
    jc_wr(b, JC_SUM, sum);
}

/* The file's bytes put in its place as the cache writes it, beside it and renamed over it: the file may be mapped still (Windows refuses to write one so). */
static bool jc_replace(const char *path, const u8 *b, size_t size)
{
    char *next = mg_sprintf("%s.next", path);
    bool ok = mg_file_write_all(next, b, size) && mg_path_rename(next, path, NULL);
    free(next);
    return ok;
}

/*
 * All compiled code forgotten, and the caches read again: the next run, as far as one process can be one. (Each reading
 * counts a start that has not got far yet, `starts`: removed first, so that only the step that means to finds three.)
 */
static void jit_cache_next_run(const char *starts)
{
    if (starts) mg_path_remove(starts, NULL);
    mg_dvm_jit_forget_all();
    mg_dvm_jit_start(true, 1, false);
}
#endif

/*
 * The JIT's caches (mg_dvm_jit_cache.c, docs/JIT.md "Kept between runs"): what test_jit compiled written to a cache, all
 * compiled code forgotten, and the cache read again -- the next run -- whose code then runs the same calls to the same
 * answers with nothing compiled anew, from the file's view and copied to the JIT's pages; then refused whole where the
 * file is damaged, another build's or the last three starts with it did not get far, and method by method where a
 * method's code is damaged or its DEX file is another.
 */
static void test_jit_cache(const char *scratch)
{
#if MG_DVM_JIT
    char *dir = mg_sprintf("%s/jit-cache", scratch), *name = NULL, *path = NULL, *starts;
    u32 was = g_dvm_jit_threshold, compiled, cached, none, c0, f0, a0, c1, f1, a1, i;
    mg_dvm_jit_cache_stats s0, s1;
    u8 *b;
    size_t size = 0;
    bool code_view = false;
    say("the JIT's caches: code kept between runs");
    g_dvm_jit_call_work = 0;
    mg_dvm_jit_cache_dirs(dir, NULL);
    mg_dvm_jit_start(true, 1, false);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    CHECK_INT(compiled, 13);
    /* Written: the framework's file (the fixtures are added before anything is the app's). */
    CHECK(mg_dvm_jit_cache_save("the tests"));
    mg_path_list(dir, jit_cache_name, &name, NULL);
    CHECK(name != NULL);
    if (!name) goto out;
    path = mg_sprintf("%s/%s", dir, name);
    starts = mg_sprintf("%s.starts", path);

    /* The next run: every one of those methods' code from the cache, run where the file's view has it, the same answers, nothing compiled. */
    mg_dvm_jit_cache_stats_get(&s0);
    mg_dvm_jit_counts(&c0, &f0, &a0);
    jit_cache_next_run(starts);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    mg_dvm_jit_counts(&c1, &f1, &a1);
    mg_dvm_jit_cache_stats_get(&s1);
    say("  the next run: %u of the methods' code from the cache, %u compiled; %u methods taken in all, %u compiled", (unsigned)cached, (unsigned)compiled,
        (unsigned)(f1 - f0), (unsigned)(c1 - c0));
    CHECK_INT(cached, 13);
    CHECK_INT(c1 - c0, 0);
    CHECK(f1 - f0 >= 13 && a1 == a0);
    CHECK_INT(s1.files - s0.files, 1);
    CHECK_INT(s1.refused - s0.refused, 0);

    /* And copied to the JIT's pages, as where a file's view may not run. */
    mg_dvm_jit_cache_test_copy(true);
    jit_cache_next_run(starts);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    CHECK_INT(cached, 13);
    mg_dvm_jit_cache_test_copy(false);

    /* Written again from code taken from it: the same methods, still good for a run after. */
    CHECK(mg_dvm_jit_cache_save("the tests, again"));
    jit_cache_next_run(starts);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    CHECK_INT(cached, 13);

    /*
     * The view's bytes no longer the file's as they were taken: the code run where the view has it changed under this run
     * (each method's last byte, written into the file where it lies; its way in and the sums as they were), as a phone's view
     * of a file replaced read other bytes once its pages had been out of memory (0.1.0.850). The caches written now leave
     * that code out and forget all code, which is then taken again where its record is whole -- none here -- or compiled:
     * the same answers, and nothing of it in a file. Without that check its bytes were written under sums made over them,
     * and the run after ran them. Only where the code runs from the file's view: where a view of a file may not run code
     * (iOS, mg_file_map_code), the cache's code is copied to the JIT's pages as it is read, and a file changed after that
     * is not what runs.
     */
    {
        size_t vsize = 0;
        void *view = mg_file_map_code(path, &vsize);
        if (view) mg_section_unmap(view, vsize);
        else say("  (the view's bytes changed under the run: left out, a file's view does not run code here -- mg_file_map_code)");
        code_view = view != NULL;
    }
    if (code_view) {
        size_t n = 0;
        u8 *f = mg_file_read_all(path, &n);
        mg_file *w = mg_file_open(path, MG_O_WRITE, NULL);
        u32 m, nmeth = f && n > JC_HEADER ? jc_rd(f, JC_NMETH) : 0;
        CHECK(f && w && nmeth >= 13);
        for (m = 0; f && w && m < nmeth; m++) {
            const u8 *rec = f + jc_rd(f, JC_METH_OFF) + m * JC_METHOD;
            u32 at = jc_rd(f, JC_CODE_OFF) + jc_rd(rec, 16) + jc_rd(rec, 20) - 1;
            u8 byte = (u8)(f[at] ^ 0x01);
            CHECK(mg_file_pwrite(w, &byte, 1, at, NULL) == 1);
        }
        if (w) mg_file_close(w);
        free(f);
        mg_dvm_jit_cache_stats_get(&s0);
        mg_dvm_jit_cache_save("the tests, the view changed");
        mg_dvm_jit_cache_stats_get(&s1);
        say("  the view's bytes changed under the run: %u methods' code found changed as the caches were written", (unsigned)(s1.changed - s0.changed));
        CHECK(s1.changed - s0.changed >= 13);
        jit_cache_origins(&compiled, &cached, &none);
        CHECK_INT(none, 13);
        jit_cache_calls();
        jit_cache_origins(&compiled, &cached, &none);
        mg_dvm_jit_cache_stats_get(&s0);
        CHECK_INT(compiled, 13);
        CHECK(s0.refused - s1.refused >= 13);
        /* Written: the code compiled now; the run after takes it. */
        CHECK(mg_dvm_jit_cache_save("the tests, after the view changed"));
        jit_cache_next_run(starts);
        jit_cache_calls();
        jit_cache_origins(&compiled, &cached, &none);
        CHECK_INT(cached, 13);
    }

    /*
     * Another build's: refused whole, and the methods compiled. (A framework's file is named by its build's key: the file is
     * put where the other build would look for it, framework-<isa>-<its key>.jit.)
     */
    mg_dvm_jit_cache_stats_get(&s0);
    {
        const char *dash = strrchr(path, '-');
        char *other = dash ? mg_sprintf("%.*s-%016llx.jit", (int)(dash - path), path, 0x1234567890abcdefull) : NULL;
        size_t n = 0;
        u8 *bytes = mg_file_read_all(path, &n);
        CHECK(other && bytes && mg_file_write_all(other, bytes, n));
        free(bytes);
        free(other);
    }
    mg_dvm_jit_cache_test_build(0x1234567890abcdefull);
    jit_cache_next_run(starts);
    mg_dvm_jit_cache_test_build(0);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    mg_dvm_jit_cache_stats_get(&s1);
    CHECK_INT(s1.files_refused - s0.files_refused, 1);
    CHECK_STR(s1.last_refusal, "another build of Megler wrote it");
    CHECK_INT(compiled, 13);

    /* Its tables damaged: refused whole. */
    b = mg_file_read_all(path, &size);
    CHECK(b && size > JC_HEADER);
    if (!b) goto out;
    b[jc_rd(b, JC_METH_OFF) + 4] ^= 0x40;
    CHECK(jc_replace(path, b, size));
    mg_dvm_jit_cache_stats_get(&s0);
    jit_cache_next_run(starts);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    mg_dvm_jit_cache_stats_get(&s1);
    CHECK_INT(s1.files_refused - s0.files_refused, 1);
    CHECK(!strncmp(s1.last_refusal, "it is damaged", 13));
    CHECK_INT(compiled, 13);

    /* Its code damaged, the tables whole: each method refused as it is taken, and compiled. */
    b[jc_rd(b, JC_METH_OFF) + 4] ^= 0x40;
    for (i = 0; i < jc_rd(b, JC_CODE_SIZE); i++) b[jc_rd(b, JC_CODE_OFF) + i] ^= 0x5A;
    CHECK(jc_replace(path, b, size));
    mg_dvm_jit_cache_stats_get(&s0);
    jit_cache_next_run(starts);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    mg_dvm_jit_cache_stats_get(&s1);
    CHECK_INT(s1.files_refused - s0.files_refused, 0);
    CHECK(s1.refused - s0.refused >= 13);
    CHECK_STR(s1.taken == s0.taken ? "none taken" : "some taken", "none taken");
    CHECK_INT(compiled, 13);

    /*
     * Its code zeros, each method's sum made again over them -- whole to every sum, as 0.1.0.850's phones had files whose code
     * ran into zeros at every start (Settings, the Play Store, WhatsApp): each method refused as it is taken, its code not
     * as compiled code is, and compiled; and a file written after has none of the zeros (carry_over leaves them).
     */
    {
        u8 *z = (u8 *)malloc(size);
        CHECK(z != NULL);
        if (z) {
            u32 m, nmeth;
            memcpy(z, b, size);
            for (i = 0; i < jc_rd(z, JC_CODE_SIZE); i++) z[jc_rd(z, JC_CODE_OFF) + i] = 0;
            nmeth = jc_rd(z, JC_NMETH);
            for (m = 0; m < nmeth; m++) {
                u8 *rec = z + jc_rd(z, JC_METH_OFF) + m * JC_METHOD;
                u32 code_at = jc_rd(rec, 16), code_size = jc_rd(rec, 20), data_at = jc_rd(rec, 24);
                u32 nentries = (u32)rec[28] | (u32)rec[29] << 8, nrefs = (u32)rec[30] | (u32)rec[31] << 8, sum;
                jc_wr(rec, 44, 0);
                sum = (u32)crc32(0, rec, JC_METHOD);
                sum = (u32)crc32(sum, z + jc_rd(z, JC_DATA_OFF) + data_at, nentries * 8u + nrefs * 12u);
                sum = (u32)crc32(sum, z + jc_rd(z, JC_CODE_OFF) + code_at, code_size);
                jc_wr(rec, 44, sum);
            }
            jc_resum(z);
            CHECK(jc_replace(path, z, size));
            mg_dvm_jit_cache_stats_get(&s0);
            jit_cache_next_run(starts);
            jit_cache_calls();
            jit_cache_origins(&compiled, &cached, &none);
            mg_dvm_jit_cache_stats_get(&s1);
            say("  its code zeros, each method's sum whole: %u refused, %u taken, %u compiled; the last refusal: %s", (unsigned)(s1.refused - s0.refused),
                (unsigned)(s1.taken - s0.taken), (unsigned)compiled, s1.last_refusal);
            CHECK_INT(s1.files_refused - s0.files_refused, 0);
            CHECK(s1.refused - s0.refused >= 13);
            CHECK_STR(s1.taken == s0.taken ? "none taken" : "some taken", "none taken");
            CHECK(strstr(s1.last_refusal, "its code is not as compiled code is") != NULL);
            CHECK_INT(compiled, 13);
            /* Written again: the code compiled now, none of the zeros; and the run after takes it. */
            CHECK(mg_dvm_jit_cache_save("the tests, after the zeros"));
            jit_cache_next_run(starts);
            jit_cache_calls();
            jit_cache_origins(&compiled, &cached, &none);
            CHECK_INT(cached, 13);
            free(z);
        }
    }

    /* Its DEX files another version of them (their checksums changed, the file's sum made again): nothing of it is any DEX file's here. */
    for (i = 0; i < jc_rd(b, JC_CODE_SIZE); i++) b[jc_rd(b, JC_CODE_OFF) + i] ^= 0x5A;
    for (i = 0; i < jc_rd(b, JC_NDEX); i++) b[jc_rd(b, JC_DEX_OFF) + i * JC_DEX + 20] ^= 1;
    jc_resum(b);
    CHECK(jc_replace(path, b, size));
    mg_dvm_jit_cache_stats_get(&s0);
    mg_dvm_jit_counts(&c0, &f0, &a0);
    jit_cache_next_run(starts);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    mg_dvm_jit_cache_stats_get(&s1);
    mg_dvm_jit_counts(&c1, &f1, &a1);
    CHECK_INT(s1.files - s0.files, 1);
    CHECK_INT(f1 - f0, 0);
    CHECK_INT(compiled, 13);

    /* Whole again, but the last three starts with it did not get far: not taken, and removed. */
    for (i = 0; i < jc_rd(b, JC_NDEX); i++) b[jc_rd(b, JC_DEX_OFF) + i * JC_DEX + 20] ^= 1;
    jc_resum(b);
    CHECK(jc_replace(path, b, size));
    CHECK(mg_file_write_all(starts, "3", 1));
    mg_dvm_jit_cache_stats_get(&s0);
    jit_cache_next_run(NULL);
    jit_cache_calls();
    jit_cache_origins(&compiled, &cached, &none);
    mg_dvm_jit_cache_stats_get(&s1);
    {
        mg_stat st;
        CHECK_INT(s1.files_refused - s0.files_refused, 1);
        CHECK(!mg_path_stat(path, &st, NULL));
        CHECK_INT(compiled, 13);
    }
    free(b);
    free(starts);
out:
    mg_dvm_jit_cache_dirs(NULL, NULL);
    mg_dvm_jit_start(true, 1, false);
    g_dvm_jit_threshold = was;
    g_dvm_jit_call_work = MG_DVM_JIT_CALL_WORK;
    free(path);
    free(name);
    free(dir);
#else
    (void)scratch;
#endif
}

/* ------------------------------------------------------------- two files */

static void test_two_files(void)
{
    say("a second DEX file");
    A[0].i = 40;
    A[1].i = 2;
    CHECK_INT(call("u/Other", "viaArith", "(II)I").i, 142);
    CHECK_INT(call("u/Other", "dup", "()I").i, 1);
    CHECK_STR(thrown(), "");
}

/* ------------------------------------------------------------------ main */

static bool add_fixtures(const char *fixtures)
{
    static bool added;
    char *path;
    bool ok = true;
    int i;
    if (added) return true;
    for (i = 0; i < 4; i++) {
        path = mg_sprintf("%s/%c.dex", fixtures, 'a' + i);
        if (!mg_dvm_add_dex_file(path)) ok = false;
        free(path);
    }
    added = true;
    return ok;
}

void mg_dvm_tests_bench(const char *fixtures, const char *android_root, int ms)
{
    static const int rounds = 20;
    u64 t0, t1;
    int i;
    i64 units;
    /* On libcore: the benchmark of mg_dvm_bench.c, whose items need java.util. */
    if (android_root) {
        mg_log_set_level(MG_LOG_ERROR);
        if (!mg_dvm_start_android(android_root)) {
            say("the runtime did not start on the Android root %s", android_root);
            return;
        }
        say("benchmark on libcore (%s, about %d ms an item)", mg_host_name(), ms);
        mg_dvm_bench_run(fixtures, ms);
        return;
    }
    if (!mg_dvm_start(NULL, 0) || !add_fixtures(fixtures)) {
        say("the runtime did not start, or its fixtures are not in %s", fixtures);
        return;
    }
    say("benchmark (%s)", mg_host_name());
    /* sumTo(n): four instructions a turn (if-lez, add-int/2addr, add-int/lit8, goto). */
    t0 = mg_time_monotonic_ns();
    for (i = 0; i < rounds; i++) {
        A[0].i = 5000000;
        call("t/Arith", "sumTo", "(I)I");
    }
    t1 = mg_time_monotonic_ns();
    units = (i64)rounds * 5000000 * 4;
    say("  a counting loop: %.0f million instructions a second", (double)units * 1000.0 / (double)(t1 - t0));
    /* fib(27): 832040 calls returning 0 or 1 and 832039 that add; about 13 instructions and one call each. */
    t0 = mg_time_monotonic_ns();
    A[0].i = 27;
    call("t/Arith", "fib", "(I)I");
    t1 = mg_time_monotonic_ns();
    say("  recursive calls: %.1f million calls a second", 317811.0 * 2 * 1000.0 / (double)(t1 - t0));
}

int mg_dvm_tests_run(const mg_dvm_test_config *config, mg_test_sink sink, void *user, int *checks)
{
    static bool ran;
    g_checks = g_failed = 0;
    g_sink = sink;
    g_sink_user = user;
    if (ran) {
        say("dalvik runtime: already tested in this process (it cannot be started twice)");
        *checks = 0;
        return 0;
    }
    ran = true;
    /*
     * The collector runs all through the tests, often (a budget of 1 MB), with its poison on: an object freed while something
     * still used it would read as 0xDB.
     */
    mg_dvm_gc_set_poison(true);
    mg_dvm_gc_set_min_budget(1u << 20);
    /*
     * And it compacts after every collection (mg_dvm_gc.c, "the compaction"), every arena below 95% in use emptied where there
     * is room: a reference it failed to rewrite, or an object it moved that something held where nothing is rewritten, would
     * read the old place, which the poison fills with 0xDB. MEGLER_GC_COMPACT set says otherwise.
     */
    if (!getenv("MEGLER_GC_COMPACT")) mg_dvm_gc_set_compact(2);
    /* Much of what is tested is refusal, and each refusal is a warning in the log: only errors are shown unless tracing is asked for. */
    mg_log_set_level(config->trace ? MG_LOG_INFO : MG_LOG_ERROR);
    say("dalvik runtime (%s, %u-bit registers, %u bytes of header to an object, %u registers to a frame)", mg_host_name(), (unsigned)(sizeof(mg_dvm_reg) * 8),
        (unsigned)MG_DVM_HEADER, (unsigned)((sizeof(mg_dvm_frame) + sizeof(mg_dvm_reg) - 1) / sizeof(mg_dvm_reg)));
    if (config->android_root) {
        /* On Android's own libcore: started, asked what only libcore can answer, and then given the same fixtures as the built-in java.lang. */
        u64 t0 = mg_time_monotonic_ns();
        size_t unresolved = mg_ld_unresolved_count();
        mg_dvm_stats at_start;
        CHECK(mg_dvm_start_android(config->android_root));
        /* libcore's own libraries, where they were loaded, found every function they import from the system's. */
        CHECK_INT(mg_ld_unresolved_count() - unresolved, 0);
        if (!g_failed) {
            g_libcore = true;
            mg_dvm_get_stats(&at_start);
            mg_dvm_set_trace(config->trace);
            test_libcore(config, mg_time_monotonic_ns() - t0, &at_start);
        }
    } else {
        CHECK(mg_dvm_start(NULL, 0));
    }
    CHECK(add_fixtures(config->fixtures));
    if (!g_failed && getenv("MG_DVM_TESTS_ONLY") && !strcmp(getenv("MG_DVM_TESTS_ONLY"), "gc")) {
        /* (MG_DVM_TESTS_ONLY=gc: the collector's tests alone, as its measurements are taken: mg_tests --dvm-only.) */
        mg_dvm_set_trace(config->trace);
        test_gc();
        mg_dvm_set_trace(0);
    } else if (!g_failed && getenv("MG_DVM_TESTS_ONLY") && !strcmp(getenv("MG_DVM_TESTS_ONLY"), "jit")) {
        mg_dvm_set_trace(config->trace);
        test_jit();
        mg_dvm_set_trace(0);
    } else if (!g_failed) {
        mg_dvm_set_trace(config->trace);
        test_ops();
        test_arith();
        test_jit();
        test_ops_jit();
        if (config->scratch) test_jit_cache(config->scratch);
        test_two_files();
        test_language();
        test_runtime(config->fixtures);
        if (config->scratch) test_lazy_dex(config->fixtures, config->scratch);
        test_scope_own(config->fixtures);
        test_gc();
        test_jni(config->guest_dir, config->fixtures);
        if (!g_libcore) test_d8(config->fixtures);            /* on libcore that program has been run already, with the other */
        if (config->apk) test_real_apk(config->apk);
        if (g_libcore) test_libcore_nio();
        if (g_libcore) test_libcore_link_all();
        /* (Last: from the first hook on, compiled code looks at hooks, and what was compiled before is forgotten.) */
        if (g_libcore) test_hooks(config->fixtures, config->guest_dir);
        mg_dvm_set_trace(0);
    } else {
        say("  (the fixtures are made by tools/build-dvm-fixtures.sh and looked for in %s)", config->fixtures);
    }
    mg_log_set_level(MG_LOG_INFO);
    *checks = g_checks;
    return g_failed;
}
