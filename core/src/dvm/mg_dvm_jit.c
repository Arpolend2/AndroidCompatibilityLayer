/*
 * The JIT: a method's bytecode compiled to machine code once its loops are hot (docs/JIT.md).
 *
 * The code works on the frame's own registers, in memory, as the interpreter does: one machine register holds their
 * address throughout, every instruction loads what it reads from them and stores what it writes, so that at any
 * instruction the code can stop and hand the frame back -- "go on at this pc" -- and the interpreter goes on with nothing
 * to rebuild. Whatever the compiler does not do (exceptions, the rarer instructions) is such a hand-back, an exit, and so
 * is anything that would throw: a null or an index out of bounds sends the frame back to the instruction that throws, and
 * the interpreter throws it. A call is made through mg_dvm_jit_invoke (mg_dvm_interp.c), which does it as the interpreter
 * would and keeps its result for the move-result after it; one that throws sends the frame back with the exception pending.
 * No safepoints: the collector stops threads from outside and reads their registers and stacks conservatively, and moves
 * nothing (mg_dvm_gc.c).
 *
 * Entered from the interpreter's plain loop at a jump back (mg_dvm_jit_back), at the head of a loop compiled whole, and at a
 * method's start when it is called, from the interpreter or from compiled code, if the code there does some work before it
 * hands anything back. A jump back in the code looks at g_dvm.slow first and hands the frame back at the target when
 * anything watches the instructions (the watched loop runs then). Returns are compiled: the interpreter, or the compiled
 * call, ends the call with the value the code leaves.
 *
 *   int code(mg_dvm_jit_ctx *ctx, const void *entry)
 *     returns 0 with ctx->pc where the interpreter goes on, 1 with ctx->pc where the exception pending was thrown, 2 with
 *     the method's value in ctx->result.
 *
 * This file is the front end, which every processor shares: the walk over the bytecode, what is compiled and what is
 * handed back, branches and their targets, the code's memory and its publishing. What each instruction becomes is a back
 * end's (the emit_* functions, and the branches they write): Thumb-2 on 32-bit ARM, the phone and the ARM tests under
 * qemu-arm (mg_dvm_jit_thumb2.h); A64 on ARM64, desktop Windows on a Snapdragon and the arm64 tests under qemu-aarch64
 * (mg_dvm_jit_a64.h); x86-64 under System V and 32-bit x86 under i386's cdecl where the core is of Android's ABI, desktop
 * Windows' core and the Linux tests (mg_dvm_jit_x86.h). Where there is no back end (MG_DVM_JIT), nothing is compiled.
 *
 * The code holds no address of the process's: what it reaches beyond the frame it loads from a table of its own ("the
 * table" below), so that the same bytes run in a later run's process, kept between runs by mg_dvm_jit_cache.c.
 */
#include "mg_dvm_internal.h"
#include "../mg_core.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

u32 g_dvm_jit_threshold;
u32 g_dvm_jit_call_work = MG_DVM_JIT_CALL_WORK;
u32 g_dvm_jit_in_place;
static bool g_jit_trace;
static volatile i32 g_jit_methods, g_jit_refused;
static u64 g_code_bytes, g_page_bytes;  /* the code compiled, and the pages committed for it (under g_jit_lock) */
/* What compiling took (under g_jit_lock, as compile is): methods tried, the host's ticks in all, and the longest. */
static u32 g_compiles;
static u64 g_compile_ticks, g_compile_longest;

void mg_dvm_jit_counts(u32 *compiled, u32 *from_framework, u32 *from_app)
{
    mg_dvm_jit_stats j;
    mg_dvm_jit_census(&j);
    *compiled = j.compiled;
    *from_framework = j.from_framework;
    *from_app = j.from_app;
}

#if MG_DVM_JIT

static mg_lock g_jit_lock = MG_LOCK_NAMED("the JIT's lock");
/* Under g_jit_lock: methods whose code came from the framework's cache and from the app's, methods compiled, the host's ticks taking took. */
static u32 g_jit_from[2], g_jit_compiled, g_unbound_taken, g_rebound;
static u64 g_take_ticks;

/* An array's elements and length are where they are whichever kind it is: one load each in the code. */
typedef char jit_array_data_same[offsetof(mg_jobj, u.arr.data) == offsetof(mg_jobj, u.oarr.v) ? 1 : -1];
typedef char jit_array_len_same[offsetof(mg_jobj, u.arr.len) == offsetof(mg_jobj, u.oarr.len) ? 1 : -1];

/* ------------------------------------------------------------------ the emitter */

/* What the code is written in units of: Thumb-2's halfwords, A64's words, x86's bytes. */
#if MG_ARCH_ARM32
typedef u16 jit_unit;
#elif MG_ARCH_ARM64
typedef u32 jit_unit;
#else
typedef u8 jit_unit;
#endif
/* How many entries a method's table may have: as far as a load from it reaches (Thumb-2's LDR.W, an offset of 12 bits). */
#define JIT_MAX_REFS (MG_ARCH_ARM32 ? 1024u : 4096u)

typedef struct fixup {
    u32 at;                            /* the branch's first unit */
    u32 pc;                            /* what it goes to: a pc's code, its exit or its jump back */
    u8 kind, cond;                     /* FIX_*; the condition (C_AL: always) */
} fixup;

/*
 * To a pc's code, its exit, its jump back's check, the way out; for a call that threw, its pc's throw and the way out with
 * it; and the way out of a return.
 */
enum { FIX_CODE, FIX_EXIT, FIX_BACK, FIX_EPILOGUE, FIX_THROW, FIX_THROW_EPILOGUE, FIX_RETURN };
/* A branch's condition, as ARM numbers them; a back end for another processor turns them into its own. */
enum { C_EQ = 0, C_NE = 1, C_HS = 2, C_LO = 3, C_MI = 4, C_PL = 5, C_HI = 8, C_GE = 10, C_LT = 11, C_GT = 12, C_LE = 13, C_AL = 14 };

typedef struct emitter {
    jit_unit *b;
    u32 n, cap;
    fixup *fx;
    u32 nfx, capfx;
    u32 in_place;                      /* calls of trivial methods done in the code (inline_call) */
    bool failed;
    bool dear;                         /* the instruction just compiled is a call that costs more compiled (dear_call) */
    /* The method compiled, and its table as it grows: each entry's record and its value now (ref). */
    const mg_dvm_method *m;
    mg_dvm_jit_ref *refs;
    mg_addr *vals;
    u32 nrefs, caprefs;
} emitter;

static void put_unit(emitter *e, u32 u)
{
    if (e->n == e->cap) {
        u32 cap = e->cap ? e->cap * 2 : 1024;
        jit_unit *b = (jit_unit *)realloc(e->b, sizeof(jit_unit) * cap);
        if (!b) { e->failed = true; return; }
        e->b = b;
        e->cap = cap;
    }
    e->b[e->n++] = (jit_unit)u;
}

/*
 * The back end's: how many units a branch on that condition takes (its place is kept until the target is known), and the
 * branch at unit `at` to unit `to` written there -- false when it does not reach.
 */
static u32 branch_units(u8 cond);
static bool put_branch(jit_unit *b, u32 at, u32 to, u8 cond);

static void branch_space(emitter *e, u8 cond)
{
    u32 k, n = branch_units(cond);
    for (k = 0; k < n; k++) put_unit(e, 0);
}

static void fix(emitter *e, u8 kind, u32 pc, u8 cond)
{
    if (e->nfx == e->capfx) {
        u32 cap = e->capfx ? e->capfx * 2 : 256;
        fixup *f = (fixup *)realloc(e->fx, sizeof(fixup) * cap);
        if (!f) { e->failed = true; return; }
        e->fx = f;
        e->capfx = cap;
    }
    e->fx[e->nfx].at = e->n;
    e->fx[e->nfx].pc = pc;
    e->fx[e->nfx].kind = kind;
    e->fx[e->nfx].cond = cond;
    e->nfx++;
    branch_space(e, cond);             /* the branch, written once its target is known */
}

/* A branch inside one instruction's code: its place kept, and written with its condition once its label is reached (local_to). */
static u32 local_branch(emitter *e, u8 cond)
{
    u32 at = e->n;
    branch_space(e, cond);
    return at;
}
static void local_to(emitter *e, u32 at, u8 cond)
{
    if (!e->failed && !put_branch(e->b, at, e->n, cond)) e->failed = true;
}

/* ------------------------------------------------------------------ what the front end asks of a back end */

/* The data processing of int arithmetic, rd = rn op rm (RSB: rm - rn). */
enum { OP_ADD, OP_SUB, OP_RSB, OP_MUL, OP_DIV, OP_REM, OP_AND, OP_OR, OP_XOR, OP_SHL, OP_SHR, OP_USHR };

/*
 * What an iget, iput, sget, sput, aget or aput moves, and a getter or a setter done in place: an int (or a float's bits),
 * a boolean, a byte, a char, a short (the five as Thumb-2's loads and stores of them are numbered), a long or a double, a
 * reference.
 */
enum { T_INT, T_BOOLEAN, T_BYTE, T_CHAR, T_SHORT, T_WIDE, T_OBJECT };

/* The condition of if-eq, if-ne, if-lt, if-ge, if-gt, if-le (and of their -z forms), from 0 on. */
static u8 if_cond(u32 op)
{
    static const u8 conds[] = { C_EQ, C_NE, C_LT, C_GE, C_GT, C_LE };
    return conds[op];
}

/*
 * A call done in the code (inline_call): the method the invoke names, its kind, its arguments' registers (the object's
 * first) and how many; the intrinsic, or the trivial shape with its field and what that moves (T_*) at `off` in the object
 * (0: a static getter's slot); and the checks before it -- the method's hook mark, the object's class's vtable slot, the
 * object's having the field's slot. Each that fails goes by mg_dvm_jit_invoke.
 */
typedef struct inline_plan {
    const mg_dvm_method *target;
    int kind;
    u32 count, self, value;
    u8 intrinsic;
    u32 shape;
    const mg_dvm_field *fld;
    int type;
    u32 off;
    bool hooks, vtab, slots;
    /*
     * The table's entries the code reads (ref): the method; its field's slot (~0 where the plan no longer holds); its
     * static field's address (0 likewise). `guard`: none of the checks above stands for the plan's still holding, so the
     * code looks at the method's entry first (0: the general way).
     */
    u32 t_method, t_slot, t_static;
    bool guard;
} inline_plan;

/* What each of iget..iget-short moves; and iput.., sget.., sput.., aget.., aput.. in the same order. */
static const u8 k_field_type[7] = { T_INT, T_WIDE, T_OBJECT, T_BOOLEAN, T_BYTE, T_CHAR, T_SHORT };

/* ------------------------------------------------------------------ the table */

/*
 * Compiled code holds no address of this process's and nothing else that a later run's may not have: what it reaches
 * beyond the frame it loads from its table, which a register holds while it runs (ctx->table: r6, x22, r14; x86 reads it
 * from the context), each entry a record of what it is (mg_dvm_jit_ref) beside its value now. So the same bytes run in any
 * process, wherever they are, once the table is filled for it (bind_ref): the code is kept between runs (mg_dvm_jit_cache.c,
 * docs/JIT.md "Kept between runs"). An entry that cannot be had (yet) holds what makes the code hand the frame back where it
 * reads it, or go the general way: a string not made, a static field's class not initialised, a call's method not resolved,
 * an in-place call whose plan no longer holds.
 *
 *   JIT_REF_FN      a runtime function the code calls (FN_*), `idx` its number
 *   JIT_REF_STRING  const-string's string, `idx` its index: 0 not made yet (the code hands the frame back)
 *   JIT_REF_CLASS   check-cast's and instance-of's class, `idx` its type's index: 0 not resolved (the runtime's way)
 *   JIT_REF_IFIELD  iget's and iput's slot, `idx` the field's index, `want` its slot (or JIT_SLOT_ANY): ~0 not resolved or not
 *                   that slot (back)
 *   JIT_REF_SFIELD  sget's and sput's slot's address, `idx` the field's index: 0 not resolved or not initialised (back)
 *   JIT_REF_FAST    a call the quick way's method, `idx` the invoke's pc, `want` its kind and registers (with JIT_FAST_NATIVE
 *                   for a native method or an intrinsic called the direct way): 0 the general way
 *   JIT_REF_INLINE  a call done in place, `idx` the invoke's pc, `want` its plan's hash, `use` which value: 0 the general way
 */
enum { JIT_REF_FN, JIT_REF_STRING, JIT_REF_CLASS, JIT_REF_IFIELD, JIT_REF_SFIELD, JIT_REF_FAST, JIT_REF_INLINE, JIT_REF_KINDS };
enum { USE_METHOD, USE_SLOT, USE_STATIC };
/* JIT_REF_IFIELD's want for a field not resolved as the code was compiled: whichever slot it has, which the code reads from the table. */
#define JIT_SLOT_ANY 0xFFFFFFFFu
/* The runtime's functions the code calls: those of the interpreter's that do what the code does not, and the back ends' own. */
enum {
    FN_INVOKE, FN_OP, FN_FAST, FN_DIV_INT, FN_REM_INT, FN_DIV_LONG, FN_REM_LONG, FN_REM_FLOAT, FN_REM_DOUBLE, FN_LONG_TO_FLOAT,
    FN_LONG_TO_DOUBLE, FN_DOUBLE_TO_LONG, FN_FLOAT_TO_LONG, FN_FP_REMAINDER, FN_DIRECT, FN_COUNT
};
/* JIT_REF_FAST's want for a call of a native method or an intrinsic the direct way (mg_dvm_jit_direct): a bit DVM_FAST_* leave free. */
#define JIT_FAST_NATIVE 0x40000000u
/* The back end's: the address of function FN_*; 0 for one it has not got. */
static mg_addr jit_fn(u32 id);

/* bind_ref's answers: the value is had; it is not yet (looked for again later: mg_dvm_jit_rebind); it never will be here. */
enum { BIND_OK, BIND_LATER, BIND_NEVER };

/* An app hooks methods (mg_dvm_hook.c, mg_dvm_jit_hooks_on): a call done in place looks at its method's mark first (inline_call). */
static volatile bool g_jit_hooks;
/* Calls into compiled code go the quick way where they can, unless the flag no-fast-calls says not (once, under g_jit_lock or before any code). */
static int g_fast_calls = -1;
static bool fast_calls(void)
{
    if (g_fast_calls < 0) {
        g_fast_calls = !mg_flag("no-fast-calls");
        mg_info("jit: %s", g_fast_calls ? "calls into compiled code go the quick way where they can (mg_dvm_jit_fast)"
                                        : "the flag no-fast-calls: every call goes the general way");
    }
    return g_fast_calls > 0;
}

/* Whether the instruction at pc is an invoke this file compiles (not a polymorphic or custom one). */
static bool is_invoke(const mg_dvm_method *m, u32 pc)
{
    u32 op;
    if (!m->insns || pc + 3 > m->ninsns) return false;
    op = m->insns[pc] & 0xFF;
    return (op >= 0x6e && op <= 0x72) || (op >= 0x74 && op <= 0x78);
}

/* A method called the direct way (mg_dvm_jit_direct): an intrinsic, or a native method. */
static bool direct_target(const mg_dvm_method *ref) { return ref->intrinsic || (!ref->insns && (ref->flags & DVM_ACC_NATIVE)); }

/*
 * How an invoke may go the quick way (fast_invoke): the method it names, resolved by now, and the kind of call (DVM_FAST_*)
 * with its registers packed into *desc, or 9 for none. A static or direct call, or a virtual one of a method nothing
 * overrides (final, or of a final class), names the method itself; another virtual call, or an interface call, the one to
 * look up by the object's class. Not for invoke-super, a String constructor (new String's result replaces the object), a
 * static method of a class not initialised by now (9 for the time being). `direct`: the same for a call the direct way,
 * of a native method or an intrinsic the invoke names itself (direct_target), never one looked up by the object's class.
 */
static u32 fast_kind(const mg_dvm_method *m, u32 pc, const mg_dvm_method **out, u32 *desc_out, bool direct)
{
    const u16 *insns = m->insns;
    mg_dvm_dex *d = m->cls->dex;
    u16 w = insns[pc];
    u32 op = w & 0xFF, idx = insns[pc + 1], count, desc, kind;
    bool range = op >= 0x74;
    int ik = (int)(op - (range ? 0x74u : 0x6eu));
    const mg_dvm_method *ref = mg_dvm_cached_method(d, idx);
    *out = ref;
    if (!ref || ((ref->flags & DVM_ACC_STATIC) != 0) != (ik == DVM_INVOKE_STATIC)) return 9;
    switch (ik) {
    case DVM_INVOKE_STATIC:
        kind = (direct ? direct_target(ref) : ref->insns != NULL) && ref->cls->state == DVM_CS_INITIALIZED ? DVM_FAST_STATIC : 9;
        break;
    case DVM_INVOKE_DIRECT:
        kind = (direct ? direct_target(ref) : ref->insns != NULL) && ref->cls != g_dvm.c_string ? DVM_FAST_DIRECT : 9;
        break;
    case DVM_INVOKE_VIRTUAL:
        if (ref->cls->flags & DVM_ACC_INTERFACE) kind = 9;
        else if ((ref->flags | ref->cls->flags) & DVM_ACC_FINAL) kind = (direct ? direct_target(ref) : ref->insns != NULL) ? DVM_FAST_DIRECT : 9;
        else kind = !direct && ref->vidx >= 0 ? DVM_FAST_VIRTUAL : 9;
        break;
    case DVM_INVOKE_INTERFACE:
        kind = !direct && (ref->cls->flags & DVM_ACC_INTERFACE) ? DVM_FAST_INTERFACE : 9;
        break;
    default:                                                     /* super */
        kind = 9;
        break;
    }
    if (range) {
        count = (u32)w >> 8;
        desc = DVM_FAST_RANGE | (count << 16) | insns[pc + 2];
    } else {
        count = (u32)w >> 12;
        desc = insns[pc + 2] | ((((u32)w >> 8) & 0xFu) << 16) | (count << 20);
    }
    if (kind == 9 || count > (range ? 255u : 5u) || (kind != DVM_FAST_STATIC && !count)) return 9;
    *desc_out = desc;
    return kind;
}

/*
 * A call of a method whose whole body is trivial (mg_dvm_interp.c, "trivial methods": empty, a constant returned, a getter,
 * a setter, a static getter), or of an intrinsic that is a few instructions, planned to be done in the code (inline_call):
 * the method the invoke names, which the interpreter's calls resolved, and its shape, which its first call found. False
 * when it is not such a call -- a hooked method's neither (mg_dvm_hook.c).
 */
static bool plan_inline(const mg_dvm_method *m, u32 pc, inline_plan *p)
{
    const u16 *insns = m->insns;
    mg_dvm_dex *d = m->cls->dex;
    u16 w = insns[pc];
    u32 op = w & 0xFF, idx = insns[pc + 1], sop;
    bool range = op >= 0x74;
    memset(p, 0, sizeof(*p));
    p->kind = (int)(op - (range ? 0x74u : 0x6eu));
    if (p->kind != DVM_INVOKE_VIRTUAL && p->kind != DVM_INVOKE_DIRECT && p->kind != DVM_INVOKE_STATIC) return false;
    if (range) {
        p->count = (u32)w >> 8;
        p->self = insns[pc + 2];
        p->value = p->self + 1;
    } else {
        p->count = (u32)w >> 12;
        p->self = insns[pc + 2] & 0xFu;
        p->value = ((u32)insns[pc + 2] >> 4) & 0xFu;
    }
    p->target = mg_dvm_cached_method(d, idx);
    if (!p->target || ((p->target->flags & DVM_ACC_STATIC) != 0) != (p->kind == DVM_INVOKE_STATIC)) return false;
    if ((p->target->cls->flags & DVM_ACC_INTERFACE) || p->target->stub || p->target->hooked) return false;
    if (p->kind == DVM_INVOKE_STATIC ? p->target->cls->state != DVM_CS_INITIALIZED : !p->count) return false;
    p->intrinsic = p->target->intrinsic;
    p->shape = p->target->shape;
    sop = SHAPE_OP(p->shape);
    if (p->intrinsic) {
        u8 id = p->intrinsic;
        if (id != INTR_STRING_LENGTH && id != INTR_STRING_ISEMPTY && id != INTR_STRING_CHARAT && id != INTR_MIN_I && id != INTR_MAX_I
            && id != INTR_ABS_I && id != INTR_SQRT && id != INTR_REFERENT)
            return false;
        if (id == INTR_REFERENT && (g_dvm_referent_slot == ~0u || (u32)MG_DVM_HEADER + g_dvm_referent_slot * (u32)sizeof(mg_jvalue) + 4 >= 4096))
            return false;
        if ((id == INTR_STRING_CHARAT || id == INTR_MIN_I || id == INTR_MAX_I || id == INTR_SQRT) && p->count < 2) return false;
        if (id == INTR_ABS_I && p->count < 1) return false;
    } else if (!p->target->insns) {
        return false;
    } else switch (SHAPE_OF(p->shape)) {
    case SHAPE_EMPTY: case SHAPE_CONST: break;
    case SHAPE_STATIC_GETTER:
        p->fld = p->target->shape_field;
        if (!p->fld || p->fld->cls->state != DVM_CS_INITIALIZED || !p->fld->cls->statics) return false;
        p->type = k_field_type[sop - 0x60];
        break;
    case SHAPE_GETTER: case SHAPE_SETTER:
        p->fld = p->target->shape_field;
        if (!p->fld || p->fld->slot > 0xFFFF || (SHAPE_OF(p->shape) == SHAPE_SETTER && p->count < 2)) return false;
        p->off = (u32)MG_DVM_HEADER + p->fld->slot * (u32)sizeof(mg_jvalue);
        if (p->off + 4 >= 4096) return false;
        p->type = k_field_type[sop - (SHAPE_OF(p->shape) == SHAPE_SETTER ? 0x59 : 0x52)];
        if (SHAPE_OF(p->shape) == SHAPE_SETTER && p->type == T_OBJECT) return false;
        break;
    default: return false;
    }
    p->hooks = g_jit_hooks;
    /* (Not for a final method, or one of a final class such as String: nothing can override it.) */
    p->vtab = p->kind == DVM_INVOKE_VIRTUAL && p->target->vidx >= 0 && !((p->target->flags | p->target->cls->flags) & DVM_ACC_FINAL);
    p->slots = !p->intrinsic && p->fld && SHAPE_OF(p->shape) != SHAPE_STATIC_GETTER;
    p->guard = !p->hooks && !p->vtab && !p->slots && (p->intrinsic || SHAPE_OF(p->shape) != SHAPE_STATIC_GETTER);
    return true;
}

static u32 fnv(u32 h, u32 v)
{
    u32 k;
    for (k = 0; k < 4; k++) h = (h ^ ((v >> (8 * k)) & 0xFFu)) * 16777619u;
    return h;
}

/* What the code of an in-place call took of its plan: what a later run's plan must be to use that code (JIT_REF_INLINE's `want`). */
static u32 plan_hash(const inline_plan *p)
{
    u32 h = 2166136261u;
    h = fnv(h, (u32)p->kind);
    h = fnv(h, p->count | p->self << 8 | p->value << 16);
    h = fnv(h, p->intrinsic);
    h = fnv(h, p->intrinsic ? 0 : p->shape);
    h = fnv(h, (u32)p->type | p->off << 8);
    h = fnv(h, p->fld ? p->fld->slot : ~0u);
    h = fnv(h, (p->hooks ? 1u : 0u) | (p->vtab ? 2u : 0u) | (p->slots ? 4u : 0u) | (p->guard ? 8u : 0u));
    h = fnv(h, p->vtab ? (u32)p->target->vidx : 0);
    h = fnv(h, p->intrinsic == INTR_REFERENT ? g_dvm_referent_slot : 0);
    return h;
}

/*
 * The value of a table entry for m's code as things are now (*v), from its record: BIND_OK; BIND_LATER, with *v the value
 * that makes the code hand back or go the general way, where what it names is not resolved or not initialised yet; and
 * BIND_NEVER where it never will be here -- a function this processor's code has not got, which the code cannot do without
 * (mg_dvm_jit_install refuses it), or a field, a call or a plan other than the code was made for, which it hands back or
 * goes the general way at for good. Reads the runtime's tables and resolves, loads and initialises nothing.
 */
static int bind_ref(const mg_dvm_method *m, const mg_dvm_jit_ref *r, mg_addr *v)
{
    mg_dvm_dex *d = m->cls->dex;
    *v = 0;
    switch (r->kind) {
    case JIT_REF_FN:
        *v = r->idx < FN_COUNT ? jit_fn(r->idx) : 0;
        return *v ? BIND_OK : BIND_NEVER;
    case JIT_REF_STRING: {
        mg_jobj *s = mg_dvm_cached_string(d, r->idx);
        if (r->idx >= d->nstr) return BIND_NEVER;
        *v = (mg_addr)s;
        return s ? BIND_OK : BIND_LATER;
    }
    case JIT_REF_CLASS: {
        mg_dvm_class *c = mg_dvm_cached_type(d, r->idx);
        if (r->idx >= d->ntype) return BIND_NEVER;
        *v = (mg_addr)c;
        return c ? BIND_OK : BIND_LATER;
    }
    case JIT_REF_IFIELD: {
        const mg_dvm_field *fld = mg_dvm_cached_field(d, r->idx);
        *v = ~(mg_addr)0;
        if (r->idx >= d->nfield) return BIND_NEVER;
        if (!fld) return BIND_LATER;
        if ((fld->flags & DVM_ACC_STATIC) || (fld->slot != r->want && r->want != JIT_SLOT_ANY) || fld->slot > 0xFFFF) return BIND_NEVER;
        *v = fld->slot;
        return BIND_OK;
    }
    case JIT_REF_SFIELD: {
        const mg_dvm_field *fld = mg_dvm_cached_field(d, r->idx);
        if (r->idx >= d->nfield) return BIND_NEVER;
        if (!fld) return BIND_LATER;
        if (!(fld->flags & DVM_ACC_STATIC)) return BIND_NEVER;
        if (fld->cls->state != DVM_CS_INITIALIZED || !fld->cls->statics) return BIND_LATER;
        *v = (mg_addr)&fld->cls->statics[fld->slot];
        return BIND_OK;
    }
    case JIT_REF_FAST: {
        const mg_dvm_method *ref = NULL;
        const u32 native = r->want & JIT_FAST_NATIVE;
        u32 desc = 0, kind;
        if (!is_invoke(m, r->idx)) return BIND_NEVER;
        kind = fast_kind(m, r->idx, &ref, &desc, native != 0);
        if (kind == 9) return BIND_LATER;
        /* (Code made for a virtual call before its method was resolved calls a final one by its vtable slot all the same.) */
        if (!native && kind == DVM_FAST_DIRECT && (r->want >> 28 & 3u) == DVM_FAST_VIRTUAL && ref->vidx >= 0 && (desc | (u32)DVM_FAST_VIRTUAL << 28) == r->want)
            kind = DVM_FAST_VIRTUAL;
        if ((desc | kind << 28 | native) != r->want) return BIND_NEVER;
        *v = (mg_addr)ref;
        return BIND_OK;
    }
    case JIT_REF_INLINE: {
        inline_plan p;
        if (r->use == USE_SLOT) *v = ~(mg_addr)0;
        if (!is_invoke(m, r->idx)) return BIND_NEVER;
        if (!plan_inline(m, r->idx, &p)) return BIND_LATER;
        if (plan_hash(&p) != r->want) return BIND_NEVER;
        if (r->use == USE_METHOD) *v = (mg_addr)p.target;
        else if (r->use == USE_SLOT && p.fld) *v = p.fld->slot;
        else if (r->use == USE_STATIC && p.fld && SHAPE_OF(p.shape) == SHAPE_STATIC_GETTER) *v = (mg_addr)&p.fld->cls->statics[p.fld->slot];
        else return BIND_NEVER;
        return BIND_OK;
    }
    default:
        return BIND_NEVER;
    }
}

/*
 * The table's entry for what the code is about to read (one entry for each, however often it is read), its value as the
 * runtime has it now. Its number, for the back end's load from the table.
 */
static u32 table_ref(emitter *e, u8 kind, u8 use, u32 idx, u32 want)
{
    mg_dvm_jit_ref r;
    u32 i;
    mg_addr v;
    for (i = 0; i < e->nrefs; i++)
        if (e->refs[i].kind == kind && e->refs[i].use == use && e->refs[i].idx == idx && e->refs[i].want == want) return i;
    /* (As far as the back end's loads from the table reach.) */
    if (e->nrefs >= JIT_MAX_REFS) {
        e->failed = true;
        return 0;
    }
    if (e->nrefs == e->caprefs) {
        u32 cap = e->caprefs ? e->caprefs * 2 : 32;
        mg_dvm_jit_ref *rs = (mg_dvm_jit_ref *)realloc(e->refs, sizeof(*rs) * cap);
        mg_addr *vs = rs ? (mg_addr *)realloc(e->vals, sizeof(*vs) * cap) : NULL;
        if (rs) e->refs = rs;
        if (!rs || !vs) {
            e->failed = true;
            return 0;
        }
        e->vals = vs;
        e->caprefs = cap;
    }
    memset(&r, 0, sizeof(r));
    r.kind = kind;
    r.use = use;
    r.idx = idx;
    r.want = want;
    /* (What the compiler just found, so BIND_OK: a function this back end calls has an address.) */
    if (bind_ref(e->m, &r, &v) == BIND_NEVER && kind == JIT_REF_FN) e->failed = true;
    e->refs[e->nrefs] = r;
    e->vals[e->nrefs] = v;
    return e->nrefs++;
}

#if MG_ARCH_ARM32
#include "mg_dvm_jit_thumb2.h"
#elif MG_ARCH_ARM64
#include "mg_dvm_jit_a64.h"
#else
#include "mg_dvm_jit_x86.h"
#endif

/* ------------------------------------------------------------------ the compiler */

static int bin_op(u32 code)
{
    static const signed char ops[] = { OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_REM, OP_AND, OP_OR, OP_XOR, OP_SHL, OP_SHR, OP_USHR };
    return code < 11 ? ops[code] : -1;
}
static int lit16_op(u32 code)
{
    static const signed char ops[] = { OP_ADD, OP_RSB, OP_MUL, OP_DIV, OP_REM, OP_AND, OP_OR, OP_XOR };
    return code < 8 ? ops[code] : -1;
}
static int lit8_op(u32 code)
{
    static const signed char ops[] = { OP_ADD, OP_RSB, OP_MUL, OP_DIV, OP_REM, OP_AND, OP_OR, OP_XOR, OP_SHL, OP_SHR, OP_USHR };
    return code < 11 ? ops[code] : -1;
}

/* A branch to pc `to` from the instruction at `pc`: a jump back goes by its target's jump-back stub (the slow flag). */
static void branch_to(emitter *e, u32 pc, u32 to, u8 cond) { fix(e, to <= pc ? FIX_BACK : FIX_CODE, to, cond); }

/*
 * iget and iput: the object checked for null and for having the slot (an object the runtime keeps its fields for by name
 * does not: the interpreter's slotless_field), each failure an exit; then the slot itself, as the interpreter's field_slot
 * finds it. Of a field resolved by now (the loop ran in the interpreter first) the slot the check compares with is the
 * table's (JIT_REF_IFIELD), the offset the code's own: where a later run's field is not resolved yet, or has another slot,
 * the entry is ~0 and the check hands the frame back. Of one not resolved yet -- a path the loop's turns in the interpreter
 * did not take -- both are the table's (JIT_SLOT_ANY): ~0 until the interpreter, handed the frame there, has resolved it,
 * and the loop stays whole. A static field named by an iget is the interpreter's to throw about: handed back.
 */
static bool instance_field(emitter *e, const mg_dvm_method *m, u32 pc, u32 op, u32 a4, u32 b4, u32 idx)
{
    mg_dvm_dex *d = m->cls->dex;
    mg_dvm_field *fld = mg_dvm_cached_field(d, idx);
    bool store = op >= 0x59;
    int type = k_field_type[op - (store ? 0x59 : 0x52)];
    u32 off;
    if (store && type == T_OBJECT) {
        emit_runtime(e, pc);
        return true;
    }
    if (idx >= d->nfield || (fld && (fld->flags & DVM_ACC_STATIC))) return false;
    if (!fld) {
        emit_instance_field_any(e, pc, store, type, a4, b4, table_ref(e, JIT_REF_IFIELD, 0, idx, JIT_SLOT_ANY));
        return true;
    }
    off = (u32)MG_DVM_HEADER + fld->slot * (u32)sizeof(mg_jvalue);
    if (off + 4 >= 4096 || fld->slot > 0xFFFF) return false;
    emit_instance_field(e, pc, store, type, a4, b4, table_ref(e, JIT_REF_IFIELD, 0, idx, fld->slot), off);
    return true;
}

/*
 * sget and sput: the slot's address the table's (JIT_REF_SFIELD), 0 where the field is not resolved or its class not
 * initialised yet -- by now, or in a later run -- and the code then hands the frame back, as the interpreter resolves and
 * initialises it; the entry is had at a later entry into the code (mg_dvm_jit_rebind). An instance field named by an sget
 * is the interpreter's to throw about: handed back.
 */
static bool static_field(emitter *e, const mg_dvm_method *m, u32 pc, u32 op, u32 aa, u32 idx)
{
    mg_dvm_dex *d = m->cls->dex;
    mg_dvm_field *fld = mg_dvm_cached_field(d, idx);
    bool store = op >= 0x67;
    if (op == 0x69) {
        emit_runtime(e, pc);
        return true;
    }
    if (idx >= d->nfield || (fld && !(fld->flags & DVM_ACC_STATIC))) return false;
    /*
     * (A field of a class being initialised -- its <clinit>'s loop, or what that calls -- is had only once the initialiser
     * has returned: until then the code would hand the frame back at it every turn. Handed back here, as before.)
     */
    if (fld && fld->cls->state == DVM_CS_INITIALIZING) return false;
    emit_static_field(e, pc, store, k_field_type[op - (store ? 0x67 : 0x60)], aa, table_ref(e, JIT_REF_SFIELD, 0, idx, 0));
    return true;
}

/* ------------------------------------------------------------------ switches */

/* The payload of a switch at pc + off: its size checked, NULL when it is not the kind asked for or does not lie in the method. */
static const u16 *switch_payload(const mg_dvm_method *m, u32 pc, i32 off, u16 ident, u32 *size)
{
    i64 at = (i64)pc + off;
    const u16 *p;
    u32 n, units;
    if (at < 0 || at + 2 > (i64)m->ninsns || m->insns[at] != ident) return NULL;
    p = m->insns + at;
    n = p[1];
    units = ident == 0x0100 ? 4 + n * 2 : 2 + n * 4;
    if (at + units > (i64)m->ninsns) return NULL;
    *size = n;
    return p;
}
static i32 rd32(const u16 *p) { return (i32)((u32)p[0] | (u32)p[1] << 16); }

/* packed-switch and sparse-switch: the value compared with each key (at most 64 of them), on to the next instruction for none. */
static bool compile_switch(emitter *e, const mg_dvm_method *m, u32 pc, u32 op, u32 va, i32 off)
{
    u32 n, i;
    const u16 *p = switch_payload(m, pc, off, op == 0x2b ? 0x0100 : 0x0200, &n);
    if (!p || n > 64) return false;
    if (op == 0x2b) {
        emit_switch_value(e, va, true, rd32(p + 2));
        for (i = 0; i < n; i++) {
            i32 to = rd32(p + 4 + 2 * i);
            emit_switch_key(e, (i32)i);
            branch_to(e, pc, (u32)((i32)pc + to), C_EQ);
        }
    } else {
        emit_switch_value(e, va, false, 0);
        for (i = 0; i < n; i++) {
            i32 key = rd32(p + 2 + 2 * i), to = rd32(p + 2 + 2 * n + 2 * i);
            emit_switch_key(e, key);
            branch_to(e, pc, (u32)((i32)pc + to), C_EQ);
        }
    }
    return true;
}

/* ------------------------------------------------------------------ calls */

/*
 * An invoke tried the quick way first: mg_dvm_jit_fast(ctx, m, desc, pc), the method resolved here once (the interpreter's
 * calls resolved it before the loop was compiled) and the arguments' registers packed into `desc` (mg_dvm_internal.h), as
 * fast_kind finds them; the method is the table's (JIT_REF_FAST: 0, the general way, where a later run's call is no longer
 * of that kind). 1 back is an exception pending (out, thrown here); 3, a call it did not make, goes the general way
 * (emit_invoke: mg_dvm_jit_invoke). Not a call the flag no-fast-calls leaves out.
 */
/*
 * The kind of quick call an invoke's own opcode says, for a call whose method is not resolved yet, or is a static method
 * of a class not initialised yet, as the code is compiled: the method then the table's (JIT_REF_FAST), 0 -- the general
 * way, which resolves and initialises -- until it is had. 9 for a call fast_kind will never make quick (super) or one
 * resolved to something else.
 */
static u32 late_kind(const mg_dvm_method *m, u32 pc, u32 *desc_out)
{
    const u16 *insns = m->insns;
    mg_dvm_dex *d = m->cls->dex;
    u16 w = insns[pc];
    u32 op = w & 0xFF, idx = insns[pc + 1], count, desc;
    bool range = op >= 0x74;
    int ik = (int)(op - (range ? 0x74u : 0x6eu));
    const mg_dvm_method *ref = mg_dvm_cached_method(d, idx);
    static const u8 kinds[] = { DVM_FAST_VIRTUAL, 9, DVM_FAST_DIRECT, DVM_FAST_STATIC, DVM_FAST_INTERFACE };
    u32 kind = (u32)ik < MG_COUNT(kinds) ? kinds[ik] : 9u;
    if (idx >= d->nmeth || kind == 9) return 9;
    if (ref && !(ik == DVM_INVOKE_STATIC && (ref->flags & DVM_ACC_STATIC) && ref->insns && ref->cls->state != DVM_CS_INITIALIZED)) return 9;
    if (range) {
        count = (u32)w >> 8;
        desc = DVM_FAST_RANGE | (count << 16) | insns[pc + 2];
    } else {
        count = (u32)w >> 12;
        desc = insns[pc + 2] | ((((u32)w >> 8) & 0xFu) << 16) | (count << 20);
    }
    if (count > (range ? 255u : 5u) || (kind != DVM_FAST_STATIC && !count)) return 9;
    *desc_out = desc;
    return kind;
}

static void fast_invoke(emitter *e, const mg_dvm_method *m, u32 pc)
{
    const mg_dvm_method *ref = NULL;
    u32 desc = 0, kind;
    bool known;
    if (!fast_calls()) {
        emit_invoke(e, pc);
        return;
    }
    /*
     * A native method or an intrinsic the invoke names itself (String.equals and hashCode, System.arraycopy, Math.floor):
     * called the direct way, its arguments taken from the registers and the method called or done at once (mg_dvm_jit_direct),
     * where the general way decoded the invoke and looked its method up at every call.
     */
    if ((kind = fast_kind(m, pc, &ref, &desc, true)) != 9) {
        emit_fast_invoke(e, pc, FN_DIRECT, table_ref(e, JIT_REF_FAST, 0, pc, desc | kind << 28 | JIT_FAST_NATIVE), desc | kind << 28, false);
        return;
    }
    if ((kind = fast_kind(m, pc, &ref, &desc, false)) == 9) {
        /* Not resolved yet, or its class not initialised yet: the quick way once it is (late_kind), the general way till then. */
        if ((kind = late_kind(m, pc, &desc)) == 9) emit_invoke(e, pc);
        else emit_fast_invoke(e, pc, FN_FAST, table_ref(e, JIT_REF_FAST, 0, pc, desc | kind << 28), desc | kind << 28, kind == DVM_FAST_STATIC || kind == DVM_FAST_DIRECT);
        return;
    }
    /*
     * A method named here that is known by now never to go the quick way goes the general way at once (String.equals and
     * hashCode, intrinsics, cost half as much again tried first): an intrinsic, a hooked one, a native method, one
     * synchronized, one compiled with no entry at its start.
     */
    known = kind == DVM_FAST_STATIC || kind == DVM_FAST_DIRECT;
    if (known && (ref->intrinsic || ref->hooked || !ref->insns || (ref->flags & DVM_ACC_SYNCHRONIZED) || (ref->jit && !ref->jit->fast))) {
        emit_invoke(e, pc);
        return;
    }
    emit_fast_invoke(e, pc, FN_FAST, table_ref(e, JIT_REF_FAST, 0, pc, desc | kind << 28), desc | kind << 28, known);
}

/*
 * Whether a call compiled code makes, not done in place, costs it more than the interpreter's own call, as far as is known
 * here (worth_entering): a call of a method whose body runs in an interpreter loop of its own, which mg_dvm_jit_invoke
 * starts on the host's stack where the interpreter's own call goes on in the loop it is in -- a method with handlers,
 * whose exceptions the interpreter's loop decides about (a synchronized one among them where its body can throw, its
 * monitor given back in a catch-all), or one the JIT refused or compiled without an entry at its start. Known for a static
 * or direct call and a virtual one of a method nothing overrides; another call's method is known only when it is made.
 */
static bool dear_call(const mg_dvm_method *m, u32 pc)
{
    mg_dvm_dex *d = m->cls->dex;
    u32 op = m->insns[pc] & 0xFF, idx = m->insns[pc + 1];
    int kind = (int)(op - (op >= 0x74 ? 0x74u : 0x6eu));
    const mg_dvm_method *ref = mg_dvm_cached_method(d, idx);
    if (!ref || !ref->insns || ref->intrinsic || (ref->cls->flags & DVM_ACC_INTERFACE)) return false;
    if (kind == DVM_INVOKE_VIRTUAL ? !((ref->flags | ref->cls->flags) & DVM_ACC_FINAL) : kind != DVM_INVOKE_STATIC && kind != DVM_INVOKE_DIRECT)
        return false;
    return ref->ntries || ref->jit_state == 2 || (ref->jit && !mg_dvm_jit_entry(ref->jit, 0));
}

/*
 * A call of a method whose whole body is trivial (mg_dvm_interp.c, "trivial methods": empty, a constant returned, a getter,
 * a setter, a static getter), done in the code as the interpreter's call does it in place, without mg_dvm_jit_invoke and
 * its C call, as plan_inline plans it (the loop ran interpreted before it was compiled). A virtual call checks that the
 * object's class has that very method in its slot. An object that is null, of a class that overrides the method, or
 * without the getter's or setter's field slot goes by mg_dvm_jit_invoke, which throws or runs the method as the
 * interpreter would. So do the intrinsics that are a few instructions (mg_dvm_interp.c, "intrinsics"): String.length,
 * isEmpty and charAt, Math.min, max and abs of ints, Math.sqrt, Reference.getReferent -- a null string or an index out of
 * its bounds by the call, which throws. And so does the call where a later run's plan is not this one's: the table's
 * method, slot or static address is then 0 or ~0 (JIT_REF_INLINE). False, with nothing emitted: not such a call, which
 * goes by mg_dvm_jit_invoke whole -- a hooked method's too (mg_dvm_hook.c). Once an app hooks methods, a method may be
 * hooked after the call is compiled: the call looks at its mark first, and a hooked one goes by mg_dvm_jit_invoke, which
 * calls its hook (code compiled before, without that look, was forgotten then: forget).
 */
static bool inline_call(emitter *e, const mg_dvm_method *m, u32 pc)
{
    inline_plan p;
    u32 want;
    if (!plan_inline(m, pc, &p)) return false;
    want = plan_hash(&p);
    if (p.hooks || p.vtab || p.guard) p.t_method = table_ref(e, JIT_REF_INLINE, USE_METHOD, pc, want);
    if (p.slots) p.t_slot = table_ref(e, JIT_REF_INLINE, USE_SLOT, pc, want);
    if (!p.intrinsic && SHAPE_OF(p.shape) == SHAPE_STATIC_GETTER) p.t_static = table_ref(e, JIT_REF_INLINE, USE_STATIC, pc, want);
    emit_inline_call(e, pc, &p);
    e->in_place++;
    return true;
}

/*
 * check-cast and instance-of: in the code when the object is null or of the very class named (resolved by now: the table's,
 * JIT_REF_CLASS, 0 where a later run has not resolved it, which no object's class is), mg_dvm_jit_op for the rest (a
 * subclass, an interface, a class not yet resolved).
 */
static void compile_type_test(emitter *e, const mg_dvm_method *m, u32 pc, u32 op, u32 vo, u32 vd, u32 idx)
{
    mg_dvm_dex *d = m->cls->dex;
    mg_dvm_class *c = mg_dvm_cached_type(d, idx);
    if (!c) emit_runtime(e, pc);
    else emit_type_test(e, pc, op == 0x20, vo, vd, table_ref(e, JIT_REF_CLASS, 0, idx, 0));
}

/* One instruction; false when it is an exit. */
static bool compile_insn(emitter *e, const mg_dvm_method *m, u32 pc)
{
    const u16 *insns = m->insns;
    u16 w = insns[pc];
    u32 op = w & 0xFF, a4 = (w >> 8) & 0xF, b4 = w >> 12, aa = w >> 8;
#define F(n) ((u32)insns[pc + (n)])
    switch (op) {
    case 0x00:
        if (w) return false;           /* the data of a switch or an array: never run */
        return true;
    case 0x01: case 0x07: emit_move(e, a4, b4); return true;
    case 0x02: case 0x08: emit_move(e, aa, F(1)); return true;
    case 0x03: case 0x09: emit_move(e, F(1), F(2)); return true;
    case 0x04: emit_move_wide(e, a4, b4); return true;
    case 0x05: emit_move_wide(e, aa, F(1)); return true;
    case 0x06: emit_move_wide(e, F(1), F(2)); return true;
    case 0x0e: case 0x0f: case 0x10: case 0x11:                  /* the returns: the value for ctx->result */
        emit_return(e, op == 0x0e ? -1 : op == 0x10 ? T_WIDE : op == 0x11 ? T_OBJECT : T_INT, aa);
        fix(e, FIX_RETURN, pc, C_AL);
        return true;
    case 0x0a: emit_move_result(e, T_INT, aa); return true;     /* move-result, -wide, -object: a compiled call's */
    case 0x0b: emit_move_result(e, T_WIDE, aa); return true;
    case 0x0c: emit_move_result(e, T_OBJECT, aa); return true;
    case 0x16: case 0x17: case 0x18: case 0x19: {               /* const-wide/16, /32, const-wide, /high16 */
        u64 v = op == 0x16 ? (u64)(i64)(i16)F(1)
                : op == 0x17 ? (u64)(i64)(i32)(F(1) | F(2) << 16)
                : op == 0x18 ? (u64)F(1) | (u64)F(2) << 16 | (u64)F(3) << 32 | (u64)F(4) << 48
                             : (u64)F(1) << 48;
        emit_const_wide(e, aa, v);
        return true;
    }
    case 0x1a: case 0x1b: {                                      /* const-string, /jumbo: interned, never freed */
        mg_dvm_dex *d = m->cls->dex;
        u32 idx = op == 0x1a ? F(1) : F(1) | F(2) << 16;
        if (idx >= d->nstr) return false;
        /* (One not made yet is the table's 0 until the interpreter, handed the frame there, has made it: the loop stays whole.) */
        emit_const_object(e, pc, aa, table_ref(e, JIT_REF_STRING, 0, idx, 0));
        return true;
    }
    case 0x1f: compile_type_test(e, m, pc, op, aa, 0, F(1)); return true;      /* check-cast vAA */
    case 0x20: compile_type_test(e, m, pc, op, b4, a4, F(1)); return true;     /* instance-of vA, vB */
    case 0x1c: case 0x1d: case 0x1e: case 0x22: case 0x23: case 0x4d:
        emit_runtime(e, pc);
        return true;
    case 0x2b: case 0x2c: return compile_switch(e, m, pc, op, aa, (i32)(F(1) | F(2) << 16));
    case 0x31: emit_cmp_long(e, aa, F(1) & 0xFF, F(1) >> 8); return true;
    case 0x2d: case 0x2e: case 0x2f: case 0x30:                  /* cmpl-float, cmpg-float, cmpl-double, cmpg-double */
        emit_fp_compare(e, op >= 0x2f, op == 0x2e || op == 0x30, aa, F(1) & 0xFF, F(1) >> 8);
        return true;
    case 0x7f: case 0x80: case 0x82: case 0x83: case 0x87: case 0x89: case 0x8a: case 0x8c:
        return emit_fp_convert(e, op, a4, b4);
    case 0x85: case 0x86: case 0x88: case 0x8b:                  /* long-to-float, -double; float-, double-to-long */
        emit_long_convert(e, op, a4, b4);
        return true;
    case 0x9e: case 0x9f: emit_long_divide(e, pc, op == 0x9f, aa, F(1) & 0xFF, F(1) >> 8); return true;     /* div-long, rem-long */
    case 0xbe: case 0xbf: emit_long_divide(e, pc, op == 0xbf, a4, a4, b4); return true;                       /* and /2addr */
    case 0xaa: case 0xaf: emit_fp_remainder(e, op == 0xaf, aa, F(1) & 0xFF, F(1) >> 8); return true;    /* rem-float, rem-double */
    case 0xca: case 0xcf: emit_fp_remainder(e, op == 0xcf, a4, a4, b4); return true;                     /* and /2addr */
    case 0x6e: case 0x6f: case 0x70: case 0x71: case 0x72:
    case 0x74: case 0x75: case 0x76: case 0x77: case 0x78:
        if (!inline_call(e, m, pc)) {
            fast_invoke(e, m, pc);
            e->dear = dear_call(m, pc);
        }
        return true;
    case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x81: case 0x84: case 0x8d: case 0x8e: case 0x8f:
        emit_unary(e, op, a4, b4);     /* neg and not of ints and longs, int-to-long, long-to-int, int-to-byte, -char, -short */
        return true;
    case 0x12: emit_const(e, a4, (u32)((i32)(i16)w >> 12)); return true;
    case 0x13: emit_const(e, aa, (u32)(i32)(i16)F(1)); return true;
    case 0x14: emit_const(e, aa, F(1) | F(2) << 16); return true;
    case 0x15: emit_const(e, aa, F(1) << 16); return true;
    case 0x21: emit_array_length(e, pc, a4, b4); return true;
    case 0x28: branch_to(e, pc, (u32)((i32)pc + (i8)(w >> 8)), C_AL); return true;
    case 0x29: branch_to(e, pc, (u32)((i32)pc + (i16)F(1)), C_AL); return true;
    case 0x2a: branch_to(e, pc, (u32)((i32)pc + (i32)(F(1) | F(2) << 16)), C_AL); return true;
    case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: {
        u8 cond = emit_compare(e, op, a4, b4);
        branch_to(e, pc, (u32)((i32)pc + (i16)F(1)), cond);
        return true;
    }
    case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: {
        u8 cond = emit_compare_zero(e, op, aa);
        branch_to(e, pc, (u32)((i32)pc + (i16)F(1)), cond);
        return true;
    }
    case 0x44: case 0x45: case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a:     /* aget, -wide, -object, -boolean, -byte, -char, -short */
        emit_array(e, pc, false, k_field_type[op - 0x44], aa, F(1) & 0xFF, F(1) >> 8);
        return true;
    case 0x4b: case 0x4c: case 0x4e: case 0x4f: case 0x50: case 0x51:                /* aput of all but references (above, the runtime's) */
        emit_array(e, pc, true, k_field_type[op - 0x4b], aa, F(1) & 0xFF, F(1) >> 8);
        return true;
    case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: case 0x58:     /* iget, -wide, -object, -boolean, -byte, -char, -short */
    case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:     /* iput, and the same */
        return instance_field(e, m, pc, op, a4, b4, F(1));
    case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66:     /* sget, and the same */
    case 0x67: case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d:     /* sput, and the same */
        return static_field(e, m, pc, op, aa, F(1));
    default:
        break;
    }
    if (op >= 0x90 && op <= 0x9a) {                              /* binop vAA, vBB, vCC */
        emit_arith(e, pc, bin_op(op - 0x90), aa, F(1) & 0xFF, F(1) >> 8);
        return true;
    }
    if (op >= 0x9b && op <= 0xa5) return emit_long(e, op - 0x9b, aa, F(1) & 0xFF, F(1) >> 8);    /* long binop vAA, vBB, vCC */
    if ((op >= 0xa6 && op <= 0xa9) || (op >= 0xab && op <= 0xae)) {                             /* float and double binop vAA, vBB, vCC */
        emit_fp_arith(e, (op - 0xa6) % 5, op >= 0xab, aa, F(1) & 0xFF, F(1) >> 8);
        return true;
    }
    if ((op >= 0xc6 && op <= 0xc9) || (op >= 0xcb && op <= 0xce)) {                             /* their /2addr vA, vB */
        emit_fp_arith(e, (op - 0xc6) % 5, op >= 0xcb, a4, a4, b4);
        return true;
    }
    if (op >= 0xbb && op <= 0xc5) return emit_long(e, op - 0xbb, a4, a4, b4);                  /* long binop/2addr vA, vB */
    if (op >= 0xb0 && op <= 0xba) {                              /* binop/2addr vA, vB */
        emit_arith(e, pc, bin_op(op - 0xb0), a4, a4, b4);
        return true;
    }
    if (op >= 0xd0 && op <= 0xd7) {                              /* binop/lit16 vA, vB, #+CCCC */
        int o = lit16_op(op - 0xd0);
        i32 lit = (i16)F(1);
        if ((o == OP_DIV || o == OP_REM) && lit == 0) return false;
        emit_arith_lit(e, o, a4, b4, lit);
        return true;
    }
    if (op >= 0xd8 && op <= 0xe2) {                              /* binop/lit8 vAA, vBB, #+CC */
        int o = lit8_op(op - 0xd8);
        i32 lit = (i8)(F(1) >> 8);
        if ((o == OP_DIV || o == OP_REM) && lit == 0) return false;
        emit_arith_lit(e, o, aa, F(1) & 0xFF, lit);
        return true;
    }
#undef F
    return false;
}

/* The branch targets: entries, and what a jump back is checked at. */
static void mark_targets(const mg_dvm_method *m, u8 *target)
{
    const u16 *insns = m->insns;
    u32 pc = 0;
    target[0] = 1;
    while (pc < m->ninsns) {
        u16 w = insns[pc];
        u32 op = w & 0xFF, n = mg_dvm_insn_units(insns, m->ninsns, pc);
        i32 off = 0;
        bool br = true;
        if (!n) break;
        switch (op) {
        case 0x28: off = (i8)(w >> 8); break;
        case 0x29: off = (i16)insns[pc + 1]; break;
        case 0x2a: off = (i32)((u32)insns[pc + 1] | (u32)insns[pc + 2] << 16); break;
        default:
            if (op >= 0x32 && op <= 0x3d) off = (i16)insns[pc + 1];
            else br = false;
        }
        if (br && (u32)((i32)pc + off) < m->ninsns) target[(i32)pc + off] = 1;
        pc += n;
    }
}

/*
 * Whether a loop, from its head `from` to its jump back `to`, is worth entering compiled where a dear call (dear_call)
 * costs that much more compiled (MG_DVM_JIT_CALL_WORK, as g_dvm_jit_call_work has it): each wants that many other
 * instructions beside it, which compiled code does for less than the interpreter. Where calls cost no more (0), every one.
 */
static bool worth_entering(const mg_dvm_method *m, const u8 *dear, u32 from, u32 to)
{
    u32 pc, n = 0, calls = 0, work = g_dvm_jit_call_work;
    if (!work) return true;
    for (pc = from; pc <= to && pc < m->ninsns;) {
        u32 units = mg_dvm_insn_units(m->insns, m->ninsns, pc);
        if (!units) break;
        n++;
        calls += dear[pc];
        pc += units;
    }
    return n - calls >= work * calls;
}

/*
 * The loop heads kept as entries: each target of a jump back whose loop, from the head to that jump, hands nothing back
 * but on a cold path -- a throw, a handler's move-exception (`handback` 2), which a turn reaches only with an exception,
 * and goes on in the interpreter then: perf-1129 found Choreographer.doFrame, MessageQueue.enqueue and Hashtable.put
 * interpreted for good for one of those -- and is worth entering compiled (worth_entering).
 */
static void whole_loops(const mg_dvm_method *m, const u8 *handback, const u8 *dear, u8 *target)
{
    const u16 *insns = m->insns;
    u8 *whole = (u8 *)calloc(m->ninsns, 1);
    u32 pc = 0, k;
    if (!whole) {
        memset(target, 0, m->ninsns);
        return;
    }
    while (pc < m->ninsns) {
        u16 w = insns[pc];
        u32 op = w & 0xFF, n = mg_dvm_insn_units(insns, m->ninsns, pc);
        i32 off = 1;
        if (!n) break;
        if (op == 0x28) off = (i8)(w >> 8);
        else if (op == 0x29) off = (i16)insns[pc + 1];
        else if (op == 0x2a) off = (i32)((u32)insns[pc + 1] | (u32)insns[pc + 2] << 16);
        else if (op >= 0x32 && op <= 0x3d) off = (i16)insns[pc + 1];
        if (off <= 0 && (u32)((i32)pc + off) < m->ninsns) {
            u32 head = (u32)((i32)pc + off);
            bool ok = true;
            for (k = head; k <= pc && ok; k++) ok = handback[k] != 1;
            if (ok && worth_entering(m, dear, head, pc)) whole[head] = 1;
        }
        pc += n;
    }
    for (k = 0; k < m->ninsns; k++) target[k] = whole[k];
    free(whole);
}

/*
 * Memory for code: pages of an arena of the process's, reserved a megabyte at a time and committed as code comes (written,
 * then made executable once; or, small methods' shared pages, writable and executable at once where the phone allows it:
 * jit_rwx below). A method on an allocation of its own took 64 KB of
 * addresses (Windows' granularity) for a few hundred bytes of code, and Yandex Maps has addresses to spare for nothing.
 * Under g_jit_lock.
 */
#define JIT_ARENA (1u << 20)
static u8 *g_arena;
static size_t g_arena_used;

/*
 * Where code is, every arena and every method's pages of its own, for the processor's profile (mg_dvm_jit_holds: a stopped
 * thread's pc in compiled code). Each written before the count that shows it; never taken away, as the code never is.
 */
#define JIT_REGIONS 512
static struct {
    mg_addr lo, hi;
} g_regions[JIT_REGIONS];
static volatile i32 g_nregions;

static void region_add(const u8 *p, size_t size)
{
    i32 n = g_nregions;
    if (n >= JIT_REGIONS) return;
    g_regions[n].lo = (mg_addr)p;
    g_regions[n].hi = (mg_addr)p + size;
    mg_atomic_xchg(&g_nregions, n + 1);
}

static u8 *code_pages(size_t bytes)
{
    size_t need = (bytes + MG_PAGE - 1) & ~(size_t)(MG_PAGE - 1);
    u8 *p;
    if (need > JIT_ARENA / 4) {
        p = (u8 *)mg_mem_alloc(need);
        if (p) {
            g_page_bytes += need;
            region_add(p, need);
        }
        return p;
    }
    if (!g_arena || g_arena_used + need > JIT_ARENA) {
        u8 *a = (u8 *)mg_mem_reserve(JIT_ARENA);
        if (!a) return NULL;
        g_arena = a;
        g_arena_used = 0;
        region_add(a, JIT_ARENA);
    }
    p = g_arena + g_arena_used;
    if (!mg_mem_commit(p, need, MG_PROT_RW)) return NULL;
    g_arena_used += need;
    g_page_bytes += need;
    return p;
}

/*
 * Small methods' code shares pages: most are a few hundred bytes, and the data app's 536 methods came to 377 KB of code
 * on 2.2 MB of pages, each on pages of its own. Code under half a page is written to the page being filled, which is
 * made executable, and its methods given their code, once the next one does not fit or JIT_WAIT_NS after its first --
 * looked at by the next compile and by a waiting method's own calls and jumps back (mg_dvm_jit_back, every threshold's
 * worth of them). A page is never written once it is executable, so a method waits that long interpreted. With the
 * threshold at 1 (the tests: every method compiled at its first call or jump back) nothing waits. Under g_jit_lock.
 */
#define JIT_SHARED (MG_PAGE / 2)
#define JIT_WAIT_NS 200000000ull
static u8 *g_fill;
static size_t g_fill_used;
static u64 g_fill_since;
static struct {
    mg_dvm_method *m;
    mg_dvm_jit_code *c;
} g_waiting[MG_PAGE / 32];
static u32 g_nwaiting;

/* The methods whose code is published, for forgetting it (forget). Under g_jit_lock. */
static mg_dvm_method **g_compiled;
static u32 g_ncompiled, g_capcompiled;

/* What an entry holds while what it names cannot be had: ~0 for a slot (a check against the object's slots fails), else 0. */
static mg_addr unbound_value(const mg_dvm_jit_ref *r)
{
    return r->kind == JIT_REF_IFIELD || (r->kind == JIT_REF_INLINE && r->use == USE_SLOT) ? ~(mg_addr)0 : 0;
}

/*
 * A method's code's record, zeroed, with room for `nentries` entries and, where `nrefs`, its table and its records in the
 * same allocation (compiled code's; code from a cache has its records in the cache, and its table apart).
 */
static mg_dvm_jit_code *new_code(mg_dvm_method *m, u32 nentries, u32 nrefs)
{
    size_t head = sizeof(mg_dvm_jit_code) + sizeof(struct mg_dvm_jit_entry) * nentries, at_table, at_refs, all;
    mg_dvm_jit_code *c;
    at_table = (head + sizeof(mg_addr) - 1) & ~(sizeof(mg_addr) - 1);
    at_refs = at_table + sizeof(mg_addr) * nrefs;
    all = at_refs + sizeof(mg_dvm_jit_ref) * nrefs;
    c = (mg_dvm_jit_code *)calloc(1, all);
    if (!c) return NULL;
    c->m = m;
    c->rebind_at = 2;
    if (nrefs) {
        c->table = (mg_addr *)(void *)((u8 *)c + at_table);
        c->refs = (const mg_dvm_jit_ref *)(const void *)((u8 *)c + at_refs);
        c->nrefs = (u16)nrefs;
    }
    return c;
}

static void publish(mg_dvm_method *m, mg_dvm_jit_code *c)
{
    /* Its start for the calls that go the quick way (mg_dvm_jit_fast), where such a call needs nothing more (handlers: the interpreter's, where it throws). */
    if (!(m->flags & DVM_ACC_SYNCHRONIZED) && !m->intrinsic) {
        u32 at = mg_dvm_jit_entry(c, 0);
        if (at) c->fast = MG_DVM_JIT_AT(c, at);
    }
    if (g_ncompiled == g_capcompiled) {
        g_capcompiled = g_capcompiled ? g_capcompiled * 2 : 256;
        g_compiled = (mg_dvm_method **)mg_realloc(g_compiled, sizeof(*g_compiled) * g_capcompiled);
    }
    g_compiled[g_ncompiled++] = m;
    /* Published whole: the code and its tables before the pointer (an interlocked exchange is a barrier). */
    mg_atomic_cas_ptr((void *volatile *)&m->jit, NULL, c);
    m->jit_state = 1;
    mg_atomic_add(&g_jit_methods, 1);
}

static void refuse(mg_dvm_method *m)
{
    m->jit_state = 2;
    mg_atomic_add(&g_jit_refused, 1);
}

/*
 * Where pages may be writable and executable at once (mg_mem_rwx; the flag no-rwx: not), the page being filled is so from
 * its start, and each method on it is given its code as soon as it is written there: none waits interpreted for the page
 * to be made executable.
 */
static int g_jit_rwx = -1;
static bool g_fill_rwx;

static bool jit_rwx(void)
{
    if (g_jit_rwx < 0) g_jit_rwx = !mg_flag("no-rwx") && mg_mem_rwx() ? 1 : 0;
    return g_jit_rwx > 0;
}

/* The page being filled made executable, and the methods on it given their code. */
static void fill_done(void)
{
    u32 i;
    bool ok;
    if (!g_fill) return;
    if (g_fill_rwx) {
        /* (Its methods have their code already.) */
        g_fill = NULL;
        g_fill_used = 0;
        return;
    }
    ok = mg_mem_protect(g_fill, MG_PAGE, MG_PROT_RX);
    if (ok) mg_icache_flush(g_fill, g_fill_used);
    for (i = 0; i < g_nwaiting; i++) {
        if (ok) {
            publish(g_waiting[i].m, g_waiting[i].c);
        } else {
            refuse(g_waiting[i].m);
            free(g_waiting[i].c);
        }
    }
    g_nwaiting = 0;
    g_fill = NULL;
    g_fill_used = 0;
}

/* A method's code put where it runs from: on pages of its own, published at once, or on the page being filled. False: no memory. */
static bool place(mg_dvm_method *m, mg_dvm_jit_code *c, const jit_unit *code, size_t bytes)
{
    u8 *p;
    g_code_bytes += bytes;
    if (bytes > JIT_SHARED) {
        size_t span = (bytes + MG_PAGE - 1) & ~(size_t)(MG_PAGE - 1);
        p = code_pages(bytes);
        /* (Pages a failure leaves behind stay in the arena, unused: they are never given out again.) */
        if (!p) return false;
        memcpy(p, code, bytes);
        if (!mg_mem_protect(p, span, MG_PROT_RX)) return false;
        mg_icache_flush(p, bytes);
        c->pages = p;
        c->run = (int (*)(mg_dvm_jit_ctx *, const void *))(void *)((mg_addr)p | JIT_CODE_BIT);
        publish(m, c);
        return true;
    }
    if (g_fill && (g_fill_used + bytes > MG_PAGE || g_nwaiting == MG_COUNT(g_waiting))) fill_done();
    if (!g_fill) {
        g_fill = code_pages(MG_PAGE);
        if (!g_fill) return false;
        g_fill_used = 0;
        g_fill_since = mg_time_monotonic_ns();
        g_fill_rwx = jit_rwx() && mg_mem_protect(g_fill, MG_PAGE, MG_PROT_RWX);
    }
    p = g_fill + g_fill_used;
    memcpy(p, code, bytes);
    g_fill_used = (g_fill_used + bytes + 3) & ~(size_t)3;
    c->pages = p;
    c->run = (int (*)(mg_dvm_jit_ctx *, const void *))(void *)((mg_addr)p | JIT_CODE_BIT);
    if (g_fill_rwx) {
        mg_icache_flush(p, bytes);
        publish(m, c);
        return true;
    }
    g_waiting[g_nwaiting].m = m;
    g_waiting[g_nwaiting].c = c;
    g_nwaiting++;
    m->jit_state = 3;
    if (g_dvm_jit_threshold <= 1) fill_done();
    return true;
}

static mg_dvm_jit_code *compile(mg_dvm_method *m)
{
    emitter e;
    u32 *code_at = NULL, *exit_at = NULL, *back_at = NULL, *throw_at = NULL, pc, i, epilogue, thrown, returned, compiled = 0, exits = 0, loops = 0,
        calls = 0, run = 0;
    bool start;
    u8 *target = NULL, *handback = NULL, *dear = NULL;
    mg_dvm_jit_code *c = NULL;
    size_t bytes;
    if (!m->insns || m->regs > 1000 || m->ninsns == 0 || m->ninsns > 65535) return NULL;
    memset(&e, 0, sizeof(e));
    e.m = m;
    code_at = (u32 *)calloc(m->ninsns, sizeof(u32));
    exit_at = (u32 *)calloc(m->ninsns, sizeof(u32));
    back_at = (u32 *)calloc(m->ninsns, sizeof(u32));
    target = (u8 *)calloc(m->ninsns, 1);
    handback = (u8 *)calloc(m->ninsns, 1);
    dear = (u8 *)calloc(m->ninsns, 1);
    throw_at = (u32 *)calloc(m->ninsns, sizeof(u32));
    if (!code_at || !exit_at || !back_at || !target || !handback || !dear || !throw_at) goto out;
    mark_targets(m, target);
    /* The way in, which goes on at its second argument: the entry. */
    emit_prologue(&e);
    for (pc = 0; pc < m->ninsns;) {
        u32 n = mg_dvm_insn_units(m->insns, m->ninsns, pc);
        if (!n) break;
        code_at[pc] = e.n + 1;
        e.dear = false;
        if (compile_insn(&e, m, pc)) {
            u32 op = m->insns[pc] & 0xFF;
            compiled++;
            calls += (op >= 0x6e && op <= 0x72) || (op >= 0x74 && op <= 0x78);
            dear[pc] = e.dear;
        } else {
            exits++;
            /* (A throw, or a handler's move-exception, is reached only with an exception: a cold hand-back, 2.) */
            handback[pc] = (m->insns[pc] & 0xFF) == 0x27 || (m->insns[pc] & 0xFF) == 0x0d ? 2 : 1;
            emit_exit(&e, pc);
        }
        pc += n;
    }
    if (!compiled || e.failed) goto out;
    /*
     * Entered only at the head of a loop compiled whole, from its head to its jump back with no instruction handed back
     * in between: a loop whose body calls out (a call, an allocation) would go in and out at every turn, which costs more
     * than what it saves (the benchmark's Math.min, Integer.valueOf: twice as slow). Those stay the interpreter's, and so
     * does, where such a call costs more compiled than interpreted (MG_DVM_JIT_CALL_WORK: x86 and x86-64), a loop whose
     * turns are mostly calls of methods whose bodies run in an interpreter loop of their own (dear_call). A method with no
     * loop left is not kept: known before any code memory is taken.
     */
    whole_loops(m, handback, dear, target);
    for (pc = 0; pc < m->ninsns; pc++) loops += target[pc];
    /*
     * Its start an entry too, for its calls, when the code there does some work before it hands anything back: four
     * instructions in a row, or a return. (Fewer, and going in and out of the code costs more than it saves.)
     */
    for (pc = 0; pc < m->ninsns && !handback[pc] && run < 4;) {
        u32 n = mg_dvm_insn_units(m->insns, m->ninsns, pc), op = m->insns[pc] & 0xFF;
        if (!n) break;
        run = op >= 0x0e && op <= 0x11 ? 4 : run + 1;
        pc += n;
    }
    start = run >= 4;
    if (start) target[0] = 1;
    if (!loops && !start) goto out;
    /* The exits of the checks and the jump-back stubs, after the code: out at the instruction's pc. (Each instruction's
       code goes on into the next one's; the last never ends that way, which bytecode cannot.) */
    for (i = 0; i < e.nfx; i++) {
        u32 at = e.fx[i].pc;
        if (e.fx[i].kind == FIX_EXIT && !exit_at[at]) {
            exit_at[at] = e.n + 1;
            emit_exit(&e, at);
        } else if (e.fx[i].kind == FIX_THROW && !throw_at[at]) {
            /* A call that threw: out with the exception pending, at the invoke. */
            throw_at[at] = e.n + 1;
            emit_throw_exit(&e, at);
        } else if (e.fx[i].kind == FIX_BACK && !back_at[at] && at < m->ninsns) {
            /* A jump back: on to the target, unless the instructions are watched (g_dvm.slow): then out at the target. */
            back_at[at] = e.n + 1;
            emit_back_check(&e, at);
        }
    }
    /* The ways out: ctx->pc set, 0 returned; and with an exception pending, 1; and from a return, its value in ctx->result, 2. */
    emit_epilogues(&e, &epilogue, &thrown, &returned);
    if (e.failed) goto out;
    for (i = 0; i < e.nfx; i++) {
        fixup *x = &e.fx[i];
        u32 to;
        switch (x->kind) {
        case FIX_CODE: to = x->pc < m->ninsns ? code_at[x->pc] : 0; break;
        case FIX_EXIT: to = exit_at[x->pc]; break;
        case FIX_BACK: to = x->pc < m->ninsns ? back_at[x->pc] : 0; break;
        case FIX_THROW: to = throw_at[x->pc]; break;
        case FIX_THROW_EPILOGUE: to = thrown + 1; break;
        case FIX_RETURN: to = returned + 1; break;
        default: to = epilogue + 1; break;
        }
        /* A branch to the middle of an instruction or outside the method: not compiled. */
        if (!to || !put_branch(e.b, x->at, to - 1, x->cond)) goto out;
    }
    bytes = (size_t)e.n * sizeof(jit_unit);
    for (pc = 0, i = 0; pc < m->ninsns; pc++) i += target[pc] && code_at[pc];
    c = new_code(m, i, e.nrefs);
    if (!c) goto out;
    c->size = bytes;
    c->in_place = e.in_place;
    c->hook_checks = g_jit_hooks;
    for (pc = 0; pc < m->ninsns; pc++)
        if (target[pc] && code_at[pc]) {
            c->entries[c->nentries].pc = pc;
            c->entries[c->nentries++].at = code_at[pc];
        }
    if (e.nrefs) {
        memcpy((mg_dvm_jit_ref *)c->refs, e.refs, sizeof(*e.refs) * e.nrefs);
        memcpy(c->table, e.vals, sizeof(*e.vals) * e.nrefs);
    }
    /* (What the compiler found is had, but for what it may hand back at: those are looked for again.) */
    for (i = 0; i < e.nrefs; i++) c->unbound += e.vals[i] == unbound_value(&e.refs[i]) && e.refs[i].kind != JIT_REF_FN;
    /* Published, or waiting for its page (fill_done), from here on. */
    if (!place(m, c, e.b, bytes)) {
        free(c);
        c = NULL;
        goto out;
    }
    g_dvm_jit_in_place += e.in_place;
    g_jit_compiled++;
    if (g_jit_trace)
        mg_info("jit: %s.%s%s compiled: %u instructions, %u of them handed back, %u calls (%u done in the code), %u loops entered%s, %u bytes of %s, "
                "%u entries in its table",
                m->cls->name, m->name, m->sig, (unsigned)(compiled + exits), (unsigned)exits, (unsigned)calls, (unsigned)e.in_place, (unsigned)loops,
                start ? " and its start" : "", (unsigned)bytes, JIT_ISA, (unsigned)e.nrefs);
out:
    free(code_at);
    free(exit_at);
    free(back_at);
    free(throw_at);
    free(target);
    free(handback);
    free(dear);
    free(e.b);
    free(e.fx);
    free(e.refs);
    free(e.vals);
    return c;
}

void mg_dvm_jit_start(bool on, u32 threshold, bool trace)
{
    const char *note = jit_processor();
    g_dvm_jit_threshold = on ? (threshold ? threshold : 1) : 0;
    g_jit_trace = trace;
    mg_info("jit: %s%s", on ? "methods whose loops are hot are compiled to " JIT_ISA " (docs/JIT.md)" : "off: everything is interpreted", on ? note : "");
    if (on) mg_dvm_jit_cache_load();
}

u32 mg_dvm_jit_isa(void) { return JIT_ISA_ID; }

u32 mg_dvm_jit_features(void)
{
    /* (The processor's, as the back end looked at them; and the flag no-fast-calls, which changes the calls.) */
    jit_processor();
    return jit_features() | (fast_calls() ? 0x100u : 0u);
}

void mg_dvm_jit_census(mg_dvm_jit_stats *out)
{
    mg_lock_acquire(&g_jit_lock);
    out->methods = (u32)g_jit_methods + g_nwaiting;
    out->waiting = g_nwaiting;
    out->refused = (u32)g_jit_refused;
    out->code_bytes = g_code_bytes;
    out->page_bytes = g_page_bytes;
    out->from_framework = g_jit_from[0];
    out->from_app = g_jit_from[1];
    out->compiled = g_jit_compiled;
    out->compiles = g_compiles;
    out->compile_ns = mg_ticks_ns(g_compile_ticks);
    out->compile_longest_ns = mg_ticks_ns(g_compile_longest);
    out->take_ns = mg_ticks_ns(g_take_ticks);
    out->unbound_taken = g_unbound_taken;
    out->rebound = g_rebound;
    mg_lock_release(&g_jit_lock);
    out->calls_fast = g_dvm_calls_fast;
    out->calls_declined = g_dvm_calls_declined;
    {
        u32 k;
        for (k = 0; k < DVM_DECLINES; k++) out->declined_why[k] = g_dvm_calls_declined_why[k];
    }
    out->calls_general = g_dvm_calls_general;
}

/*
 * Under g_jit_lock: the code of the methods that do calls in place (or of all of them) forgotten, the methods interpreted
 * until they are hot again and compiled anew (or their code taken from the caches again, its table filled as things are
 * then). The code itself stays where it is, never freed: a thread may be running it (a frame that is, or that called out
 * from it, goes on in it until it hands the frame back or returns). Those waiting for their page are taken off the list of
 * it, unpublished. How many methods' code it was.
 */
static u32 forget(bool all)
{
    u32 i, kept = 0, n = 0, published = 0;
    for (i = 0; i < g_ncompiled; i++) {
        mg_dvm_method *m = g_compiled[i];
        mg_dvm_jit_code *c = m->jit;
        if (!c) continue;
        if (!all && !c->in_place) {
            g_compiled[kept++] = m;
            continue;
        }
        m->jit = NULL;
        m->jit_backs = 0;
        m->jit_state = 0;
        published++;
    }
    g_ncompiled = kept;
    for (i = 0, kept = 0; i < g_nwaiting; i++) {
        if (!all && !g_waiting[i].c->in_place) {
            g_waiting[kept++] = g_waiting[i];
            continue;
        }
        g_waiting[i].m->jit_backs = 0;
        g_waiting[i].m->jit_state = 0;
        free(g_waiting[i].c);
        n++;
    }
    g_nwaiting = kept;
    mg_atomic_add(&g_jit_methods, -(i32)published);
    return n + published;
}

u32 mg_dvm_jit_hooks_on(void)
{
    u32 n = 0;
    bool first = false;
    if (g_jit_hooks) return 0;
    mg_lock_acquire(&g_jit_lock);
    if (!g_jit_hooks) {
        g_jit_hooks = true;
        first = true;
        n = forget(false);
    }
    mg_lock_release(&g_jit_lock);
    if (first)
        mg_info("jit: the app hooks methods: a call compiled to be done in place looks at its method's hook first, and the code of %u methods "
                "compiled before, whose calls do not, is forgotten (compiled again when hot)",
                (unsigned)n);
    return n;
}

u32 mg_dvm_jit_forget_all(void)
{
    u32 n;
    mg_lock_acquire(&g_jit_lock);
    n = forget(true);
    mg_lock_release(&g_jit_lock);
    return n;
}

/*
 * Whether a method's code is as this back end compiles it, as far as can be told without compiling it again: it begins
 * with the way in (emit_prologue), and nowhere in it are 64 bytes of zeros, which no back end emits (Thumb-2's 0x0000 is a
 * movs r0, r0 it never writes, A64's 0 an undefined instruction, x86's 00 00 an add through rax). Code a cache keeps that
 * is not -- zeros where the code should be, in a record whose sum was made over them -- was run from its first byte into
 * what followed, with none of the registers the code works with set: on 0.1.0.850's phones the same fault at every
 * start, "executing at" the first address past the cache file's view after a run through zeros (Settings, the Play
 * Store), or a read through another method's code with registers of no meaning (WhatsApp, LocalSend, ByeByeDPI, MAX).
 * The way in emitted here into a buffer of the stack's, as the back end emits it.
 */
bool mg_dvm_jit_code_looks_compiled(const void *code, size_t size)
{
    jit_unit want[64];
    emitter e;
    const u8 *p = (const u8 *)code;
    size_t i, zeros = 0;
    memset(&e, 0, sizeof(e));
    e.b = want;
    e.cap = (u32)MG_COUNT(want);
    emit_prologue(&e);
    if (!code || !size) return false;
    /* (The buffer holds any back end's way in: a few units.) */
    if (!e.failed && e.n && e.n < e.cap && (size < sizeof(jit_unit) * e.n || memcmp(code, want, sizeof(jit_unit) * e.n))) return false;
    for (i = 0; i < size; i++) {
        zeros = p[i] ? 0 : zeros + 1;
        if (zeros >= 64) return false;
    }
    return true;
}

/*
 * A method's code from a cache (mg_dvm_jit_cache_take, under g_jit_lock): its table filled from its records as things are
 * now, then the code run where the cache's view has it, or copied to the JIT's pages as compiled code is. Refused where a
 * function it calls is not this back end's, where it does calls in place without looking at hooks in an app that hooks (it
 * is compiled anew instead), or where there is no memory.
 */
bool mg_dvm_jit_install(mg_dvm_method *m, const mg_dvm_jit_image *img)
{
    mg_dvm_jit_code *c;
    u32 i;
    if (!img->size || img->nrefs > 0xFFFF || (g_jit_hooks && img->in_place && !img->hook_checks)) return false;
    c = new_code(m, img->nentries, 0);
    if (!c) return false;
    c->table = (mg_addr *)calloc(img->nrefs ? img->nrefs : 1, sizeof(mg_addr));
    if (!c->table) {
        free(c);
        return false;
    }
    c->refs = img->refs;
    c->nrefs = (u16)img->nrefs;
    for (i = 0; i < img->nrefs; i++) {
        const mg_dvm_jit_ref *r = &img->refs[i];
        int b = bind_ref(m, r, &c->table[i]);
        /*
         * Refused: a function this back end has not got; and, for now, a static field of a class being initialised, which
         * the code would hand the frame back at every turn until the initialiser returns (taken later, or compiled).
         */
        if ((b == BIND_NEVER && r->kind == JIT_REF_FN) ||
            (b == BIND_LATER && r->kind == JIT_REF_SFIELD && r->idx < m->cls->dex->nfield && mg_dvm_cached_field(m->cls->dex, r->idx) &&
             mg_dvm_cached_field(m->cls->dex, r->idx)->cls->state == DVM_CS_INITIALIZING)) {
            free(c->table);
            free(c);
            return false;
        }
        c->unbound += b == BIND_LATER;
    }
    c->size = img->size;
    c->in_place = img->in_place;
    c->hook_checks = img->hook_checks;
    c->origin = img->origin;
    memcpy(c->entries, img->entries, sizeof(c->entries[0]) * img->nentries);
    c->nentries = img->nentries;
    if (img->view) {
        /*
         * Run where the cache's view has it: published at once, its pages the file's, shared with every process that maps
         * it. (The instruction cache flushed for it all the same: its bytes came in through the data side.)
         */
        c->pages = (u8 *)img->code;
        mg_icache_flush(c->pages, img->size);
        c->run = (int (*)(mg_dvm_jit_ctx *, const void *))(void *)((mg_addr)c->pages | JIT_CODE_BIT);
        publish(m, c);
    } else if (!place(m, c, (const jit_unit *)(const void *)img->code, img->size)) {
        free(c->table);
        free(c);
        return false;
    }
    g_jit_from[img->origin == MG_DVM_JIT_FROM_APP ? 1 : 0]++;
    g_unbound_taken += c->unbound;
    if (g_jit_trace)
        mg_info("jit: %s.%s%s taken from the %s's cache: %u bytes of %s, %u entries in its table (%u not had yet)", m->cls->name, m->name, m->sig,
                img->origin == MG_DVM_JIT_FROM_APP ? "app" : "framework", (unsigned)img->size, JIT_ISA, (unsigned)img->nrefs, (unsigned)c->unbound);
    return true;
}

/*
 * The entries still to be had looked for again (mg_dvm_jit_run, every so many entries into the code: twice as many each
 * time), each one had stored whole, for the code's next read of it. After some million entries the rest are given up: what
 * a method names on a path it never takes is never resolved, and its code hands back there as it did.
 */
void mg_dvm_jit_rebind(mg_dvm_jit_code *c)
{
    u32 i, left = 0;
    mg_lock_acquire(&g_jit_lock);
    if (c->unbound && c->entered >= c->rebind_at) {
        for (i = 0; i < c->nrefs; i++) {
            mg_addr v;
            if (c->table[i] != unbound_value(&c->refs[i])) continue;
            switch (bind_ref(c->m, &c->refs[i], &v)) {
            case BIND_OK:
                /* (Through a barrier: what the value leads to -- a class's statics, initialised -- is seen before it.) */
                mg_atomic_cas_ptr((void *volatile *)&c->table[i], (void *)c->table[i], (void *)v);
                g_rebound++;
                break;
            case BIND_LATER:
                left++;
                break;
            default:
                break;
            }
        }
        c->rebind_at = c->entered < (1u << 20) ? c->entered * 2 + 2 : ~0u;
        c->unbound = (u16)(c->rebind_at == ~0u ? 0 : left);
    }
    mg_lock_release(&g_jit_lock);
}

u32 mg_dvm_jit_list(mg_dvm_method ***methods, mg_dvm_jit_code ***codes)
{
    u32 i, n;
    mg_lock_acquire(&g_jit_lock);
    n = g_ncompiled;
    *methods = (mg_dvm_method **)malloc(sizeof(**methods) * (n ? n : 1));
    *codes = (mg_dvm_jit_code **)malloc(sizeof(**codes) * (n ? n : 1));
    if (!*methods || !*codes) {
        n = 0;
    } else {
        for (i = 0; i < n; i++) {
            (*methods)[i] = g_compiled[i];
            (*codes)[i] = g_compiled[i]->jit;
        }
    }
    mg_lock_release(&g_jit_lock);
    return n;
}

int mg_dvm_jit_enter(mg_dvm_thread *t, mg_dvm_frame *f, mg_dvm_method *m, mg_dvm_reg *regs, u32 pc, u32 *next, mg_jvalue *res)
{
    mg_dvm_jit_code *c = m->jit;
    u32 at;
    if (!c) {
        if (m->jit_state == 1 || m->jit_state == 2) return 0;
        mg_lock_acquire(&g_jit_lock);
        if (m->jit_state == 4 || !m->jit_state) {
            /*
             * Its code from the caches, where an earlier run compiled it (marked 4 as it was linked: at its first call or jump
             * back; or found now, at its threshold); else compiled, at its threshold. A marked one whose cached code is refused
             * is compiled when it is hot, as any other. (The JIT's own time, for the processor's profile and its line, and
             * the caches': under the lock.)
             */
            const bool marked = m->jit_state == 4;
            const u8 was = mg_dvm_doing(t, DVM_DOING_JIT);
            const u64 began = mg_time_ticks();
            if (mg_dvm_jit_cache_take(m)) {
                g_take_ticks += mg_time_ticks() - began;
            } else if (marked) {
                m->jit_state = 0;
                m->jit_backs = 0;
            } else {
                u64 took;
                if (!compile(m)) refuse(m);
                took = mg_time_ticks() - began;
                g_compile_ticks += took;
                if (took > g_compile_longest) g_compile_longest = took;
                g_compiles++;
            }
            mg_dvm_doing(t, was);
        }
        /* Its page, and the methods' with it, made executable once they have waited long enough. */
        if (g_nwaiting && mg_time_monotonic_ns() - g_fill_since >= JIT_WAIT_NS) fill_done();
        /* Still waiting: looked at again after as many more calls and jumps back. */
        if (m->jit_state == 3) m->jit_backs = 0;
        mg_lock_release(&g_jit_lock);
        c = m->jit;
        if (!c) return 0;
    }
    if (!(at = mg_dvm_jit_entry(c, pc))) return 0;
    return mg_dvm_jit_run(t, f, c, regs, at, next, res);
}

bool mg_dvm_jit_holds(mg_addr pc)
{
    i32 n = g_nregions, i;
    pc = MG_CODE_ADDR(pc);
    for (i = 0; i < n; i++)
        if (pc >= g_regions[i].lo && pc < g_regions[i].hi) return true;
    return false;
}

/*
 * Why a method runs interpreted (mg_dvm_internal.h): its state, and for one tried, its instructions walked as compile walks
 * them now -- on an emitter of its own, the code thrown away -- for what it hands back (by opcode, the most first), its
 * loops and those of them compiled whole, and the run of instructions its start begins with. What was not resolved when it
 * was compiled may be now: the walk says what the JIT would do now, the entries what it did.
 */
void mg_dvm_jit_explain(mg_dvm_method *m, char *out, size_t size)
{
    emitter e;
    u8 *handback, *dear, *target;
    u16 by_op[256];
    u32 pc, loops = 0, whole = 0, run = 0, exits = 0, k;
    size_t at;
    bool start;
    out[0] = 0;
    if (!g_dvm_jit_threshold) {
        snprintf(out, size, "the JIT is off");
        return;
    }
    if (!m->insns) {
        snprintf(out, size, "no bytecode");
        return;
    }
    if (m->jit_state == 0) {
        snprintf(out, size, "not compiled yet: %u of %u jumps back and calls", (unsigned)m->jit_backs, (unsigned)g_dvm_jit_threshold);
        return;
    }
    if (m->jit_state == 3) {
        snprintf(out, size, "compiled, waiting for its page to be made executable");
        return;
    }
    if (m->regs > 1000 || m->ninsns == 0 || m->ninsns > 65535) {
        snprintf(out, size, "refused: too large (%u registers, %u code units)", (unsigned)m->regs, (unsigned)m->ninsns);
        return;
    }
    handback = (u8 *)calloc(m->ninsns, 1);
    dear = (u8 *)calloc(m->ninsns, 1);
    target = (u8 *)calloc(m->ninsns, 1);
    if (!handback || !dear || !target) {
        free(handback);
        free(dear);
        free(target);
        return;
    }
    memset(by_op, 0, sizeof(by_op));
    memset(&e, 0, sizeof(e));
    e.m = m;
    mg_lock_acquire(&g_jit_lock);
    for (pc = 0; pc < m->ninsns;) {
        u32 n = mg_dvm_insn_units(m->insns, m->ninsns, pc);
        if (!n) break;
        e.dear = false;
        if (compile_insn(&e, m, pc)) {
            dear[pc] = e.dear;
        } else {
            u32 op = m->insns[pc] & 0xFF;
            /* (Marked as compile marks it: a throw's and a move-exception's are cold, and a loop is compiled whole past them.) */
            handback[pc] = op == 0x27 || op == 0x0d ? 2 : 1;
            /* (A switch's or an array's data, never run, is not counted.) */
            if (op) {
                exits++;
                if (by_op[op] < 0xFFFF) by_op[op]++;
            }
        }
        pc += n;
    }
    /* (Every loop, by its head: the target of a jump back; and those compiled whole, as compile keeps them.) */
    for (pc = 0; pc < m->ninsns;) {
        u16 w = m->insns[pc];
        u32 op = w & 0xFF, n = mg_dvm_insn_units(m->insns, m->ninsns, pc);
        i32 off = 1;
        if (!n) break;
        if (op == 0x28) off = (i8)(w >> 8);
        else if (op == 0x29) off = (i16)m->insns[pc + 1];
        else if (op == 0x2a) off = (i32)((u32)m->insns[pc + 1] | (u32)m->insns[pc + 2] << 16);
        else if (op >= 0x32 && op <= 0x3d) off = (i16)m->insns[pc + 1];
        if (off <= 0 && (u32)((i32)pc + off) < m->ninsns && !target[(i32)pc + off]) {
            target[(i32)pc + off] = 1;
            loops++;
        }
        pc += n;
    }
    whole_loops(m, handback, dear, target);
    for (pc = 0; pc < m->ninsns; pc++) whole += target[pc];
    for (pc = 0; pc < m->ninsns && !handback[pc] && run < 4;) {
        u32 n = mg_dvm_insn_units(m->insns, m->ninsns, pc), op = m->insns[pc] & 0xFF;
        if (!n) break;
        run = op >= 0x0e && op <= 0x11 ? 4 : run + 1;
        pc += n;
    }
    start = run >= 4;
    mg_lock_release(&g_jit_lock);
    if (m->jit_state == 2) {
        at = (size_t)snprintf(out, size, "refused: %s%u of its %u loops compiled whole and its start %s", e.failed ? "the code could not be made; " : "",
                              (unsigned)whole, (unsigned)loops, start ? "an entry (it would compile now)" : "hands back within four instructions");
    } else {
        const mg_dvm_jit_code *c = m->jit;
        u32 entries = c ? c->nentries : 0, at_start = c && mg_dvm_jit_entry(c, 0) ? 1 : 0;
        at = (size_t)snprintf(out, size, "compiled, entered at %u of its %u loops%s", (unsigned)(entries - at_start), (unsigned)loops,
                              at_start ? " and at its start" : ", not at its start");
    }
    /* What it hands back, the opcodes most often in its code first. */
    if (exits && at < size) {
        at += (size_t)snprintf(out + at, size - at, "; %u instructions handed back:", (unsigned)exits);
        for (k = 0; k < 5 && at + 40 < size; k++) {
            u32 best = 0, op;
            for (op = 1; op < 256; op++)
                if (by_op[op] > by_op[best]) best = op;
            if (!by_op[best]) break;
            at += (size_t)snprintf(out + at, size - at, "%s %s x%u", k ? "," : "", mg_dvm_insn_name((u16)best), (unsigned)by_op[best]);
            by_op[best] = 0;
        }
    }
    free(e.b);
    free(e.fx);
    free(e.refs);
    free(e.vals);
    free(handback);
    free(dear);
    free(target);
}

#else

bool mg_dvm_jit_holds(mg_addr pc)
{
    (void)pc;
    return false;
}

void mg_dvm_jit_explain(mg_dvm_method *m, char *out, size_t size)
{
    (void)m;
    snprintf(out, size, "no JIT for this processor");
}

void mg_dvm_jit_start(bool on, u32 threshold, bool trace)
{
    (void)on;
    (void)threshold;
    g_jit_trace = trace;
    g_dvm_jit_threshold = 0;
}

void mg_dvm_jit_census(mg_dvm_jit_stats *out) { memset(out, 0, sizeof(*out)); }
u32 mg_dvm_jit_hooks_on(void) { return 0; }
u32 mg_dvm_jit_forget_all(void) { return 0; }
u32 mg_dvm_jit_isa(void) { return 0; }
u32 mg_dvm_jit_features(void) { return 0; }
void mg_dvm_jit_rebind(mg_dvm_jit_code *c) { c->unbound = 0; }

bool mg_dvm_jit_install(mg_dvm_method *m, const mg_dvm_jit_image *img)
{
    (void)m;
    (void)img;
    return false;
}

bool mg_dvm_jit_code_looks_compiled(const void *code, size_t size)
{
    (void)code;
    (void)size;
    return false;
}

u32 mg_dvm_jit_list(mg_dvm_method ***methods, mg_dvm_jit_code ***codes)
{
    *methods = NULL;
    *codes = NULL;
    return 0;
}

int mg_dvm_jit_enter(mg_dvm_thread *t, mg_dvm_frame *f, mg_dvm_method *m, mg_dvm_reg *regs, u32 pc, u32 *next, mg_jvalue *res)
{
    (void)t;
    (void)f;
    (void)regs;
    (void)pc;
    (void)next;
    (void)res;
    m->jit_state = 2;
    return 0;
}

#endif
