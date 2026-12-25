/*
 * The unwinder that Android's libc.so exports since Android 11 (LLVM's libunwind in bionic): _Unwind_RaiseException,
 * _Unwind_Resume, _Unwind_Backtrace and the rest, by which a C++ exception crosses the frames of an app's libraries on
 * its way to the catch. Microsoft Word, Excel and PowerPoint's libraries for x86_64 import _Unwind_Resume,
 * _Unwind_Backtrace and _Unwind_GetIP from libc.so: their libc++_shared.so throws with a copy of the unwinder of its own,
 * and every cleanup on the way to the catch (a destructor in a frame of libmso20android.so, libplat.so...) ends in a call
 * of libc's _Unwind_Resume. With nothing behind that name the call came back -- it never does on Android -- and the code
 * after it ran into the stack guard's check: "stack corruption detected", abort() three seconds into the app's start
 * (0.1.0.758, issue #47).
 *
 * This is the unwinder of the ABIs whose unwind tables are DWARF's call frame information: x86_64, arm64-v8a and x86.
 * A library's .eh_frame is found through its .eh_frame_hdr (PT_GNU_EH_FRAME), as LLVM's finds it through
 * dl_iterate_phdr. armeabi-v7a's tables are ARM's own (.ARM.exidx) and are not read here.
 *
 * Where one copy of LLVM's unwinder raises an exception and this one resumes it, the two must agree on the frame the
 * search phase stopped at: it is told by that frame's stack pointer (private_2), as LLVM's has it, not by its CFA as
 * libgcc's has it. _Unwind_GetCFA answers the stack pointer as well, _Unwind_SetIP moves the stack pointer by the
 * frame's DW_CFA_GNU_args_size, and _Unwind_Backtrace gives its caller's frame first and returns what the callback
 * returned -- all as LLVM's does.
 *
 * How a frame is held: its registers by DWARF number (callee-saved ones as the frame has them; the others as they were
 * when the walk began) and its pc. The entry points that start a walk (_Unwind_RaiseException, _Unwind_Resume,
 * _Unwind_Resume_or_Rethrow, _Unwind_ForcedUnwind, _Unwind_Backtrace) are a few instructions each that write the
 * caller's registers down before any C runs, and installing a landing pad's frame is the reverse (mg_unw_jump).
 */
#include "mg_bionic.h"

#include <string.h>

#if MG_GUEST_CODE && !MG_ARCH_ARM32

/* ----------------------------------------------------------- the ABI */

enum {
    URC_NO_REASON = 0, URC_FOREIGN_EXCEPTION_CAUGHT = 1, URC_FATAL_PHASE2_ERROR = 2, URC_FATAL_PHASE1_ERROR = 3,
    URC_NORMAL_STOP = 4, URC_END_OF_STACK = 5, URC_HANDLER_FOUND = 6, URC_INSTALL_CONTEXT = 7, URC_CONTINUE_UNWIND = 8
};
enum { UA_SEARCH_PHASE = 1, UA_CLEANUP_PHASE = 2, UA_HANDLER_FRAME = 4, UA_FORCE_UNWIND = 8, UA_END_OF_STACK = 16 };

/* struct _Unwind_Exception of the 64-bit ABIs and x86: the same offsets in LLVM's and libgcc's. */
typedef struct g_unwind_exception {
    u64 exception_class;
    mg_addr exception_cleanup;   /* void (*)(int reason, struct _Unwind_Exception *) */
    gulong private_1;            /* a forced unwind's stop function; 0 for an exception */
    gulong private_2;            /* the stack pointer of the frame the search phase stopped at; a forced unwind's argument */
} g_unwind_exception;

/*
 * The registers, by DWARF number where it can be: x86_64's rax rdx rcx rbx rsi rdi rbp rsp r8-r15 (0-15); x86's eax ecx
 * edx ebx esp ebp esi edi (0-7); ARM64's x0-x30 and sp (0-31), and d8-d15 (72-79) in 32-39. Then the pc, which on the x86s
 * is the return address's own column (16, 8). The assembly below writes and reads them in this order.
 */
#if MG_ARCH_X86_64
#define NSLOT 16
#define SP_SLOT 7
#elif MG_ARCH_X86
#define NSLOT 8
#define SP_SLOT 4
#else
#define NSLOT 40
#define SP_SLOT 31
#endif
#define PC_SLOT NSLOT
#define NCOL (NSLOT + 1)

/* A DWARF register's slot, -1 for one not kept. */
static int col_of(gulong dw)
{
#if MG_ARCH_ARM64
    if (dw <= 31) return (int)dw;
    if (dw >= 72 && dw <= 79) return (int)(32 + dw - 72);
    return -1;
#elif MG_ARCH_X86_64
    return dw <= 16 ? (int)dw : -1;
#else
    return dw <= 8 ? (int)dw : -1;
#endif
}

/* ----------------------------------------------------------- reading the tables */

#define PE_OMIT 0xFF

typedef struct cie_info {
    const u8 *insns, *insns_end;
    gulong code_align;
    glong data_align;
    int ra_col;
    u8 fde_enc, lsda_enc;
    gulong personality;
    bool signal_frame, has_z;
} cie_info;

typedef struct fde_info {
    gulong pc_begin, pc_end, lsda;
    const u8 *insns, *insns_end;
    cie_info cie;
} fde_info;

static u16 rd16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 rd64(const u8 *p) { u64 v; memcpy(&v, p, 8); return v; }

static gulong uleb(const u8 **pp)
{
    const u8 *p = *pp;
    gulong v = 0;
    unsigned shift = 0;
    u8 b;
    do {
        b = *p++;
        if (shift < sizeof(gulong) * 8) v |= (gulong)(b & 0x7F) << shift;
        shift += 7;
    } while (b & 0x80);
    *pp = p;
    return v;
}

static glong sleb(const u8 **pp)
{
    const u8 *p = *pp;
    gulong v = 0;
    unsigned shift = 0;
    u8 b;
    do {
        b = *p++;
        if (shift < sizeof(gulong) * 8) v |= (gulong)(b & 0x7F) << shift;
        shift += 7;
    } while (b & 0x80);
    if (shift < sizeof(gulong) * 8 && (b & 0x40)) v |= ~(gulong)0 << shift;
    *pp = p;
    return (glong)v;
}

/* A pointer as `enc` (DW_EH_PE_*) has it; `data` the base of datarel (the .eh_frame_hdr's own start). A raw 0 stays 0. */
static bool read_ptr(const u8 **pp, u8 enc, gulong data, gulong *out)
{
    const u8 *p = *pp, *at = p;
    gulong v;
    if (enc == PE_OMIT) {
        *out = 0;
        return true;
    }
    switch (enc & 0x0F) {
    case 0x00: v = sizeof(gulong) == 8 ? (gulong)rd64(p) : (gulong)rd32(p); p += sizeof(gulong); break;
    case 0x01: v = uleb(&p); break;
    case 0x02: v = rd16(p); p += 2; break;
    case 0x03: v = rd32(p); p += 4; break;
    case 0x04: v = (gulong)rd64(p); p += 8; break;
    case 0x09: v = (gulong)sleb(&p); break;
    case 0x0A: v = (gulong)(glong)(i16)rd16(p); p += 2; break;
    case 0x0B: v = (gulong)(glong)(i32)rd32(p); p += 4; break;
    case 0x0C: v = (gulong)(i64)rd64(p); p += 8; break;
    default: return false;
    }
    if (v) {
        switch (enc & 0x70) {
        case 0x00: break;
        case 0x10: v += (gulong)at; break;
        case 0x30: if (!data) return false; v += data; break;
        default: return false;   /* textrel, funcrel, aligned: no Android compiler writes them */
        }
        if (enc & 0x80) v = *(const gulong *)v;
    }
    *pp = p;
    *out = v;
    return true;
}

/* An entry's length and where its contents end. */
static const u8 *entry_body(const u8 *p, const u8 **end)
{
    u64 len = rd32(p);
    p += 4;
    if (len == 0xFFFFFFFFu) {
        len = rd64(p);
        p += 8;
    }
    *end = p + len;
    return len ? p : NULL;
}

static bool parse_cie(const u8 *cie, cie_info *c)
{
    const u8 *end, *p = entry_body(cie, &end);
    const char *aug;
    unsigned ver;
    gulong ra;
    if (!p || rd32(p) != 0) return false;
    p += 4;
    ver = *p++;
    if (ver != 1 && ver != 3 && ver != 4) return false;
    aug = (const char *)p;
    p += strlen(aug) + 1;
    if (ver == 4) p += 2;                    /* address and segment sizes */
    if (aug[0] == 'e' && aug[1] == 'h') {    /* old GCC's eh_ptr */
        p += sizeof(gulong);
        aug += 2;
    }
    c->code_align = uleb(&p);
    c->data_align = sleb(&p);
    ra = ver == 1 ? *p++ : uleb(&p);
    c->ra_col = col_of(ra);
    c->fde_enc = 0;
    c->lsda_enc = PE_OMIT;
    c->personality = 0;
    c->signal_frame = false;
    c->has_z = aug[0] == 'z';
    if (c->has_z) {
        gulong n = uleb(&p);
        const u8 *aug_end = p + n;
        for (aug++; *aug; aug++) {
            if (*aug == 'L') c->lsda_enc = *p++;
            else if (*aug == 'R') c->fde_enc = *p++;
            else if (*aug == 'P') {
                u8 e = *p++;
                if (!read_ptr(&p, e, 0, &c->personality)) return false;
            } else if (*aug == 'S') c->signal_frame = true;
            else if (*aug == 'B' || *aug == 'G') continue;   /* ARM64's B key, MTE's tagged frames */
            else break;
        }
        p = aug_end;
    }
    c->insns = p;
    c->insns_end = end;
    return p <= end;
}

static bool parse_fde(const u8 *fde, fde_info *f)
{
    const u8 *end, *p = entry_body(fde, &end);
    gulong range;
    u32 cie_off;
    if (!p) return false;
    cie_off = rd32(p);
    if (!cie_off || !parse_cie(p - cie_off, &f->cie)) return false;
    p += 4;
    if (!read_ptr(&p, f->cie.fde_enc, 0, &f->pc_begin) || !read_ptr(&p, f->cie.fde_enc & 0x0F, 0, &range)) return false;
    f->pc_end = f->pc_begin + range;
    f->lsda = 0;
    if (f->cie.has_z) {
        gulong n = uleb(&p);
        const u8 *aug_end = p + n;
        if (f->cie.lsda_enc != PE_OMIT && !read_ptr(&p, f->cie.lsda_enc, 0, &f->lsda)) return false;
        p = aug_end;
    }
    f->insns = p;
    f->insns_end = end;
    return p <= end;
}

/* The FDE whose code holds `pc`, from the binary search table of the library's .eh_frame_hdr, or by reading .eh_frame. */
static bool find_fde(gulong pc, fde_info *f)
{
    const u8 *lo, *hi, *hdr = mg_ld_find_eh_frame_hdr(pc, &lo, &hi);
    const u8 *p;
    gulong eh_frame, count;
    if (!hdr || hdr[0] != 1) return false;
    p = hdr + 4;
    if (!read_ptr(&p, hdr[1], (gulong)hdr, &eh_frame) || !read_ptr(&p, hdr[2], (gulong)hdr, &count)) return false;
    if (hdr[3] == 0x3B && count) {
        /* Pairs of (start of the function, its FDE), each a signed 32-bit offset from the header, by start. */
        const u8 *t = p;
        gulong a = 0, b = count;
        while (b - a > 1) {
            gulong m = a + (b - a) / 2;
            if ((gulong)hdr + (gulong)(glong)(i32)rd32(t + m * 8) <= pc) a = m;
            else b = m;
        }
        if ((gulong)hdr + (gulong)(glong)(i32)rd32(t + a * 8) > pc) return false;
        if (!parse_fde(hdr + (glong)(i32)rd32(t + a * 8 + 4), f)) return false;
        return pc >= f->pc_begin && pc < f->pc_end;
    }
    /* No table: every entry of .eh_frame in turn, to its terminator. */
    for (p = (const u8 *)eh_frame; p && p >= lo && p + 4 <= hi;) {
        const u8 *end, *body = entry_body(p, &end);
        if (!body) break;
        if (rd32(body) != 0 && parse_fde(p, f) && pc >= f->pc_begin && pc < f->pc_end) return true;
        p = end;
    }
    return false;
}

/* ----------------------------------------------------------- the frame's rules */

enum { R_SAME = 0, R_UNDEF, R_OFFSET, R_VAL_OFFSET, R_REG, R_EXPR, R_VAL_EXPR };

typedef struct rule {
    u8 how;
    gulong v;   /* the offset from the CFA, the register, or the expression (its length first) */
} rule;

typedef struct row {
    rule col[NCOL];
    int cfa_col;
    glong cfa_off;
    const u8 *cfa_expr;
    gulong args_size;
    bool ra_signed;   /* ARM64: the return address is signed (DW_CFA_AARCH64_negate_ra_state) */
} row;

#define STATES 6

static void set_rule(row *r, gulong dw, u8 how, gulong v)
{
    int c = col_of(dw);
    if (c < 0) return;
    r->col[c].how = how;
    r->col[c].v = v;
}

/* Runs a CFA program until the row for `target` is made; `init` is the CIE's row, for DW_CFA_restore. */
static bool run_cfa(const u8 *p, const u8 *end, const cie_info *cie, gulong loc, gulong target, row *r, const row *init)
{
    row saved[STATES];
    int depth = 0;
    while (p < end && loc <= target) {
        u8 op = *p++;
        gulong reg, v;
        glong s;
        int c;
        switch (op & 0xC0) {
        case 0x40: loc += (op & 0x3F) * cie->code_align; continue;
        case 0x80: v = uleb(&p); set_rule(r, op & 0x3F, R_OFFSET, (gulong)((glong)v * cie->data_align)); continue;
        case 0xC0:
            c = col_of(op & 0x3F);
            if (c >= 0) r->col[c] = init ? init->col[c] : (rule){ R_SAME, 0 };
            continue;
        }
        switch (op) {
        case 0x00: break;
        case 0x01: if (!read_ptr(&p, cie->fde_enc, 0, &loc)) return false; break;
        case 0x02: loc += *p++ * cie->code_align; break;
        case 0x03: loc += rd16(p) * cie->code_align; p += 2; break;
        case 0x04: loc += rd32(p) * cie->code_align; p += 4; break;
        case 0x05: reg = uleb(&p); v = uleb(&p); set_rule(r, reg, R_OFFSET, (gulong)((glong)v * cie->data_align)); break;
        case 0x06:
            c = col_of(uleb(&p));
            if (c >= 0) r->col[c] = init ? init->col[c] : (rule){ R_SAME, 0 };
            break;
        case 0x07: set_rule(r, uleb(&p), R_UNDEF, 0); break;
        case 0x08: set_rule(r, uleb(&p), R_SAME, 0); break;
        case 0x09:
            reg = uleb(&p);
            c = col_of(uleb(&p));
            if (c < 0) return false;
            set_rule(r, reg, R_REG, (gulong)c);
            break;
        case 0x0A:
            if (depth == STATES) return false;
            saved[depth++] = *r;
            break;
        case 0x0B:
            if (!depth) return false;
            {
                /* (The CFA is the remembered one too, as LLVM's and libgcc's restore it.) */
                *r = saved[--depth];
            }
            break;
        case 0x0C: r->cfa_col = col_of(uleb(&p)); r->cfa_off = (glong)uleb(&p); r->cfa_expr = NULL; break;
        case 0x0D: r->cfa_col = col_of(uleb(&p)); r->cfa_expr = NULL; break;
        case 0x0E: r->cfa_off = (glong)uleb(&p); break;
        case 0x0F: r->cfa_expr = p; v = uleb(&p); p += v; break;
        case 0x10:
        case 0x16:
            reg = uleb(&p);
            set_rule(r, reg, op == 0x10 ? R_EXPR : R_VAL_EXPR, (gulong)p);
            v = uleb(&p);
            p += v;
            break;
        case 0x11: reg = uleb(&p); s = sleb(&p); set_rule(r, reg, R_OFFSET, (gulong)(s * cie->data_align)); break;
        case 0x12: r->cfa_col = col_of(uleb(&p)); r->cfa_off = sleb(&p) * cie->data_align; r->cfa_expr = NULL; break;
        case 0x13: r->cfa_off = sleb(&p) * cie->data_align; break;
        case 0x14: reg = uleb(&p); v = uleb(&p); set_rule(r, reg, R_VAL_OFFSET, (gulong)((glong)v * cie->data_align)); break;
        case 0x15: reg = uleb(&p); s = sleb(&p); set_rule(r, reg, R_VAL_OFFSET, (gulong)(s * cie->data_align)); break;
        case 0x2D:
#if MG_ARCH_ARM64
            r->ra_signed = !r->ra_signed;
#endif
            break;
        case 0x2E: r->args_size = uleb(&p); break;
        case 0x2F: reg = uleb(&p); v = uleb(&p); set_rule(r, reg, R_OFFSET, (gulong)(-(glong)v * cie->data_align)); break;
        default: return false;
        }
    }
    return true;
}

/* ----------------------------------------------------------- a frame */

/*
 * A frame as the personality routines and the callbacks are given it (struct _Unwind_Context). Its first word points at
 * a table of functions laid out as LLVM's AbstractUnwindCursor's virtual functions (cursor_vtable, below), since that is
 * what an app's own copy of LLVM's unwinder takes a context for: Office's libc++_shared.so has one inside it, and its
 * __gxx_personality_v0 reads the frame through that copy's _Unwind_GetLanguageSpecificData, _Unwind_SetIP and the rest,
 * which call the context's functions through that word. A frame of libc's on Android is an LLVM cursor, and so either
 * copy reads the other's; and this one's _Unwind_* read a frame of an app's own LLVM copy through its word likewise.
 */
typedef struct unw_ctx {
    const void *const *vptr;
    gulong r[NCOL];   /* the registers, and the pc last (PC_SLOT) */
    bool exact;       /* the pc is where the frame was stopped (it called no one: a signal's frame), not a return address */
    bool known;       /* fde and row are this frame's */
    fde_info fde;
    row row;
} unw_ctx;

#define CURSOR_SLOTS 17
static const void *const cursor_vtable[CURSOR_SLOTS];

static void ctx_init(unw_ctx *c, const gulong *regs)
{
    memset(c, 0, sizeof(*c));
    c->vptr = cursor_vtable + 2;
    memcpy(c->r, regs, sizeof(c->r));
}

/* A DWARF expression's value; `push` (when `with`) on the stack first, as a register's expression has the CFA. */
static bool eval(const u8 *block, const unw_ctx *c, bool with, gulong push, gulong *out)
{
    gulong st[32];
    int n = 0;
    const u8 *p = block, *end;
    gulong len = uleb(&p);
    end = p + len;
    if (with) st[n++] = push;
    while (p < end) {
        u8 op = *p++;
        gulong a, b;
        int k;
        if (n >= 31) return false;
        if (op >= 0x30 && op <= 0x4F) { st[n++] = op - 0x30u; continue; }
        if (op >= 0x50 && op <= 0x6F) {
            k = col_of(op - 0x50u);
            if (k < 0) return false;
            st[n++] = c->r[k];
            continue;
        }
        if (op >= 0x70 && op <= 0x8F) {
            k = col_of(op - 0x70u);
            if (k < 0) return false;
            st[n++] = c->r[k] + (gulong)sleb(&p);
            continue;
        }
        switch (op) {
        case 0x03: st[n++] = sizeof(gulong) == 8 ? (gulong)rd64(p) : rd32(p); p += sizeof(gulong); break;
        case 0x06: if (!n) return false; st[n - 1] = *(const gulong *)st[n - 1]; break;
        case 0x08: st[n++] = *p++; break;
        case 0x09: st[n++] = (gulong)(glong)(i8)*p++; break;
        case 0x0A: st[n++] = rd16(p); p += 2; break;
        case 0x0B: st[n++] = (gulong)(glong)(i16)rd16(p); p += 2; break;
        case 0x0C: st[n++] = rd32(p); p += 4; break;
        case 0x0D: st[n++] = (gulong)(glong)(i32)rd32(p); p += 4; break;
        case 0x0E: case 0x0F: st[n++] = (gulong)rd64(p); p += 8; break;
        case 0x10: st[n++] = uleb(&p); break;
        case 0x11: st[n++] = (gulong)sleb(&p); break;
        case 0x12: if (!n) return false; st[n] = st[n - 1]; n++; break;
        case 0x13: if (!n) return false; n--; break;
        case 0x14: if (n < 2) return false; st[n] = st[n - 2]; n++; break;
        case 0x15: k = *p++; if (k >= n) return false; st[n] = st[n - 1 - k]; n++; break;
        case 0x16: if (n < 2) return false; a = st[n - 1]; st[n - 1] = st[n - 2]; st[n - 2] = a; break;
        case 0x17: if (n < 3) return false; a = st[n - 1]; st[n - 1] = st[n - 2]; st[n - 2] = st[n - 3]; st[n - 3] = a; break;
        case 0x19: if (!n) return false; if ((glong)st[n - 1] < 0) st[n - 1] = (gulong)-(glong)st[n - 1]; break;
        case 0x1F: if (!n) return false; st[n - 1] = (gulong)-(glong)st[n - 1]; break;
        case 0x20: if (!n) return false; st[n - 1] = ~st[n - 1]; break;
        case 0x23: if (!n) return false; st[n - 1] += uleb(&p); break;
        case 0x94:
            if (!n) return false;
            k = *p++;
            a = st[n - 1];
            st[n - 1] = k == 1 ? *(const u8 *)a : k == 2 ? rd16((const u8 *)a) : k == 4 ? rd32((const u8 *)a) : *(const gulong *)a;
            break;
        case 0x96: break;
        case 0x2F: a = (gulong)(glong)(i16)rd16(p); p += 2; p += (glong)a; break;
        case 0x28:
            if (!n) return false;
            a = (gulong)(glong)(i16)rd16(p);
            p += 2;
            if (st[--n]) p += (glong)a;
            break;
        case 0x92: k = col_of(uleb(&p)); if (k < 0) return false; st[n++] = c->r[k] + (gulong)sleb(&p); break;
        default:
            if (n < 2) return false;
            b = st[--n];
            a = st[n - 1];
            switch (op) {
            case 0x1A: a &= b; break;
            case 0x1B: if (!b) return false; a = (gulong)((glong)a / (glong)b); break;
            case 0x1C: a -= b; break;
            case 0x1D: if (!b) return false; a %= b; break;
            case 0x1E: a *= b; break;
            case 0x21: a |= b; break;
            case 0x22: a += b; break;
            case 0x24: a <<= b; break;
            case 0x25: a >>= b; break;
            case 0x26: a = (gulong)((glong)a >> b); break;
            case 0x27: a ^= b; break;
            case 0x29: a = a == b; break;
            case 0x2A: a = (glong)a >= (glong)b; break;
            case 0x2B: a = (glong)a > (glong)b; break;
            case 0x2C: a = (glong)a <= (glong)b; break;
            case 0x2D: a = (glong)a < (glong)b; break;
            case 0x2E: a = a != b; break;
            default: return false;
            }
            st[n - 1] = a;
            break;
        }
    }
    if (!n) return false;
    *out = st[n - 1];
    return true;
}

/* The frame's FDE and its row at its pc: false for a pc no library's tables cover (the core's own code, a JIT's). */
static bool frame_info(unw_ctx *c)
{
    row init;
    gulong at;
    int i;
    if (c->known) return true;
    at = c->r[PC_SLOT] - (c->exact ? 0 : 1);
    if (!find_fde(at, &c->fde)) return false;
    memset(&init, 0, sizeof(init));
    init.cfa_col = -1;
    for (i = 0; i < NCOL; i++) init.col[i].how = R_SAME;
    if (!run_cfa(c->fde.cie.insns, c->fde.cie.insns_end, &c->fde.cie, 0, ~(gulong)0, &init, NULL)) return false;
    c->row = init;
    if (!run_cfa(c->fde.insns, c->fde.insns_end, &c->fde.cie, c->fde.pc_begin, at, &c->row, &init)) return false;
    c->known = true;
    return true;
}

#if MG_ARCH_ARM64
/* A return address with its pointer authentication code taken off: xpaclri, a no-op where the processor has none. */
static gulong strip_pac(gulong x)
{
    register gulong lr __asm__("x30") = x;
    __asm__("hint #7" : "+r"(lr));
    return lr;
}
#endif

/* To the frame that called this one: 1, or 0 at the end of what the tables say, -1 for tables that make no sense. */
static int step(unw_ctx *c)
{
    gulong cfa, nr[NCOL], pc;
    int i, ra;
    if (!frame_info(c)) return 0;
    if (c->row.cfa_expr) {
        if (!eval(c->row.cfa_expr, c, false, 0, &cfa)) return -1;
    } else {
        if (c->row.cfa_col < 0) return -1;
        cfa = c->r[c->row.cfa_col] + (gulong)c->row.cfa_off;
    }
    ra = c->fde.cie.ra_col;
    if (ra < 0) return -1;
    if (c->row.col[ra].how == R_UNDEF) return 0;   /* the outermost frame: a thread's start */
    memcpy(nr, c->r, sizeof(nr));
    for (i = 0; i < NCOL; i++) {
        const rule *u = &c->row.col[i];
        gulong v;
        switch (u->how) {
        case R_OFFSET: nr[i] = *(const gulong *)(cfa + u->v); break;
        case R_VAL_OFFSET: nr[i] = cfa + u->v; break;
        case R_REG: nr[i] = c->r[u->v]; break;
        case R_EXPR:
            if (!eval((const u8 *)u->v, c, true, cfa, &v)) return -1;
            nr[i] = *(const gulong *)v;
            break;
        case R_VAL_EXPR:
            if (!eval((const u8 *)u->v, c, true, cfa, &v)) return -1;
            nr[i] = v;
            break;
        default: break;
        }
    }
    pc = nr[ra];
#if MG_ARCH_ARM64
    if (c->row.ra_signed) pc = strip_pac(pc);
#endif
    if (c->row.col[SP_SLOT].how == R_SAME) nr[SP_SLOT] = cfa;
    nr[PC_SLOT] = pc;
    if (!pc) return 0;
    memcpy(c->r, nr, sizeof(nr));
    c->exact = c->fde.cie.signal_frame;
    c->known = false;
    return 1;
}

/* ----------------------------------------------------------- the phases */

typedef int (*personality_fn)(int version, int actions, u64 exception_class, g_unwind_exception *ex, unw_ctx *ctx);
typedef int (*stop_fn)(int version, int actions, u64 exception_class, g_unwind_exception *ex, unw_ctx *ctx, void *arg);
typedef int (*trace_fn)(unw_ctx *ctx, void *arg);

__attribute__((visibility("hidden"))) MG_NORETURN void mg_unw_jump(const gulong *regs);

/* Into the landing pad the personality routine set: its frame's registers, and its pc. */
static MG_NORETURN void install(const unw_ctx *c)
{
    gulong regs[NCOL];
    memcpy(regs, c->r, sizeof(regs));
    mg_unw_jump(regs);
}

static int phase1(g_unwind_exception *ex, unw_ctx *c)
{
    for (;;) {
        int s;
        if (!frame_info(c)) return URC_END_OF_STACK;
        if (c->fde.cie.personality) {
            int r = MG_GFN(personality_fn, c->fde.cie.personality)(1, UA_SEARCH_PHASE, ex->exception_class, ex, c);
            if (r == URC_HANDLER_FOUND) {
                ex->private_2 = c->r[SP_SLOT];
                return URC_NO_REASON;
            }
            if (r != URC_CONTINUE_UNWIND) return URC_FATAL_PHASE1_ERROR;
        }
        s = step(c);
        if (s == 0) return URC_END_OF_STACK;
        if (s < 0) return URC_FATAL_PHASE1_ERROR;
    }
}

static int phase2(g_unwind_exception *ex, unw_ctx *c)
{
    for (;;) {
        if (!frame_info(c)) return URC_FATAL_PHASE2_ERROR;
        if (c->fde.cie.personality) {
            bool handler = c->r[SP_SLOT] == ex->private_2;
            int r = MG_GFN(personality_fn, c->fde.cie.personality)(1, UA_CLEANUP_PHASE | (handler ? UA_HANDLER_FRAME : 0),
                                                                    ex->exception_class, ex, c);
            if (r == URC_INSTALL_CONTEXT) install(c);
            if (r != URC_CONTINUE_UNWIND) return URC_FATAL_PHASE2_ERROR;
            if (handler) {
                mg_err("guest: an exception's handler frame did not stop it in the cleanup phase (pc %p)", (void *)c->r[PC_SLOT]);
                return URC_FATAL_PHASE2_ERROR;
            }
        }
        if (step(c) <= 0) return URC_FATAL_PHASE2_ERROR;
    }
}

static int phase2_forced(g_unwind_exception *ex, unw_ctx *c)
{
    mg_addr stop = (mg_addr)ex->private_1;
    void *arg = (void *)ex->private_2;
    while (frame_info(c)) {
        if (MG_GFN(stop_fn, stop)(1, UA_FORCE_UNWIND | UA_CLEANUP_PHASE, ex->exception_class, ex, c, arg) != URC_NO_REASON)
            return URC_FATAL_PHASE2_ERROR;
        if (c->fde.cie.personality) {
            int r = MG_GFN(personality_fn, c->fde.cie.personality)(1, UA_FORCE_UNWIND | UA_CLEANUP_PHASE, ex->exception_class, ex, c);
            if (r == URC_INSTALL_CONTEXT) install(c);
            if (r != URC_CONTINUE_UNWIND) return URC_FATAL_PHASE2_ERROR;
        }
        if (step(c) <= 0) break;
    }
    MG_GFN(stop_fn, stop)(1, UA_FORCE_UNWIND | UA_CLEANUP_PHASE | UA_END_OF_STACK, ex->exception_class, ex, c, arg);
    return URC_FATAL_PHASE2_ERROR;
}

/* What the entry points below call, with their caller's registers last. (Hidden, and named by the assembly.) */
#define UNW_IMPL __attribute__((visibility("hidden"), used))

UNW_IMPL int mg_unw_raise(g_unwind_exception *ex, gulong a1, gulong a2, const gulong *regs)
{
    unw_ctx c;
    int r;
    (void)a1;
    (void)a2;
    ex->private_1 = 0;
    ex->private_2 = 0;
    ctx_init(&c, regs);
    r = phase1(ex, &c);
    if (r != URC_NO_REASON) return r;
    ctx_init(&c, regs);
    return phase2(ex, &c);
}

UNW_IMPL void mg_unw_resume(g_unwind_exception *ex, gulong a1, gulong a2, const gulong *regs)
{
    unw_ctx c;
    int r;
    (void)a1;
    (void)a2;
    ctx_init(&c, regs);
    r = ex->private_1 ? phase2_forced(ex, &c) : phase2(ex, &c);
    /* (It never returns on Android either: libunwind aborts.) */
    mg_guest_fatal("guest: _Unwind_Resume() can't return (%d), pc %p", r, (void *)regs[PC_SLOT]);
}

UNW_IMPL int mg_unw_rethrow(g_unwind_exception *ex, gulong a1, gulong a2, const gulong *regs)
{
    if (!ex->private_1) return mg_unw_raise(ex, a1, a2, regs);
    mg_unw_resume(ex, a1, a2, regs);
    return URC_FATAL_PHASE2_ERROR;
}

UNW_IMPL int mg_unw_forced(g_unwind_exception *ex, gulong stop, gulong arg, const gulong *regs)
{
    unw_ctx c;
    ex->private_1 = stop;
    ex->private_2 = arg;
    ctx_init(&c, regs);
    return phase2_forced(ex, &c);
}

UNW_IMPL int mg_unw_backtrace(gulong cb, gulong arg, gulong a2, const gulong *regs)
{
    unw_ctx c;
    (void)a2;
    ctx_init(&c, regs);
    for (;;) {
        int r = MG_GFN(trace_fn, cb)(&c, (void *)arg);
        if (r != URC_NO_REASON) return r;
        if (step(&c) <= 0) return URC_END_OF_STACK;
    }
}

/* ----------------------------------------------------------- the entry points */

/*
 * Each writes its caller's registers into the slots' order on its own stack -- the stack pointer as it is after the
 * return, and the return address as the pc -- and calls the C above with them as its fourth argument. mg_unw_jump is
 * the reverse: every register of the slots, the stack pointer, and on to the pc; what it moves onto the new stack goes
 * below its pointer, where the frame's callees were.
 */
#if MG_ARCH_X86_64
#define ENTRY(name, impl)                                                                                                   \
    ".globl " #name "\n.hidden " #name "\n.type " #name ",@function\n" #name ":\n"                                         \
    "    subq $0x98, %rsp\n"                                                                                               \
    "    movq %rax, 0(%rsp)\n    movq %rdx, 8(%rsp)\n    movq %rcx, 16(%rsp)\n    movq %rbx, 24(%rsp)\n"                   \
    "    movq %rsi, 32(%rsp)\n    movq %rdi, 40(%rsp)\n    movq %rbp, 48(%rsp)\n"                                          \
    "    leaq 0xa0(%rsp), %rax\n    movq %rax, 56(%rsp)\n"                                                                 \
    "    movq %r8, 64(%rsp)\n    movq %r9, 72(%rsp)\n    movq %r10, 80(%rsp)\n    movq %r11, 88(%rsp)\n"                   \
    "    movq %r12, 96(%rsp)\n    movq %r13, 104(%rsp)\n    movq %r14, 112(%rsp)\n    movq %r15, 120(%rsp)\n"              \
    "    movq 0x98(%rsp), %rax\n    movq %rax, 128(%rsp)\n"                                                                \
    "    movq %rsp, %rcx\n"                                                                                                \
    "    call " #impl "\n"                                                                                                 \
    "    addq $0x98, %rsp\n"                                                                                               \
    "    ret\n"                                                                                                            \
    ".size " #name ", .-" #name "\n"
__asm__(".text\n"
        ENTRY(mg_unw_entry_raise, mg_unw_raise)
        ENTRY(mg_unw_entry_resume, mg_unw_resume)
        ENTRY(mg_unw_entry_rethrow, mg_unw_rethrow)
        ENTRY(mg_unw_entry_forced, mg_unw_forced)
        ENTRY(mg_unw_entry_backtrace, mg_unw_backtrace)
        ".globl mg_unw_jump\n.hidden mg_unw_jump\n.type mg_unw_jump,@function\nmg_unw_jump:\n"
        "    movq 56(%rdi), %rax\n"   /* the new stack pointer, less room for rdi and the pc */
        "    subq $16, %rax\n"
        "    movq %rax, 56(%rdi)\n"
        "    movq 40(%rdi), %rbx\n"
        "    movq %rbx, 0(%rax)\n"
        "    movq 128(%rdi), %rbx\n"
        "    movq %rbx, 8(%rax)\n"
        "    movq 0(%rdi), %rax\n    movq 8(%rdi), %rdx\n    movq 16(%rdi), %rcx\n    movq 24(%rdi), %rbx\n"
        "    movq 32(%rdi), %rsi\n    movq 48(%rdi), %rbp\n"
        "    movq 64(%rdi), %r8\n    movq 72(%rdi), %r9\n    movq 80(%rdi), %r10\n    movq 88(%rdi), %r11\n"
        "    movq 96(%rdi), %r12\n    movq 104(%rdi), %r13\n    movq 112(%rdi), %r14\n    movq 120(%rdi), %r15\n"
        "    movq 56(%rdi), %rsp\n"
        "    popq %rdi\n"
        "    ret\n"
        ".size mg_unw_jump, .-mg_unw_jump\n");
#elif MG_ARCH_X86
/* (cdecl: the arguments on the stack. 60 bytes keep the call's stack 16-aligned: 12 at the entry, as Android's x86 has it.) */
#define ENTRY(name, impl)                                                                                                   \
    ".globl " #name "\n.hidden " #name "\n.type " #name ",@function\n" #name ":\n"                                         \
    "    subl $60, %esp\n"                                                                                                 \
    "    movl %eax, 16(%esp)\n    movl %ecx, 20(%esp)\n    movl %edx, 24(%esp)\n    movl %ebx, 28(%esp)\n"                 \
    "    leal 64(%esp), %eax\n    movl %eax, 32(%esp)\n"                                                                   \
    "    movl %ebp, 36(%esp)\n    movl %esi, 40(%esp)\n    movl %edi, 44(%esp)\n"                                          \
    "    movl 60(%esp), %eax\n    movl %eax, 48(%esp)\n"                                                                   \
    "    movl 64(%esp), %eax\n    movl %eax, 0(%esp)\n"                                                                    \
    "    movl 68(%esp), %eax\n    movl %eax, 4(%esp)\n"                                                                    \
    "    movl 72(%esp), %eax\n    movl %eax, 8(%esp)\n"                                                                    \
    "    leal 16(%esp), %eax\n    movl %eax, 12(%esp)\n"                                                                   \
    "    call " #impl "\n"                                                                                                 \
    "    addl $60, %esp\n"                                                                                                 \
    "    ret\n"                                                                                                            \
    ".size " #name ", .-" #name "\n"
__asm__(".text\n"
        ENTRY(mg_unw_entry_raise, mg_unw_raise)
        ENTRY(mg_unw_entry_resume, mg_unw_resume)
        ENTRY(mg_unw_entry_rethrow, mg_unw_rethrow)
        ENTRY(mg_unw_entry_forced, mg_unw_forced)
        ENTRY(mg_unw_entry_backtrace, mg_unw_backtrace)
        ".globl mg_unw_jump\n.hidden mg_unw_jump\n.type mg_unw_jump,@function\nmg_unw_jump:\n"
        "    movl 4(%esp), %eax\n"
        "    movl 16(%eax), %edx\n"   /* the new stack pointer, less room for eax and the pc */
        "    subl $8, %edx\n"
        "    movl %edx, 16(%eax)\n"
        "    movl 0(%eax), %ecx\n"
        "    movl %ecx, 0(%edx)\n"
        "    movl 32(%eax), %ecx\n"
        "    movl %ecx, 4(%edx)\n"
        "    movl 4(%eax), %ecx\n    movl 8(%eax), %edx\n    movl 12(%eax), %ebx\n"
        "    movl 20(%eax), %ebp\n    movl 24(%eax), %esi\n    movl 28(%eax), %edi\n"
        "    movl 16(%eax), %esp\n"
        "    popl %eax\n"
        "    ret\n"
        ".size mg_unw_jump, .-mg_unw_jump\n");
#else
/* (x18 is Windows' own, the thread's TEB: written down, never put back.) */
#define ENTRY(name, impl)                                                                                                   \
    ".globl " #name "\n.hidden " #name "\n.type " #name ",%function\n" #name ":\n"                                         \
    "    sub sp, sp, #336\n"                                                                                               \
    "    stp x0, x1, [sp, #0]\n    stp x2, x3, [sp, #16]\n    stp x4, x5, [sp, #32]\n    stp x6, x7, [sp, #48]\n"          \
    "    stp x8, x9, [sp, #64]\n    stp x10, x11, [sp, #80]\n    stp x12, x13, [sp, #96]\n    stp x14, x15, [sp, #112]\n"  \
    "    stp x16, x17, [sp, #128]\n    stp x18, x19, [sp, #144]\n    stp x20, x21, [sp, #160]\n"                           \
    "    stp x22, x23, [sp, #176]\n    stp x24, x25, [sp, #192]\n    stp x26, x27, [sp, #208]\n"                           \
    "    stp x28, x29, [sp, #224]\n    str x30, [sp, #240]\n"                                                              \
    "    add x16, sp, #336\n    str x16, [sp, #248]\n"                                                                     \
    "    stp d8, d9, [sp, #256]\n    stp d10, d11, [sp, #272]\n    stp d12, d13, [sp, #288]\n    stp d14, d15, [sp, #304]\n" \
    "    str x30, [sp, #320]\n"                                                                                            \
    "    mov x3, sp\n"                                                                                                     \
    "    bl " #impl "\n"                                                                                                   \
    "    ldr x30, [sp, #240]\n"                                                                                            \
    "    add sp, sp, #336\n"                                                                                               \
    "    ret\n"                                                                                                            \
    ".size " #name ", .-" #name "\n"
__asm__(".text\n"
        ENTRY(mg_unw_entry_raise, mg_unw_raise)
        ENTRY(mg_unw_entry_resume, mg_unw_resume)
        ENTRY(mg_unw_entry_rethrow, mg_unw_rethrow)
        ENTRY(mg_unw_entry_forced, mg_unw_forced)
        ENTRY(mg_unw_entry_backtrace, mg_unw_backtrace)
        ".globl mg_unw_jump\n.hidden mg_unw_jump\n.type mg_unw_jump,%function\nmg_unw_jump:\n"
        "    ldr x16, [x0, #248]\n"
        "    ldr x30, [x0, #320]\n"   /* the pc, which ret goes to */
        "    ldp d8, d9, [x0, #256]\n    ldp d10, d11, [x0, #272]\n    ldp d12, d13, [x0, #288]\n    ldp d14, d15, [x0, #304]\n"
        "    ldp x2, x3, [x0, #16]\n    ldp x4, x5, [x0, #32]\n    ldp x6, x7, [x0, #48]\n    ldp x8, x9, [x0, #64]\n"
        "    ldp x10, x11, [x0, #80]\n    ldp x12, x13, [x0, #96]\n    ldp x14, x15, [x0, #112]\n"
        "    ldr x19, [x0, #152]\n    ldp x20, x21, [x0, #160]\n    ldp x22, x23, [x0, #176]\n    ldp x24, x25, [x0, #192]\n"
        "    ldp x26, x27, [x0, #208]\n    ldp x28, x29, [x0, #224]\n"
        "    mov sp, x16\n"
        "    ldp x0, x1, [x0, #0]\n"
        "    ret\n"
        ".size mg_unw_jump, .-mg_unw_jump\n");
#endif

#define UNW_ASM __attribute__((visibility("hidden")))
UNW_ASM int mg_unw_entry_raise(g_unwind_exception *ex);
UNW_ASM void mg_unw_entry_resume(g_unwind_exception *ex);
UNW_ASM int mg_unw_entry_rethrow(g_unwind_exception *ex);
UNW_ASM int mg_unw_entry_forced(g_unwind_exception *ex, mg_addr stop, void *arg);
UNW_ASM int mg_unw_entry_backtrace(mg_addr cb, void *arg);

/* ----------------------------------------------------------- a frame as LLVM's cursor */

/* unw_proc_info_t of LLVM's libunwind, where the ABI's tables are DWARF's. */
typedef struct g_proc_info {
    gulong start_ip, end_ip, lsda, handler, gp, flags;
    u32 format, unwind_info_size;
    gulong unwind_info, extra;
} g_proc_info;

/* LLVM's register numbers are DWARF's on these ABIs; -1 the pc (UNW_REG_IP) and -2 the stack pointer (UNW_REG_SP). */
static int slot_of(int reg) { return reg == -1 ? PC_SLOT : reg == -2 ? SP_SLOT : reg >= 0 ? col_of((gulong)reg) : -1; }

static void cur_dtor(unw_ctx *c) { (void)c; }
static bool cur_valid_reg(unw_ctx *c, int reg) { (void)c; return slot_of(reg) >= 0; }
static gulong cur_get_reg(unw_ctx *c, int reg) { int k = slot_of(reg); return k >= 0 ? c->r[k] : 0; }
/* (The pc set leaves the frame's tables as they were: setInfoBasedOnIPRegister moves them, after getInfo has read the old.) */
static void cur_set_reg(unw_ctx *c, int reg, gulong v)
{
    int k = slot_of(reg);
    if (k >= 0) c->r[k] = v;
}
static bool cur_valid_float_reg(unw_ctx *c, int reg) { (void)c; (void)reg; return false; }
static double cur_get_float_reg(unw_ctx *c, int reg) { (void)c; (void)reg; return 0; }
static void cur_set_float_reg(unw_ctx *c, int reg, double v) { (void)c; (void)reg; (void)v; }
static int cur_step(unw_ctx *c, bool stage2) { (void)stage2; return step(c); }
static void cur_get_info(unw_ctx *c, g_proc_info *info)
{
    memset(info, 0, sizeof(*info));
    if (!frame_info(c)) return;
    info->start_ip = c->fde.pc_begin;
    info->end_ip = c->fde.pc_end;
    info->lsda = c->fde.lsda;
    info->handler = c->fde.cie.personality;
    info->gp = c->row.args_size;
    info->unwind_info = (gulong)c->fde.insns;
}
static void cur_jumpto(unw_ctx *c) { install(c); }
static bool cur_is_signal_frame(unw_ctx *c) { return c->exact; }
static bool cur_function_name(unw_ctx *c, char *buf, size_t size, gulong *off) { (void)c; (void)buf; (void)size; (void)off; return false; }
static void cur_set_info_ip(unw_ctx *c, bool is_return_address)
{
    c->exact = !is_return_address;
    c->known = false;
}
static const char *cur_register_name(unw_ctx *c, int reg) { (void)c; (void)reg; return "unknown register"; }

/* The Itanium ABI's table: the offset to the top and the type before the first function, which the word points at. */
static const void *const cursor_vtable[CURSOR_SLOTS] = {
    NULL, NULL,
    (const void *)cur_dtor, (const void *)cur_dtor, (const void *)cur_valid_reg, (const void *)cur_get_reg,
    (const void *)cur_set_reg, (const void *)cur_valid_float_reg, (const void *)cur_get_float_reg,
    (const void *)cur_set_float_reg, (const void *)cur_step, (const void *)cur_get_info, (const void *)cur_jumpto,
    (const void *)cur_is_signal_frame, (const void *)cur_function_name, (const void *)cur_set_info_ip,
    (const void *)cur_register_name,
};

/* ----------------------------------------------------------- the rest of the interface */

/* Each reads the frame through its first word, as LLVM's own do: one of this unwinder's or one of an app's copy of LLVM's. */
enum { V_VALID_REG = 0, V_GET_REG = 1, V_SET_REG = 2, V_GET_INFO = 7, V_IS_SIGNAL = 9, V_SET_INFO_IP = 11 };
typedef struct g_cursor {
    const mg_addr *vptr;
} g_cursor;
#define VCALL(c, i, type) MG_GFN(type, ((const g_cursor *)(c))->vptr[2 + (i)])

static gulong get_reg(void *c, int reg)
{
    if (!VCALL(c, V_VALID_REG, bool (*)(void *, int))(c, reg)) return 0;
    return VCALL(c, V_GET_REG, gulong (*)(void *, int))(c, reg);
}
/* As LLVM's __unw_set_reg: a new pc moves the frame's tables, and a call's pushed arguments, which the landing pad finds
   popped, move the stack pointer (DW_CFA_GNU_args_size). */
static void set_reg(void *c, int reg, gulong v)
{
    g_proc_info info;
    if (!VCALL(c, V_VALID_REG, bool (*)(void *, int))(c, reg)) return;
    VCALL(c, V_SET_REG, void (*)(void *, int, gulong))(c, reg, v);
    if (reg != -1) return;
    VCALL(c, V_GET_INFO, void (*)(void *, g_proc_info *))(c, &info);
    VCALL(c, V_SET_INFO_IP, void (*)(void *, bool))(c, false);
    if (info.gp) VCALL(c, V_SET_REG, void (*)(void *, int, gulong))(c, -2, get_reg(c, -2) + info.gp);
}
static bool get_info(void *c, g_proc_info *info)
{
    VCALL(c, V_GET_INFO, void (*)(void *, g_proc_info *))(c, info);
    return info->end_ip != 0;
}

static gulong g_get_gr(void *c, int i) { return get_reg(c, i); }
static void g_set_gr(void *c, int i, gulong v) { set_reg(c, i, v); }
static gulong g_get_ip(void *c) { return get_reg(c, -1); }
static gulong g_get_ip_info(void *c, int *before)
{
    if (before) *before = VCALL(c, V_IS_SIGNAL, bool (*)(void *))(c) ? 1 : 0;
    return get_reg(c, -1);
}
static void g_set_ip(void *c, gulong v) { set_reg(c, -1, v); }
static gulong g_get_cfa(void *c) { return get_reg(c, -2); }
static gulong g_get_lsda(void *c)
{
    g_proc_info info;
    return get_info(c, &info) ? info.lsda : 0;
}
static gulong g_get_region_start(void *c)
{
    g_proc_info info;
    return get_info(c, &info) ? info.start_ip : 0;
}
static gulong g_get_rel_base(unw_ctx *c) { (void)c; return 0; }
static void *g_find_enclosing_function(void *pc)
{
    fde_info f;
    return find_fde((gulong)pc, &f) ? (void *)f.pc_begin : NULL;
}
static void g_delete_exception(g_unwind_exception *ex)
{
    typedef void (*cleanup_fn)(int reason, g_unwind_exception *ex);
    if (ex && ex->exception_cleanup) MG_GFN(cleanup_fn, ex->exception_cleanup)(URC_FOREIGN_EXCEPTION_CAUGHT, ex);
}

const mg_sym mg_tab_unwind[] = {
    MG_WRAP("_Unwind_RaiseException", mg_unw_entry_raise),
    MG_WRAP("_Unwind_Resume", mg_unw_entry_resume),
    MG_WRAP("_Unwind_Resume_or_Rethrow", mg_unw_entry_rethrow),
    MG_WRAP("_Unwind_ForcedUnwind", mg_unw_entry_forced),
    MG_WRAP("_Unwind_Backtrace", mg_unw_entry_backtrace),
    MG_WRAP("_Unwind_DeleteException", g_delete_exception),
    MG_WRAP("_Unwind_GetGR", g_get_gr),
    MG_WRAP("_Unwind_SetGR", g_set_gr),
    MG_WRAP("_Unwind_GetIP", g_get_ip),
    MG_WRAP("_Unwind_GetIPInfo", g_get_ip_info),
    MG_WRAP("_Unwind_SetIP", g_set_ip),
    MG_WRAP("_Unwind_GetCFA", g_get_cfa),
    MG_WRAP("_Unwind_GetLanguageSpecificData", g_get_lsda),
    MG_WRAP("_Unwind_GetRegionStart", g_get_region_start),
    MG_WRAP("_Unwind_GetDataRelBase", g_get_rel_base),
    MG_WRAP("_Unwind_GetTextRelBase", g_get_rel_base),
    MG_WRAP("_Unwind_FindEnclosingFunction", g_find_enclosing_function),
    MG_END
};

#else

const mg_sym mg_tab_unwind[] = { MG_END };

#endif
