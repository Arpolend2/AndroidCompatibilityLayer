/*
 * A virtual x18: code that uses x18 as a register of its own, rewritten as it is loaded so that none of its instructions
 * touches the real x18 (arm64/mg_patch_arm64.c says the rest of what is rewritten in an ARM64 library).
 *
 * On Windows ARM64 x18 is the thread's TEB, and it is never the user's: every entry from user mode loads it with the
 * KPCR before anything is saved, and every return to user mode loads it with the TEB (docs/DESKTOP.md, "The guest's thread
 * pointer in TPIDR_EL0, and code that uses x18"). A value code of its own puts there is lost at the thread's next
 * interrupt (the clock's, every millisecond or so), system call or exception, and any call into the core or Windows, or an
 * exception, while such a value is there breaks Windows' code, which reads the TEB through x18. Android's compilers keep
 * x18 since Android 10; those of before allocated it as any other register, and code they built is still shipped: Unity
 * 6's libunity.so (Muv-Luv Girls Garden X) names x18 in 5492 instructions, 2486 of them writes, of its PhysX, Enlighten,
 * NvCloth and FMOD, which take it as their last scratch register -- 408 of the 412 functions its unwind tables name that
 * write it use every one of x9..x17 too, so x18 cannot be given another register's name.
 *
 * So the register is made a word of memory: slot MG_TCB_X18 of the guest's thread block, which the guest's thread
 * pointer points at (TPIDR_EL0 on Windows ARM64, as on Android; the TEB's slot through x18 with the flag tp-in-x18; the
 * host's TLS on Linux, the tests). Every instruction of the library's code that reads or writes x18 is replaced, one
 * word for one, by a branch to a piece of its island that does the same with another register standing in for x18,
 * loaded from the slot first where the instruction reads x18 and stored back where it writes it, and branches back:
 *
 *         str   x16, [sp, #-16]!            ; ldr w1, [x18, #4]: a register the instruction does not name, kept
 *         mrs   x16, tpidr_el0              ;   (on the stack, below the old sp only once sp is below it: Windows lays an
 *         ldr   x16, [x16, #104]            ;   exception's records below sp, the core's demand faults among them)
 *         ldr   w1, [x16, #4]               ; the instruction, x16 in x18's place
 *         ldr   x16, [sp], #16
 *         b     <the site + 4>
 *
 * and one that writes x18 keeps a second register for the thread block and stores the new value into the slot. Nothing
 * else changes the flags. The real x18 then stays the TEB throughout: an interrupt, a system call, an exception, a call
 * into the core or Windows find it so, on any Windows ARM64, without a change to its kernel. Code that branches into the
 * middle of what is rewritten lands on an instruction that is a branch of its own: each one is replaced by one branch.
 *
 * The forms (a64_decode says which fields of an instruction name general registers, read or written, and where 31 is sp):
 *   - one instruction whose registers can be renamed -- data processing of every kind with x18 as a source or the
 *     destination (mov, add and sub with shifts and extends, logic, cmp, cmn, tst, the csel family, madd and its kin,
 *     bitfields, movk), loads and stores with x18 as the base (offsets, pre- and post-index, register offsets) or the
 *     register moved (ldr, str, ldp, stp, w18, ldrsw, atomics, ldar, stlr, cas), moves between x18 and the vector
 *     registers (fmov, ins, dup, umov, smov, scvtf, fcvtzs), mrs and msr -- runs in the island renamed. With sp among its
 *     operands: a load or store at a positive offset from sp has its offset raised by the 16 bytes the island lowered
 *     sp by, `add x18, sp, #n` is followed by `add x16, x16, #16`, and anything else gets a third register holding the
 *     old sp, its writeback to sp made a fixed add after the island's registers are back. x18 written into sp is not
 *     rewritten (no compiled code does it);
 *   - a run: a site and its neighbours up to the last site among the next 16 words, where nothing between is a branch,
 *     names sp, reads the pc or is otherwise not to be moved, and two registers are left that none names, in one piece --
 *     x18 loaded once and stored once, what lies between copied as it is (emit_run). The run's first site branches to
 *     it; every other site keeps a piece of its own, for a branch into the middle. 80% of libunity.so's sites have a
 *     neighbour so;
 *   - cbz, cbnz, tbz, tbnz of x18: the test on the stand-in, two ways back;
 *   - adr, adrp, ldr of a literal into x18: the address or the literal from the island, by adrp and add (the island is
 *     as far from the code in every copy of the library, and both are page-aligned alike: ld/mg_ld_text.c);
 *   - blr x18: x16 given the slot's value and x30 the site's return address (adrp, add), then `br x16` -- x16 is free at
 *     a call by AAPCS64, whose veneers may take it there;
 *   - br x18 and ret x18: a jump table's dispatch where one is recognised (clang's `ldrsw x18, [xB, xI, lsl #2]; add
 *     x18, x18, xB; br x18`, or `ldrsw xT, [x18, xI, lsl #2]; add x18, xT, x18` with the table's address in x18, its
 *     table found by the adrp and add, or adr, of xB and its length by the `cmp wI, #n` before): the
 *     island compares the slot's value with each of the table's targets by subtraction and cbz -- no flags -- and
 *     branches to the one it is; any other value, and any other br x18, is `udf #0xa7`, where the fault handler sends
 *     the thread to the slot's value (mg_patch_x18_fault), every register as it was: correct, and slow;
 *   - an exclusive sequence that names x18 (ld[a]xr ... st[l]xr, and the cbnz that tries again): translated whole into one
 *     island, its branches within it kept within it and those out of it each through a piece that stores the slot, so that
 *     nothing writes memory between the exclusive load and the store (a store there may clear the exclusive monitor, and
 *     the loop would never end).
 *
 * Which words are code: the walk's own (the executable sections, less what the mapping symbols mark as data), and, where
 * the library has unwind tables (.eh_frame_hdr), a word in a function they name (its extent read from its FDE only when a
 * site near it asks); a word between them (FMOD's 583 KB in libunity.so have none) only where the whole stretch between
 * the two functions around it reads as instructions -- no word of the encodings no ARMv8.0 instruction has (op0 0000 to
 * 0011), which zeros, small numbers and text are full of. The rest is left as it is, and said ("in doubt").
 *
 * The sites are found by the walk that patches the rest (arm64/mg_patch_arm64.c, patch_range: mg_x18_see, each word as the
 * file has it, before it patches it), and rewritten once it is done, in libraries where some write x18 -- on Windows ARM64
 * unless the flag no-virtual-x18 is set; elsewhere with the flag virtual-x18 (the tests turn it on themselves). One line per
 * library says what was rewritten, the island it took, the time (the walk's and the rewriting's), and what was left.
 *
 * A guest signal's handler runs on the thread it interrupts: the slot is kept across it (mg_libc_misc.c), as the kernel
 * keeps a register across a handler.
 */
#include "../mg_core.h"
#include "../host/mg_host.h"
#include "../ld/mg_ld_internal.h"

#if MG_ARCH_ARM64

#define SLOT ((u32)MG_TCB_X18 * 8u)
#define UDF_BR18 0x000000A7u            /* udf #0xa7: a branch to x18's value, which the fault handler makes */
#define MRS_TPIDR 0xD53BD040u
#define MSR_TPIDR 0xD51BD040u
#define MRS_CTR 0xD53B0020u

static volatile i32 g_on = -1;

void mg_patch_set_virtual_x18(int on) { g_on = on < 0 ? -1 : on ? 1 : 0; }

bool mg_x18_on(void)
{
    if (g_on < 0) g_on = (MG_HOST_WINDOWS ? !mg_flag("no-virtual-x18") : mg_flag("virtual-x18")) ? 1 : 0;
    return g_on > 0;
}

/* ---------------------------------------------------------------- what an instruction names */

enum { R_ = 1, W_ = 2 };
enum {
    K_NONE,         /* no general register */
    K_PLAIN,        /* runs anywhere with its registers renamed */
    K_ADR, K_ADRP, K_LIT,
    K_CB, K_TB,
    K_BR, K_BLR, K_RET,
    K_SYS,          /* mrs, msr, sys, sysl, hints */
    K_EXLD, K_EXST, /* exclusive load, store */
    K_FLOW,         /* b, bl, b.cond, svc, a literal into a vector register: no register of ours, not movable */
    K_ODD           /* a form not rewritten (pointer authentication, casp, memory tags...) */
};

typedef struct a64 {
    u8 kind, n, mem, wb;     /* wb: the base, field 0 of a load or store, written back */
    u8 at[4], use[4], sp[4]; /* each general register's field: its bit, R_/W_, whether 31 is sp there */
} a64;

static void fld(a64 *r, int at, int use, int sp)
{
    r->at[r->n] = (u8)at;
    r->use[r->n] = (u8)use;
    r->sp[r->n] = (u8)sp;
    r->n++;
}

static u32 reg_at(u32 w, int at) { return (w >> at) & 31u; }

static i32 sext(u32 v, int bits) { return (i32)(v << (32 - bits)) >> (32 - bits); }

/*
 * The general registers `w` names, by the classes of ARMv8.0 to 8.4 (the Arm ARM's encoding index): every field is one of
 * bits 0, 5, 10 and 16, which is what quick18 looks at first.
 */
static void a64_decode(u32 w, a64 *r)
{
    u32 op0 = (w >> 25) & 15u;
    memset(r, 0, sizeof(*r));
    r->kind = K_PLAIN;
    if ((op0 & 14u) == 8u) {                                        /* data processing, immediate */
        u32 opc = (w >> 29) & 3u;
        switch ((w >> 23) & 7u) {
        case 0: case 1:                                             /* adr, adrp */
            r->kind = (w >> 31) ? K_ADRP : K_ADR;
            fld(r, 0, W_, 0);
            return;
        case 2: case 3:                                             /* add, sub (S: bit 29) */
            fld(r, 0, W_, !(opc & 1u));
            fld(r, 5, R_, 1);
            return;
        case 4:                                                     /* and, orr, eor, ands */
            fld(r, 0, W_, opc != 3u);
            fld(r, 5, R_, 0);
            return;
        case 5:                                                     /* movn, movz, movk */
            if (opc == 1u) {
                r->kind = K_ODD;
                return;
            }
            fld(r, 0, opc == 3u ? R_ | W_ : W_, 0);
            return;
        case 6:                                                     /* sbfm, bfm, ubfm */
            fld(r, 0, opc == 1u ? R_ | W_ : W_, 0);
            fld(r, 5, R_, 0);
            return;
        default:                                                    /* extr */
            fld(r, 0, W_, 0);
            fld(r, 5, R_, 0);
            fld(r, 16, R_, 0);
            return;
        }
    }
    if ((op0 & 14u) == 10u) {                                       /* branches, exceptions, system */
        if ((w & 0x7C000000u) == 0x14000000u || (w & 0xFE000000u) == 0x54000000u) {
            r->kind = K_FLOW;
            return;
        }
        if ((w & 0x7E000000u) == 0x34000000u || (w & 0x7E000000u) == 0x36000000u) {
            r->kind = (w & 0x02000000u) ? K_TB : K_CB;
            fld(r, 0, R_, 0);
            return;
        }
        if ((w & 0xFE000000u) == 0xD6000000u) {
            u32 opc = (w >> 21) & 15u;
            if ((w & 0x001FFC1Fu) == 0x001F0000u && opc <= 2u) {
                r->kind = opc == 0 ? K_BR : opc == 1 ? K_BLR : K_RET;
                fld(r, 5, R_, 0);
                return;
            }
            r->kind = K_ODD;                                        /* the authenticated branches, eret */
            fld(r, 5, R_, 0);
            fld(r, 0, R_, 0);
            return;
        }
        if ((w & 0xFFC00000u) == 0xD5000000u) {
            r->kind = K_SYS;
            if ((w & 0xFFF00000u) == 0xD5300000u || (w & 0xFFF80000u) == 0xD5280000u) fld(r, 0, W_, 0);             /* mrs, sysl */
            else if ((w & 0xFFF00000u) == 0xD5100000u || (w & 0xFFF80000u) == 0xD5080000u) fld(r, 0, R_, 0);        /* msr, sys */
            else if ((w & 31u) != 31u) {                            /* hints, barriers, PSTATE: their Rt is 31 */
                r->kind = K_ODD;
                fld(r, 0, R_, 0);
            }
            return;
        }
        r->kind = K_FLOW;                                           /* svc, brk..., unallocated */
        return;
    }
    if ((op0 & 5u) == 4u) {                                         /* loads and stores */
        r->mem = 1;
        if ((w & 0x3F000000u) == 0x08000000u) {                     /* exclusive, ordered, compare and swap */
            u32 o2 = (w >> 23) & 1u, l = (w >> 22) & 1u, o1 = (w >> 21) & 1u;
            fld(r, 5, R_, 1);
            if (!o2 && (!o1 || (w >> 31))) {                        /* ld[a]xr, st[l]xr, and their pairs */
                r->kind = l ? K_EXLD : K_EXST;
                fld(r, 0, l ? W_ : R_, 0);
                if (o1) fld(r, 10, l ? W_ : R_, 0);
                if (!l) fld(r, 16, W_, 0);
            } else if (!o2) {                                       /* casp: pairs of registers */
                r->kind = K_ODD;
                fld(r, 0, R_, 0);
                fld(r, 16, R_ | W_, 0);
            } else if (!o1) {                                       /* ldar, stlr, ldlar, stllr */
                fld(r, 0, l ? W_ : R_, 0);
            } else {                                                /* cas */
                fld(r, 0, R_, 0);
                fld(r, 16, R_ | W_, 0);
            }
            return;
        }
        if ((w & 0x3F200C00u) == 0x19000000u) {                     /* ldapur, stlur */
            fld(r, 5, R_, 1);
            fld(r, 0, ((w >> 22) & 3u) ? W_ : R_, 0);
            return;
        }
        if ((w & 0x3B000000u) == 0x18000000u) {                     /* a literal */
            if (!((w >> 26) & 1u) && (w >> 30) != 3u) {
                r->kind = K_LIT;
                fld(r, 0, W_, 0);
            } else {
                r->kind = K_FLOW;                                   /* into a vector register, prfm: pc-relative all the same */
            }
            return;
        }
        if ((w & 0x38000000u) == 0x28000000u) {                     /* pairs */
            u32 form = (w >> 23) & 3u, l = (w >> 22) & 1u;
            r->wb = form == 1u || form == 3u;
            fld(r, 5, r->wb ? R_ | W_ : R_, 1);
            if (!((w >> 26) & 1u)) {
                fld(r, 0, l ? W_ : R_, 0);
                fld(r, 10, l ? W_ : R_, 0);
            }
            return;
        }
        if ((w & 0x38000000u) == 0x38000000u) {                     /* one register */
            u32 size = w >> 30, opc = (w >> 22) & 3u, v = (w >> 26) & 1u;
            int t = v ? 0 : opc == 0 ? R_ : (size == 3u && opc == 2u) ? 0 : W_;   /* (prfm's Rt is no register) */
            if ((w >> 24) & 1u) {                                   /* unsigned offset */
                fld(r, 5, R_, 1);
                if (t) fld(r, 0, t, 0);
                return;
            }
            if (!((w >> 21) & 1u)) {                                /* unscaled, post-index, unprivileged, pre-index */
                u32 idx = (w >> 10) & 3u;
                r->wb = idx == 1u || idx == 3u;
                fld(r, 5, r->wb ? R_ | W_ : R_, 1);
                if (t) fld(r, 0, t, 0);
                return;
            }
            switch ((w >> 10) & 3u) {
            case 2:                                                 /* register offset */
                fld(r, 5, R_, 1);
                fld(r, 16, R_, 0);
                if (t) fld(r, 0, t, 0);
                return;
            case 0:                                                 /* atomics: ldadd, swp, ldapr... */
                if (v) {
                    r->kind = K_ODD;
                    return;
                }
                fld(r, 5, R_, 1);
                fld(r, 16, R_, 0);
                fld(r, 0, W_, 0);
                return;
            default:                                                /* ldraa, ldrab */
                r->kind = K_ODD;
                fld(r, 5, R_ | W_, 1);
                fld(r, 0, W_, 0);
                return;
            }
        }
        if ((w & 0xBFBF0000u) == 0x0C000000u || (w & 0xBF9F0000u) == 0x0D000000u) {    /* vector structures */
            fld(r, 5, R_, 1);
            return;
        }
        if ((w & 0xBFA00000u) == 0x0C800000u || (w & 0xBF800000u) == 0x0D800000u) {    /* the same, post-indexed */
            r->wb = 1;
            fld(r, 5, R_ | W_, 1);
            if (reg_at(w, 16) != 31u) fld(r, 16, R_, 0);
            return;
        }
        r->kind = K_ODD;                                            /* memory tags, and what is newer */
        fld(r, 5, R_, 1);
        fld(r, 0, R_ | W_, 0);
        fld(r, 10, R_, 0);
        fld(r, 16, R_, 0);
        return;
    }
    if ((op0 & 7u) == 5u) {                                         /* data processing, register */
        if ((w & 0x1F000000u) == 0x0A000000u || (w & 0x1F200000u) == 0x0B000000u) {    /* logical, add and sub: shifted */
            fld(r, 0, W_, 0);
            fld(r, 5, R_, 0);
            fld(r, 16, R_, 0);
            return;
        }
        if ((w & 0x1F200000u) == 0x0B200000u) {                     /* add and sub: extended */
            fld(r, 0, W_, !((w >> 29) & 1u));
            fld(r, 5, R_, 1);
            fld(r, 16, R_, 0);
            return;
        }
        if ((w & 0x1FE00000u) == 0x1A000000u) {                     /* with carry; rmif, setf */
            if (!((w >> 10) & 63u)) {
                fld(r, 0, W_, 0);
                fld(r, 16, R_, 0);
            }
            fld(r, 5, R_, 0);
            return;
        }
        if ((w & 0x1FE00000u) == 0x1A400000u) {                     /* conditional compare */
            fld(r, 5, R_, 0);
            if (!((w >> 11) & 1u)) fld(r, 16, R_, 0);
            return;
        }
        if ((w & 0x1FE00000u) == 0x1A800000u || (w & 0x5FE00000u) == 0x1AC00000u) {    /* conditional select, two sources */
            fld(r, 0, W_, 0);
            fld(r, 5, R_, 0);
            fld(r, 16, R_, 0);
            return;
        }
        if ((w & 0x5FE00000u) == 0x5AC00000u) {                     /* one source; pointer authentication's are odd */
            if (reg_at(w, 16) == 1u) {
                r->kind = K_ODD;
                fld(r, 0, R_ | W_, 0);
                fld(r, 5, R_, 1);
                return;
            }
            fld(r, 0, W_, 0);
            fld(r, 5, R_, 0);
            return;
        }
        if ((w & 0x1F000000u) == 0x1B000000u) {                     /* three sources */
            fld(r, 0, W_, 0);
            fld(r, 5, R_, 0);
            fld(r, 16, R_, 0);
            fld(r, 10, R_, 0);
            return;
        }
        r->kind = K_ODD;
        return;
    }
    if ((op0 & 7u) == 7u) {                                         /* floating point, vectors */
        u32 op = (w >> 16) & 7u;
        if ((w & 0x5F20FC00u) == 0x1E200000u) {                     /* to or from a general register: fmov, fcvt*, scvtf... */
            if (op == 2u || op == 3u || op == 7u) fld(r, 5, R_, 0);
            else fld(r, 0, W_, 0);
            return;
        }
        if ((w & 0x5F200000u) == 0x1E000000u) {                     /* to or from fixed point */
            if (op == 2u || op == 3u) fld(r, 5, R_, 0);
            else if (op <= 1u) fld(r, 0, W_, 0);
            return;
        }
        if ((w & 0x9FE08400u) == 0x0E000400u && !((w >> 29) & 1u)) {   /* dup, ins, smov, umov of a general register */
            u32 imm4 = (w >> 11) & 15u;
            if (imm4 == 1u || imm4 == 3u) fld(r, 5, R_, 0);
            else if (imm4 == 5u || imm4 == 7u) fld(r, 0, W_, 0);
        }
        return;
    }
    r->kind = K_NONE;                                               /* reserved, SVE */
}

/* Whether a field of `w` could be x18: every general register's field is at bit 0, 5, 10 or 16. */
static bool quick18(u32 w) { return (w & 31u) == 18u || reg_at(w, 5) == 18u || reg_at(w, 10) == 18u || reg_at(w, 16) == 18u; }

/* What of x18 the instruction reads and writes (R_, W_), 0 for neither. */
static int x18_use(u32 w, const a64 *r)
{
    int i, use = 0;
    for (i = 0; i < r->n; i++)
        if (reg_at(w, r->at[i]) == 18u) use |= r->use[i];
    return use;
}

/* The registers 0..30 `w` names, a bit each. */
static u32 regs_named(u32 w, const a64 *r)
{
    u32 m = 0;
    int i;
    for (i = 0; i < r->n; i++)
        if (reg_at(w, r->at[i]) != 31u) m |= 1u << reg_at(w, r->at[i]);
    return m;
}

/* Whether `w` names x18. */
static bool names18(u32 w)
{
    a64 r;
    if (!quick18(w)) return false;
    a64_decode(w, &r);
    return x18_use(w, &r) != 0;
}

/* `w` with x18 made `v` in every field, and sp made `s` where 31 is sp (s < 0: left). */
static u32 rename18(u32 w, const a64 *r, int v, int s)
{
    int i;
    for (i = 0; i < r->n; i++) {
        u32 x = reg_at(w, r->at[i]), m = 31u << r->at[i];
        if (x == 18u) w = (w & ~m) | ((u32)v << r->at[i]);
        else if (x == 31u && r->sp[i] && s >= 0) w = (w & ~m) | ((u32)s << r->at[i]);
    }
    return w;
}

/* A register `used` does not have, taken: x16 and x17 first, then down from x15, then x19 up. -1 for none. */
static int take(u32 *used)
{
    static const u8 order[] = { 16, 17, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30 };
    u32 i;
    for (i = 0; i < MG_COUNT(order); i++)
        if (!(*used & (1u << order[i]))) {
            *used |= 1u << order[i];
            return order[i];
        }
    return -1;
}

/* ---------------------------------------------------------------- encodings */

static u32 ldr_x(int rt, int rn, u32 off) { return 0xF9400000u | ((off / 8u) << 10) | ((u32)rn << 5) | (u32)rt; }
static u32 str_x(int rt, int rn, u32 off) { return 0xF9000000u | ((off / 8u) << 10) | ((u32)rn << 5) | (u32)rt; }
#define STP_PRE 0xA9800000u
#define LDP_POST 0xA8C00000u
#define STP_OFF 0xA9000000u
#define LDP_OFF 0xA9400000u
static u32 pair(u32 op, int a, int b, int n, i32 off) { return op | (((u32)(off / 8) & 0x7Fu) << 15) | ((u32)b << 10) | ((u32)n << 5) | (u32)a; }
static u32 str_pre16(int t) { return 0xF81F0FE0u | (u32)t; }          /* str xT, [sp, #-16]! */
static u32 ldr_post16(int t) { return 0xF84107E0u | (u32)t; }         /* ldr xT, [sp], #16 */
static u32 add_imm(int rd, int rn, u32 imm) { return 0x91000000u | (imm << 10) | ((u32)rn << 5) | (u32)rd; }
static u32 sub_imm(int rd, int rn, u32 imm) { return 0xD1000000u | (imm << 10) | ((u32)rn << 5) | (u32)rd; }

/* ---------------------------------------------------------------- the island's pieces, as they are put together */

enum { FX_NONE, FX_B, FX_IMM19, FX_IMM14, FX_ADRP, FX_LO12 };
enum { ASM_MAX = 768 };

typedef struct asm64 {
    u32 w[ASM_MAX];
    u8 fx[ASM_MAX];
    u8 label[ASM_MAX];          /* `to` is a word of the piece, not an address */
    mg_addr to[ASM_MAX];
    int n;
    bool over;
} asm64;

static int put(asm64 *a, u32 w)
{
    if (a->n >= ASM_MAX) {
        a->over = true;
        return ASM_MAX - 1;
    }
    a->w[a->n] = w;
    a->fx[a->n] = FX_NONE;
    a->label[a->n] = 0;
    a->to[a->n] = 0;
    return a->n++;
}

static int put_to(asm64 *a, u32 w, int fx, mg_addr to, bool label)
{
    int i = put(a, w);
    a->fx[i] = (u8)fx;
    a->to[i] = to;
    a->label[i] = label;
    return i;
}

/*
 * The piece in the island, within a branch's reach of `near` and of every address it branches to: false when no island
 * is in reach or a branch of it is out of its range (nothing is written to the code then).
 */
static u8 *placed(mg_lib *lib, asm64 *a, mg_addr near)
{
    size_t size = (size_t)a->n * 4u;
    u8 *at;
    int i;
    if (a->over || !a->n) return NULL;
    at = mg_island_alloc(lib, near, size, (1u << 27) - (1u << 21));
    if (!at) return NULL;
    for (i = 0; i < a->n; i++) {
        mg_addr pc = (mg_addr)(at + 4 * i), to = a->label[i] ? (mg_addr)(at + 4 * a->to[i]) : a->to[i];
        i64 off = (i64)(to - pc);
        u32 w = a->w[i];
        switch (a->fx[i]) {
        case FX_B:
            if (off < -(1 << 27) || off >= (1 << 27)) return NULL;
            w |= ((u32)(off >> 2)) & 0x03FFFFFFu;
            break;
        case FX_IMM19:
            if (off < -(1 << 20) || off >= (1 << 20)) return NULL;
            w |= (((u32)(off >> 2)) & 0x7FFFFu) << 5;
            break;
        case FX_IMM14:
            if (off < -(1 << 15) || off >= (1 << 15)) return NULL;
            w |= (((u32)(off >> 2)) & 0x3FFFu) << 5;
            break;
        case FX_ADRP: {
            i64 pages = ((i64)(to & ~(mg_addr)0xFFF) - (i64)(pc & ~(mg_addr)0xFFF)) >> 12;
            if (pages < -(1 << 20) || pages >= (1 << 20)) return NULL;
            w |= (((u32)pages & 3u) << 29) | ((((u32)pages >> 2) & 0x7FFFFu) << 5);
            break;
        }
        case FX_LO12:
            w |= ((u32)to & 0xFFFu) << 10;
            break;
        default:
            break;
        }
        mg_wr32(at + 4 * i, w);
    }
    return at;
}

/* B from `site` to `to`. */
static bool branch_to(u8 *site, const u8 *to)
{
    i64 off = (i64)((mg_addr)to - (mg_addr)site);
    if (off < -(1 << 27) || off >= (1 << 27)) return false;
    mg_wr32(site, 0x14000000u | (((u32)(off >> 2)) & 0x03FFFFFFu));
    return true;
}

/* ---------------------------------------------------------------- a library's pass */

typedef struct x18_site {
    u32 at;                     /* from base */
    u32 w;                      /* as the file has it */
} x18_site;

typedef struct x18_seq {
    u32 lo, hi;                 /* the exclusive load, the sequence's last word (from base) */
} x18_seq;

struct mg_x18_pass {
    mg_lib *lib;
    u32 where, offset;
    const u8 *hdr, *table;      /* the unwind tables' .eh_frame_hdr and its table of nfn functions (none: no tables) */
    u32 nfn;
    const u8 *cie;              /* the last CIE read, and its encoding of its FDEs' addresses */
    int cie_enc;
    u32 gap_lo, gap_hi;         /* the last stretch between them looked at, and whether it read as code */
    bool gap_code;
    x18_site *s;
    u32 ns, scap;
    x18_seq *q;
    u32 nq, qcap;
    u32 writes, doubt, doubt_first, outside, stretches;
    /* What the rewriting did: sites rewritten, of them only read; sequences, jump tables, traps; left, and why. */
    u32 done, reads, seqs, tables, traps, runs, run_sites, left_sp, left_form, left_room, left_first;
    const char *left_why;
    size_t island;
    u64 t0;
    asm64 a;
};

static void put_tp(const mg_x18_pass *c, asm64 *a, int reg)
{
    if (c->where == 18) {
        put(a, ldr_x(reg, 18, c->offset));                          /* (x18 the TEB: tp-in-x18) */
    } else {
        put(a, MRS_TPIDR | (u32)reg);
        if (c->where == 0) put(a, ldr_x(reg, reg, c->offset));      /* (Linux: the host's TLS) */
    }
}

/* The word at `at` (from base) as the file has it: a site's from the pass's list, which outlives its rewriting. */
static u32 orig(const mg_x18_pass *c, u32 at)
{
    u32 lo = 0, hi = c->ns;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (c->s[mid].at < at) lo = mid + 1;
        else hi = mid;
    }
    if (lo < c->ns && c->s[lo].at == at) return c->s[lo].w;
    return mg_rd32(c->lib->base + at);
}

/* ---- which words are code */

static u64 uleb(const u8 **p, const u8 *end)
{
    u64 v = 0;
    int s = 0;
    while (*p < end) {
        u8 b = *(*p)++;
        if (s < 64) v |= (u64)(b & 0x7Fu) << s;
        s += 7;
        if (!(b & 0x80u)) break;
    }
    return v;
}

/* A pointer of DWARF's encoding `enc` at *p (pc-relative, data-relative to `data`, absolute): false for one not known. */
static bool eh_value(const u8 **p, const u8 *end, u32 enc, const u8 *data, u64 *out)
{
    const u8 *at = *p;
    u64 v;
    if (enc == 0xFFu) return false;
    switch (enc & 0x0Fu) {
    case 0x00: case 0x04: case 0x0C:
        if (end - at < 8) return false;
        memcpy(&v, at, 8);
        *p = at + 8;
        break;
    case 0x02:
        if (end - at < 2) return false;
        v = mg_rd16(at);
        *p = at + 2;
        break;
    case 0x0A:
        if (end - at < 2) return false;
        v = (u64)(i64)(i16)mg_rd16(at);
        *p = at + 2;
        break;
    case 0x03:
        if (end - at < 4) return false;
        v = mg_rd32(at);
        *p = at + 4;
        break;
    case 0x0B:
        if (end - at < 4) return false;
        v = (u64)(i64)(i32)mg_rd32(at);
        *p = at + 4;
        break;
    case 0x01:
        v = uleb(p, end);
        break;
    default:
        return false;
    }
    switch (enc & 0x70u) {
    case 0x00: break;
    case 0x10: v += (u64)(mg_addr)at; break;
    case 0x30: v += (u64)(mg_addr)data; break;
    default: return false;
    }
    *out = v;
    return true;
}

/* A CIE's encoding of its FDEs' addresses ('R' of its augmentation), absolute where it has none; -1 for one not read. */
static int cie_encoding(const u8 *cie, const u8 *lo, const u8 *hi)
{
    const u8 *p, *end, *aug;
    u32 len;
    u8 version;
    if (cie < lo || hi - cie < 9) return -1;
    len = mg_rd32(cie);
    if (!len || len == 0xFFFFFFFFu || (size_t)(hi - cie - 4) < len || mg_rd32(cie + 4) != 0) return -1;
    end = cie + 4 + len;
    p = cie + 8;
    version = *p++;
    aug = p;
    while (p < end && *p) p++;
    if (p >= end) return -1;
    p++;
    if (aug[0] != 'z') return 0;
    if (aug[1] == 'e' && aug[2] == 'h') return -1;
    uleb(&p, end);                                                  /* code alignment */
    uleb(&p, end);                                                  /* data alignment (as unsigned: skipped) */
    if (version == 1) p++;
    else uleb(&p, end);                                             /* the return address's register */
    uleb(&p, end);                                                  /* the augmentation's length */
    for (aug++; *aug && p < end; aug++) {
        if (*aug == 'R') return *p;
        if (*aug == 'P') {
            u32 enc = *p++;
            u64 ignored;
            if (!eh_value(&p, end, enc & 0x7Fu, NULL, &ignored)) return -1;
        } else if (*aug == 'L') {
            p++;
        } else if (*aug != 'S' && *aug != 'B' && *aug != 'G') {
            return -1;
        }
    }
    return 0;
}

/*
 * The library's unwind tables, .eh_frame_hdr's table of its functions (lld's, gold's, ld's: data-relative words, sorted by
 * address): found once; each function's extent read from its FDE only when a site near it asks (a library of 175 MB with
 * hundreds of thousands of functions and two sites reads four).
 */
static void read_functions(mg_x18_pass *c)
{
    mg_lib *lib = c->lib;
    const u8 *hdr = NULL, *hdr_end = NULL, *lo = lib->base + lib->vmin, *hi = lib->base + lib->vmax, *p;
    u64 v, count;
    int k;
    for (k = 0; k < lib->phnum; k++)
        if (lib->phdr[k].p_type == PT_GNU_EH_FRAME) {
            hdr = lib->base + lib->phdr[k].p_vaddr;
            hdr_end = hdr + lib->phdr[k].p_memsz;
        }
    if (!hdr || hdr < lo || hdr_end > hi || hdr_end - hdr < 12 || hdr[0] != 1 || hdr[3] != 0x3Bu) return;
    p = hdr + 4;
    if (!eh_value(&p, hdr_end, hdr[1], hdr, &v) || !eh_value(&p, hdr_end, hdr[2], hdr, &count)) return;
    if (!count || count > (u64)(hdr_end - p) / 8u || count > 0x10000000u) return;
    c->hdr = hdr;
    c->table = p;
    c->nfn = (u32)count;
}

/* Function `i` of the table: its start and end from base; false where its FDE cannot be read (it is then taken to be empty). */
static bool function_at(mg_x18_pass *c, u32 i, u32 *start, u32 *end)
{
    mg_lib *lib = c->lib;
    const u8 *lo = lib->base + lib->vmin, *hi = lib->base + lib->vmax, *fde, *q, *cie;
    u64 s = (u64)(mg_addr)(c->hdr + (i32)mg_rd32(c->table + 8u * i)), v, range;
    u32 len;
    *start = *end = s >= (u64)(mg_addr)lib->base && s - (u64)(mg_addr)lib->base < 0xF0000000u ? (u32)(s - (u64)(mg_addr)lib->base) : 0;
    fde = c->hdr + (i32)mg_rd32(c->table + 8u * i + 4);
    if (!*start || fde < lo || hi - fde < 12) return false;
    len = mg_rd32(fde);
    if (!len || len == 0xFFFFFFFFu || (size_t)(hi - fde - 4) < len) return false;
    cie = fde + 4 - mg_rd32(fde + 4);
    if (cie != c->cie) {
        c->cie = cie;
        c->cie_enc = cie_encoding(cie, lo, hi);
    }
    if (c->cie_enc < 0) return false;
    q = fde + 8;
    if (!eh_value(&q, fde + 4 + len, (u32)c->cie_enc, NULL, &v) || !eh_value(&q, fde + 4 + len, (u32)c->cie_enc & 0x0Fu, NULL, &range) ||
        !range || range > 0x10000000u)
        return false;
    *end = *start + (u32)range;
    return true;
}

/* The last function of the table that starts at or before `at`, -1 for none. */
static i64 function_before(const mg_x18_pass *c, u32 at)
{
    u32 a = 0, b = c->nfn;
    u64 base = (u64)(mg_addr)c->lib->base;
    while (a < b) {
        u32 mid = (a + b) / 2;
        u64 s = (u64)(mg_addr)(c->hdr + (i32)mg_rd32(c->table + 8u * mid));
        if (s - base <= at) a = mid + 1;
        else b = mid;
    }
    return (i64)a - 1;
}

/* No ARMv8.0 instruction is encoded with op0 0000 to 0011 (reserved, unallocated, SVE): zeros, small numbers, most text. */
static bool reads_as_code(u32 w) { return ((w >> 25) & 15u) >= 4u; }

/*
 * Whether the word at `at` (from base, in the code range [lo, hi)) is code: 1 in a function of the unwind tables (or in
 * any word, where the library has none), 2 in a stretch between two of them that reads as code throughout, 0 not. The
 * function's start in *fn_start where it is in one, else the stretch's.
 */
static int is_code(mg_x18_pass *c, u32 at, u32 lo, u32 hi, u32 *fn_start)
{
    i64 i = 0;
    u32 glo = lo, ghi = hi, s, e, p;
    int k;
    *fn_start = lo;
    if (!c->nfn) return 1;
    i = function_before(c, at);
    /* (The one before it too, and the one before that: a function that holds another's start.) */
    for (k = 0; k < 3 && i - k >= 0; k++) {
        function_at(c, (u32)(i - k), &s, &e);
        if (s <= at && at < e) {
            *fn_start = s;
            return 1;
        }
        if (e > glo && e <= at) glo = e;
    }
    if (i + 1 < (i64)c->nfn) {
        function_at(c, (u32)(i + 1), &s, &e);
        if (s && s < ghi) ghi = s;
    }
    if (glo < lo) glo = lo;
    if (ghi > hi) ghi = hi;
    *fn_start = glo;
    if (glo == c->gap_lo && ghi == c->gap_hi) return c->gap_code ? 2 : 0;
    c->gap_lo = glo;
    c->gap_hi = ghi;
    c->gap_code = true;
    for (p = MG_ALIGN_UP(glo, 4u); p + 4 <= ghi && c->gap_code; p += 4)
        if (!mg_patch_in_data(c->lib, p)) c->gap_code = reads_as_code(mg_rd32(c->lib->base + p));
    if (c->gap_code) c->stretches++;
    return c->gap_code ? 2 : 0;
}

/* ---- the sites */

static void add_site(mg_x18_pass *c, u32 at, u32 w)
{
    if (c->ns == c->scap) {
        c->scap = c->scap ? 2 * c->scap : 256;
        c->s = (x18_site *)mg_realloc(c->s, c->scap * sizeof(*c->s));
    }
    c->s[c->ns].at = at;
    c->s[c->ns].w = w;
    c->ns++;
}

/*
 * An exclusive sequence from the exclusive load at `at`: to its exclusive store within 32 words, and the cbz or cbnz just
 * after that goes back into it (the loop's try again). 0 where there is none: a branch away or another exclusive load first.
 */
static u32 sequence_end(const mg_x18_pass *c, u32 at, u32 hi)
{
    u32 p;
    for (p = at + 4; p + 4 <= hi && p <= at + 128; p += 4) {
        u32 w = mg_rd32(c->lib->base + p);
        a64 r;
        a64_decode(w, &r);
        if (r.kind == K_EXLD || r.kind == K_BR || r.kind == K_RET || r.kind == K_BLR || (w & 0xFC000000u) == 0x14000000u ||
            (w & 0xFC000000u) == 0x94000000u)
            return 0;
        if (r.kind == K_EXST) {
            if (p + 8 <= hi) {
                u32 n = mg_rd32(c->lib->base + p + 4);
                if ((n & 0x7E000000u) == 0x34000000u) {
                    u32 t = p + 4 + (u32)(sext((n >> 5) & 0x7FFFFu, 19) * 4);
                    if (t >= at && t <= p) return p + 4;
                }
            }
            return p;
        }
    }
    return 0;
}

mg_x18_pass *mg_x18_begin(mg_lib *lib)
{
    mg_x18_pass *c;
    if (!mg_x18_on()) return NULL;
    c = (mg_x18_pass *)mg_alloc(sizeof(*c));
    c->t0 = mg_time_monotonic_ns();
    c->lib = lib;
    read_functions(c);
    return c;
}

/*
 * The walk's word `w` at `at` (from base; its code range [lo, hi)), as the file has it, before the walk patches anything
 * there (arm64/mg_patch_arm64.c, patch_range): a site where it names x18, a sequence where it is an exclusive load whose
 * sequence names x18. The walk calls this only for a word with 18 in a register's field or an exclusive load's top bits
 * (mg_x18_maybe), which is what keeps the walk as fast as it was for the libraries that name x18 nowhere.
 */
void mg_x18_see(mg_x18_pass *c, u32 at, u32 w, u32 lo, u32 hi)
{
    mg_lib *lib = c->lib;
    a64 r;
    int use, where;
    u32 fs;
    if (mg_patch_in_data(lib, at)) return;
    a64_decode(w, &r);
    if (r.kind == K_EXLD) {
        u32 end = sequence_end(c, at, hi), q;
        bool named = false;
        for (q = at; end && q <= end && !named; q += 4) named = names18(mg_rd32(lib->base + q));
        if (named && is_code(c, at, lo, hi, &fs)) {
            if (c->nq == c->qcap) {
                c->qcap = c->qcap ? 2 * c->qcap : 8;
                c->q = (x18_seq *)mg_realloc(c->q, c->qcap * sizeof(*c->q));
            }
            c->q[c->nq].lo = at;
            c->q[c->nq].hi = end;
            c->nq++;
        }
    }
    use = quick18(w) ? x18_use(w, &r) : 0;
    if (!use) return;
    where = is_code(c, at, lo, hi, &fs);
    if (!where) {
        if (!c->doubt++) c->doubt_first = at;
        return;
    }
    if (use & W_) c->writes++;
    if (where == 2) c->outside++;
    add_site(c, at, w);
}

/* ---- the pieces of island */

enum { DONE, LEFT_SP, LEFT_FORM, LEFT_ROOM };

/* The piece made in the pass's assembly placed near `site`, and `site` made a branch to it. */
static int finish(mg_x18_pass *c, u8 *site)
{
    u8 *at = placed(c->lib, &c->a, (mg_addr)site);
    if (!at || !branch_to(site, at)) return LEFT_ROOM;
    c->island += (size_t)c->a.n * 4u;
    return DONE;
}

static void start(mg_x18_pass *c)
{
    c->a.n = 0;
    c->a.over = false;
}

/*
 * `w`, a load or store from sp at an offset that does not reach below it, with `add` bytes more on that offset: 0 where it
 * has no such form or the sum does not fit. (Unsigned offsets, unscaled and unprivileged ones, pairs at an offset.)
 */
static u32 offset_plus(u32 w, u32 add)
{
    if ((w & 0x38000000u) == 0x38000000u) {
        u32 size = w >> 30, v = (w >> 26) & 1u;
        if ((w >> 24) & 1u) {
            u32 scale = v && ((w >> 23) & 1u) ? 4u : size, imm = ((w >> 10) & 0xFFFu) + (add >> scale);
            return imm <= 0xFFFu ? (w & ~(0xFFFu << 10)) | (imm << 10) : 0;
        }
        if (!((w >> 21) & 1u) && !((w >> 10) & 1u)) {
            i32 imm = sext((w >> 12) & 0x1FFu, 9);
            if (imm < 0 || imm + (i32)add > 255) return 0;
            return (w & ~(0x1FFu << 12)) | ((u32)(imm + (i32)add) << 12);
        }
        return 0;
    }
    if ((w & 0x38000000u) == 0x28000000u && !((w >> 23) & 1u)) {
        u32 opc = w >> 30, scale = ((w >> 26) & 1u) ? 2u + opc : 2u + (opc >> 1);
        i32 imm = sext((w >> 15) & 0x7Fu, 7);
        if (imm < 0 || imm + (i32)(add >> scale) > 63) return 0;
        return (w & ~(0x7Fu << 15)) | ((u32)(imm + (i32)(add >> scale)) << 15);
    }
    return 0;
}

/* The writeback a load or store of one register or of a pair makes to its base (pre: before the access): false where it has no fixed one. */
static bool writeback(u32 w, i32 *amount, bool *pre)
{
    if ((w & 0x38000000u) == 0x38000000u && !((w >> 24) & 1u) && !((w >> 21) & 1u) && ((w >> 10) & 1u)) {
        *amount = sext((w >> 12) & 0x1FFu, 9);
        *pre = ((w >> 11) & 1u) != 0;
        return true;
    }
    if ((w & 0x38000000u) == 0x28000000u && ((w >> 23) & 1u)) {
        u32 opc = w >> 30, scale = ((w >> 26) & 1u) ? 2u + opc : 2u + (opc >> 1);
        *amount = sext((w >> 15) & 0x7Fu, 7) * (1 << scale);
        *pre = ((w >> 24) & 1u) != 0;
        return true;
    }
    return false;
}

/* The lowest offset from its base a load or store of one register or of a pair reaches: below 0 only for odd code. */
static i32 lowest(u32 w)
{
    i32 amount, imm = 0;
    bool pre;
    if (writeback(w, &amount, &pre)) return pre && amount < 0 ? amount : 0;
    if ((w & 0x38000000u) == 0x38000000u && !((w >> 24) & 1u) && !((w >> 21) & 1u)) imm = sext((w >> 12) & 0x1FFu, 9);
    if ((w & 0x38000000u) == 0x28000000u) {
        u32 opc = w >> 30, scale = ((w >> 26) & 1u) ? 2u + opc : 2u + (opc >> 1);
        imm = sext((w >> 15) & 0x7Fu, 7) * (1 << scale);
    }
    return imm < 0 ? imm : 0;
}

/*
 * One instruction renamed: x18 made a register it does not name (V), loaded from the slot where it reads x18, stored
 * where it writes it (B then holds the thread block). With sp among its operands: a load or store at an offset that does
 * not reach below sp gets 16 more on it (sp is 16 lower in the piece); add or sub of an immediate to sp into x18 is
 * followed by an add of 16; anything else names a third register S, the old sp, in sp's place, and a writeback to sp
 * becomes a fixed add once the registers are back, below whatever the instruction itself reaches below the old sp.
 */
static int emit_plain(mg_x18_pass *c, u8 *site, u32 w, const a64 *r)
{
    asm64 *a = &c->a;
    int use = x18_use(w, r), V, B = -1, S = -1, t[3], nt = 0, i, spf = -1;
    u32 used = regs_named(w, r) | (1u << 18), word = w, D = 16;
    i32 amount = 0;
    bool pre = false, corr = false, wb_sp = false, need_s = false;
    for (i = 0; i < r->n; i++)
        if (r->sp[i] && reg_at(w, r->at[i]) == 31u) spf = i;
    if (spf >= 0) {
        if ((r->use[spf] & W_) && !(r->mem && r->wb)) return LEFT_SP;          /* x18 into sp */
        if (r->mem && !r->wb && (word = offset_plus(w, 16)) != 0) {
            /* (the offset raised) */
        } else if (!r->mem && (w & 0x3F800000u) == 0x11000000u && reg_at(w, 5) == 31u) {
            word = w;                                                       /* add, sub (immediate) of sp into x18 */
            corr = true;
        } else {
            word = w;
            if (r->mem && r->wb && !writeback(w, &amount, &pre)) return LEFT_FORM;
            wb_sp = r->mem && r->wb;
            need_s = true;
        }
    }
    V = take(&used);
    if ((use & W_) || corr) B = take(&used);
    if (need_s) S = take(&used);
    if (V < 0 || (((use & W_) || corr) && B < 0) || (need_s && S < 0)) return LEFT_FORM;
    t[nt++] = V;
    if (B >= 0) t[nt++] = B;
    if (S >= 0) t[nt++] = S;
    start(c);
    if (S < 0) {
        put(a, nt == 1 ? str_pre16(V) : pair(STP_PRE, t[0], t[1], 31, -16));
    } else {
        i32 lo = r->mem ? lowest(w) : 0;
        D = nt > 2 ? 32u : 16u;
        if (lo < 0) D += MG_ALIGN_UP((u32)-lo, 16u);
        put(a, sub_imm(31, 31, D));
        put(a, pair(STP_OFF, t[0], t[1], 31, 0));
        if (nt > 2) put(a, str_x(t[2], 31, 16));
        put(a, add_imm(S, 31, D));
    }
    if (B >= 0) {
        put_tp(c, a, B);
        if (use & R_) put(a, ldr_x(V, B, SLOT));
    } else {
        put_tp(c, a, V);
        put(a, ldr_x(V, V, SLOT));
    }
    put(a, rename18(word, r, V, S));
    if (corr) put(a, (w & 0x80000000u) | 0x11000000u | (16u << 10) | ((u32)V << 5) | (u32)V);
    if (B >= 0) put(a, str_x(V, B, SLOT));
    if (S < 0) {
        put(a, nt == 1 ? ldr_post16(V) : pair(LDP_POST, t[0], t[1], 31, 16));
    } else {
        if (nt > 2) put(a, ldr_x(t[2], 31, 16));
        put(a, pair(LDP_OFF, t[0], t[1], 31, 0));
        put(a, add_imm(31, 31, (u32)((i32)D + (wb_sp ? amount : 0))));
    }
    put_to(a, 0x14000000u, FX_B, (mg_addr)site + 4, false);
    return finish(c, site);
}

/* cbz, cbnz, tbz, tbnz of x18: the test made on the slot's value, and a way back for each outcome. */
static int emit_cb(mg_x18_pass *c, u8 *site, u32 w, const a64 *r)
{
    asm64 *a = &c->a;
    bool tb = r->kind == K_TB;
    i64 off = (i64)(tb ? sext((w >> 5) & 0x3FFFu, 14) : sext((w >> 5) & 0x7FFFFu, 19)) * 4;
    u32 test = tb ? (w & ~(0x3FFFu << 5)) : (w & ~(0x7FFFFu << 5));
    int V = 16, j;
    start(c);
    put(a, str_pre16(V));
    put_tp(c, a, V);
    put(a, ldr_x(V, V, SLOT));
    j = put_to(a, (test & ~31u) | (u32)V, tb ? FX_IMM14 : FX_IMM19, 0, true);
    put(a, ldr_post16(V));
    put_to(a, 0x14000000u, FX_B, (mg_addr)site + 4, false);
    a->to[j] = (mg_addr)put(a, ldr_post16(V));
    put_to(a, 0x14000000u, FX_B, (mg_addr)((i64)(mg_addr)site + off), false);
    return finish(c, site);
}

/* adr, adrp, ldr of a literal into x18: the address (or the literal) from the island, by adrp and add, stored in the slot. */
static int emit_pcrel(mg_x18_pass *c, u8 *site, u32 w, const a64 *r)
{
    asm64 *a = &c->a;
    mg_addr pc = (mg_addr)site, to;
    int V = 16, B = 17;
    start(c);
    put(a, pair(STP_PRE, V, B, 31, -16));
    if (r->kind == K_LIT) {
        u32 opc = w >> 30;
        to = (mg_addr)((i64)pc + (i64)sext((w >> 5) & 0x7FFFFu, 19) * 4);
        put_to(a, 0x90000000u | (u32)V, FX_ADRP, to, false);
        put_to(a, add_imm(V, V, 0), FX_LO12, to, false);
        put(a, (opc == 0 ? 0xB9400000u : opc == 1 ? 0xF9400000u : 0xB9800000u) | ((u32)V << 5) | (u32)V);   /* ldr w, ldr x, ldrsw */
    } else {
        i64 imm = sext(((w >> 3) & 0x1FFFFCu) | ((w >> 29) & 3u), 21);
        to = r->kind == K_ADRP ? (mg_addr)((i64)(pc & ~(mg_addr)0xFFF) + imm * 4096) : (mg_addr)((i64)pc + imm);
        put_to(a, 0x90000000u | (u32)V, FX_ADRP, to, false);
        if (r->kind == K_ADR) put_to(a, add_imm(V, V, 0), FX_LO12, to, false);
    }
    put_tp(c, a, B);
    put(a, str_x(V, B, SLOT));
    put(a, pair(LDP_POST, V, B, 31, 16));
    put_to(a, 0x14000000u, FX_B, pc + 4, false);
    return finish(c, site);
}

/* blr x18: x16 the slot's value (free at a call: AAPCS64's veneers may take it), x30 the site's own way back, br x16. */
static int emit_blr(mg_x18_pass *c, u8 *site)
{
    asm64 *a = &c->a;
    start(c);
    put_tp(c, a, 16);
    put(a, ldr_x(16, 16, SLOT));
    put_to(a, 0x90000000u | 30u, FX_ADRP, (mg_addr)site + 4, false);
    put_to(a, add_imm(30, 30, 0), FX_LO12, (mg_addr)site + 4, false);
    put(a, 0xD61F0200u);
    return finish(c, site);
}

/* Whether `w` writes register `x` (bl and blr x30 among them). */
static bool writes_reg(u32 w, u32 x)
{
    a64 r;
    int i;
    if (x == 30u && (w & 0xFC000000u) == 0x94000000u) return true;
    a64_decode(w, &r);
    if (r.kind == K_BLR && x == 30u) return true;
    for (i = 0; i < r.n; i++)
        if ((r.use[i] & W_) && reg_at(w, r.at[i]) == x) return true;
    return false;
}

static int cmp_addr(const void *a, const void *b)
{
    mg_addr x = *(const mg_addr *)a, y = *(const mg_addr *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

/*
 * The targets of the jump table the br x18 at `at` (from base; its function's code from `lo`) dispatches by, as clang
 * makes the dispatch: `ldrsw x18, [xB, xI, lsl #2]; add x18, x18, xB; br x18` (other instructions among them), or with
 * the table's address in x18 and the entry loaded into another register (`ldrsw xT, [x18, xI, lsl #2]; add x18, xT,
 * x18`), the table at xB from an adrp and an add before (or the adr lld relaxes them into), its length from the `cmp wI,
 * #n` before the load. Sorted, each once, each within
 * a megabyte of the br; how many, 0 where none is recognised. Nothing depends on it being right: a value of x18 the island
 * does not find among them goes to the trap, which goes where x18 says.
 */
static int jump_table(const mg_x18_pass *c, u32 at, u32 lo, mg_addr *out, int cap)
{
    const mg_lib *lib = c->lib;
    u32 k, rb = 32, ri = 32, ra = 32, n = 0, ld = 0, table = 0, w, i;
    bool added = false;
    int m = 0, j;
    for (k = 1; k <= 12 && !ld && at >= lo + 4 * k; k++) {
        w = orig(c, at - 4 * k);
        if (!added) {
            if ((w & 0xFFE0FC00u) == 0x8B000000u && (w & 31u) == 18u) {            /* add x18, xA, xC */
                ra = reg_at(w, 5);
                rb = reg_at(w, 16);
                if (ra == rb) return 0;
                added = true;
            } else if (writes_reg(w, 18)) {
                return 0;
            }
            continue;
        }
        /*
         * ldrsw xT, [xB, xI, lsl #2], where the add's two are T and B: clang's `ldrsw x18, [xB, ...]; add x18, x18, xB`,
         * or the table's address in x18 itself, as FreeType's in Minecraft's libminecraftpe.so has it (`adrp x18; add x18,
         * x18, #lo; ldrsw x0, [x18, x9, lsl #2]; ...; add x18, x0, x18`).
         */
        if ((w & 0xFFE0FC00u) == 0xB8A07800u &&
            (((w & 31u) == ra && reg_at(w, 5) == rb) || ((w & 31u) == rb && reg_at(w, 5) == ra))) {
            rb = reg_at(w, 5);
            ri = reg_at(w, 16);
            ld = k;
        } else if (writes_reg(w, ra) || writes_reg(w, rb)) {
            return 0;
        }
    }
    if (!ld || rb == 31u || ri == 31u) return 0;
    for (k = ld + 1; k <= ld + 24 && at >= lo + 4 * k && !n; k++) {
        w = orig(c, at - 4 * k);
        if ((w & 0x7FC0001Fu) == 0x7100001Fu && reg_at(w, 5) == ri) n = ((w >> 10) & 0xFFFu) + 1;   /* cmp wI, #n - 1 */
        else if (writes_reg(w, ri)) return 0;
    }
    if (!n || n > (u32)cap) return 0;
    for (k = ld + 1; k <= ld + 4096 && at >= lo + 4 * k && !table; k++) {
        w = orig(c, at - 4 * k);
        if ((w & 0x9F00001Fu) == (0x10000000u | rb)) {                             /* adr xB (lld's relaxed adrp and add) */
            table = (u32)((i64)(at - 4 * k) + sext(((w >> 3) & 0x1FFFFCu) | ((w >> 29) & 3u), 21));
            break;
        }
        if ((w & 0xFFC003FFu) == (0x91000000u | (rb << 5) | rb)) {                 /* add xB, xB, #lo12 */
            for (i = k + 1; i <= k + 64 && at >= lo + 4 * i; i++) {
                u32 u = orig(c, at - 4 * i);
                if ((u & 0x9F00001Fu) == (0x90000000u | rb)) {                     /* adrp xB, its page */
                    i64 page = (i64)sext(((u >> 3) & 0x1FFFFCu) | ((u >> 29) & 3u), 21) * 4096;
                    table = (u32)((i64)((at - 4 * i) & ~0xFFFu) + page) + ((w >> 10) & 0xFFFu);
                    break;
                }
                if (writes_reg(u, rb)) break;
            }
            break;
        }
        if (writes_reg(w, rb)) break;
    }
    if (!table || table < lib->vmin || table >= lib->vmax || (lib->vmax - table) / 4u < n) return 0;
    for (i = 0; i < n; i++) {
        u32 t = table + (u32)(i32)mg_rd32(lib->base + table + 4 * i);
        if ((t & 3u) || t < lib->vmin || t + 4 > lib->vmax || (t > at ? t - at : at - t) >= (1u << 20)) return 0;
        out[m++] = (mg_addr)(lib->base + t);
    }
    qsort(out, (size_t)m, sizeof(*out), cmp_addr);
    for (k = 0, j = 0; j < m; j++)
        if (!k || out[k - 1] != out[j]) out[k++] = out[j];
    return (int)k;
}

/*
 * br x18 (ret x18): a jump table's dispatch where one is recognised -- the slot's value less the lowest target, then for
 * each target a subtraction and a cbz to a piece that gives x16 and x17 back and branches there; no flags. Else, and for a
 * value none of them is, `udf #0xa7`, where the fault handler sends the thread to the slot's value.
 */
static int emit_br(mg_x18_pass *c, u8 *site, u32 at, u32 lo, bool ret)
{
    asm64 *a = &c->a;
    mg_addr t[128], base;
    int n = ret ? 0 : jump_table(c, at, lo, t, (int)MG_COUNT(t)), i, cb[128];
    if (n > 0) {
        base = t[0];
        start(c);
        put(a, pair(STP_PRE, 16, 17, 31, -16));
        put_tp(c, a, 16);
        put(a, ldr_x(16, 16, SLOT));
        put_to(a, 0x90000000u | 17u, FX_ADRP, base, false);
        put_to(a, add_imm(17, 17, 0), FX_LO12, base, false);
        put(a, 0xCB110210u);                                                /* sub x16, x16, x17 */
        for (i = 0; i < n; i++) {
            u32 d = (u32)(t[i] - base);
            if (d < 4096u) {
                put(a, sub_imm(17, 16, d));
            } else {
                put(a, 0xD1400000u | ((d >> 12) << 10) | (16u << 5) | 17u);    /* sub x17, x16, #hi, lsl #12 */
                put(a, sub_imm(17, 17, d & 0xFFFu));
            }
            cb[i] = put_to(a, 0xB4000000u | 17u, FX_IMM19, 0, true);        /* cbz x17, its piece */
        }
        put(a, pair(LDP_POST, 16, 17, 31, 16));
        put(a, UDF_BR18);
        for (i = 0; i < n; i++) {
            a->to[cb[i]] = (mg_addr)put(a, pair(LDP_POST, 16, 17, 31, 16));
            put_to(a, 0x14000000u, FX_B, t[i], false);
        }
        if (finish(c, site) == DONE) {
            c->tables++;
            return DONE;
        }
    }
    mg_wr32(site, UDF_BR18);
    c->traps++;
    return DONE;
}

/*
 * The thread pointer's own accesses with x18 where TPIDR_EL0 is not the guest's (tp-in-x18, Linux): a read is the
 * thread block's own address, a write the slot's value put where the guest's thread pointer is kept. A read of CTR_EL0
 * into x18 is the constant arm64/mg_patch_arm64.c gives every one. Anything else of the system's is renamed.
 */
static int emit_sys(mg_x18_pass *c, u8 *site, u32 w, const a64 *r)
{
    asm64 *a = &c->a;
    u32 op = w & ~31u;
    if (op == MRS_TPIDR && c->where != 1) {
        start(c);
        put(a, str_pre16(16));
        put_tp(c, a, 16);
        put(a, str_x(16, 16, SLOT));
        put(a, ldr_post16(16));
    } else if (op == MSR_TPIDR && c->where != 1) {
        start(c);
        put(a, pair(STP_PRE, 16, 17, 31, -16));
        put_tp(c, a, 17);
        put(a, ldr_x(16, 17, SLOT));
        if (c->where == 18) {
            put(a, str_x(16, 18, c->offset));
        } else {
            put(a, MRS_TPIDR | 17u);
            put(a, str_x(16, 17, c->offset));
        }
        put(a, pair(LDP_POST, 16, 17, 31, 16));
    } else if (op == MRS_CTR) {
        start(c);
        put(a, pair(STP_PRE, 16, 17, 31, -16));
        put(a, 0xD2800000u | ((MG_ARM64_CTR_EL0 & 0xFFFFu) << 5) | 16u);              /* movz x16, #lo */
        put(a, 0xF2A00000u | ((MG_ARM64_CTR_EL0 >> 16) << 5) | 16u);                 /* movk x16, #hi, lsl #16 */
        put_tp(c, a, 17);
        put(a, str_x(16, 17, SLOT));
        put(a, pair(LDP_POST, 16, 17, 31, 16));
    } else {
        return emit_plain(c, site, w, r);
    }
    put_to(a, 0x14000000u, FX_B, (mg_addr)site + 4, false);
    return finish(c, site);
}

/*
 * An exclusive sequence [q->lo, q->hi] that names x18, whole in one piece: x18 loaded into V first, the sequence renamed,
 * its branches within it kept within the piece, those out of it each through a piece of its own that stores V and gives
 * the registers back -- so that nothing writes memory between its exclusive load and its store. Its head's word, the
 * exclusive load, becomes the branch to it.
 */
#define EXIT_MARK 0x40000u
static int emit_seq(mg_x18_pass *c, const x18_seq *q)
{
    mg_lib *lib = c->lib;
    asm64 *a = &c->a;
    u8 *head = lib->base + q->lo;
    u32 nw = (q->hi - q->lo) / 4u + 1u, k, used = 1u << 18;
    mg_addr exits[16];
    int nexit = 0, V, B, first, e, exit_at[16], i;
    for (k = 0; k < nw; k++) {
        u32 w = orig(c, q->lo + 4 * k);
        a64 r;
        a64_decode(w, &r);
        used |= regs_named(w, &r);
        for (i = 0; i < r.n; i++)
            if (r.sp[i] && reg_at(w, r.at[i]) == 31u) return LEFT_FORM;
        if (r.kind == K_BR || r.kind == K_BLR || r.kind == K_RET || r.kind == K_ADR || r.kind == K_ADRP || r.kind == K_LIT ||
            r.kind == K_ODD || (r.kind == K_FLOW && (w & 0xFC000000u) != 0x14000000u && (w & 0xFE000000u) != 0x54000000u))
            return LEFT_FORM;
    }
    V = take(&used);
    B = take(&used);
    if (V < 0 || B < 0) return LEFT_FORM;
    start(c);
    put(a, pair(STP_PRE, V, B, 31, -16));
    put_tp(c, a, B);
    put(a, ldr_x(V, B, SLOT));
    first = a->n;
    for (k = 0; k < nw; k++) {
        u32 w = orig(c, q->lo + 4 * k), keep;
        mg_addr pc = (mg_addr)(head + 4 * k), to;
        a64 r;
        int fx;
        a64_decode(w, &r);
        if ((w & 0xFC000000u) == 0x14000000u) {
            to = (mg_addr)((i64)pc + (i64)sext(w & 0x03FFFFFFu, 26) * 4);
            keep = 0x14000000u;
            fx = FX_B;
        } else if ((w & 0xFE000000u) == 0x54000000u || r.kind == K_CB) {
            to = (mg_addr)((i64)pc + (i64)sext((w >> 5) & 0x7FFFFu, 19) * 4);
            keep = rename18(w & ~(0x7FFFFu << 5), &r, V, -1);
            fx = FX_IMM19;
        } else if (r.kind == K_TB) {
            to = (mg_addr)((i64)pc + (i64)sext((w >> 5) & 0x3FFFu, 14) * 4);
            keep = rename18(w & ~(0x3FFFu << 5), &r, V, -1);
            fx = FX_IMM14;
        } else {
            put(a, rename18(w, &r, V, -1));
            continue;
        }
        if (to >= (mg_addr)head && to < (mg_addr)(head + 4 * nw) && !(to & 3)) {
            put_to(a, keep, fx, (mg_addr)(first + (int)((to - (mg_addr)head) / 4)), true);
            continue;
        }
        for (e = 0; e < nexit && exits[e] != to; e++) { }
        if (e == nexit) {
            if (nexit == (int)MG_COUNT(exits)) return LEFT_FORM;
            exits[nexit++] = to;
        }
        put_to(a, keep, fx, EXIT_MARK + (mg_addr)e, true);
    }
    put(a, str_x(V, B, SLOT));
    put(a, pair(LDP_POST, V, B, 31, 16));
    put_to(a, 0x14000000u, FX_B, (mg_addr)(head + 4 * nw), false);
    for (e = 0; e < nexit; e++) {
        exit_at[e] = put(a, str_x(V, B, SLOT));
        put(a, pair(LDP_POST, V, B, 31, 16));
        put_to(a, 0x14000000u, FX_B, exits[e], false);
    }
    for (i = 0; i < a->n; i++)
        if (a->label[i] && a->to[i] >= EXIT_MARK) a->to[i] = (mg_addr)exit_at[a->to[i] - EXIT_MARK];
    return finish(c, head);
}

/* Whether `at` (from base) is in a sequence of the pass's; its index in *k. */
static bool in_seq(const mg_x18_pass *c, u32 at, u32 *k)
{
    u32 i;
    for (i = 0; i < c->nq; i++)
        if (c->q[i].lo <= at && at <= c->q[i].hi) {
            *k = i;
            return true;
        }
    return false;
}

static void left(mg_x18_pass *c, u32 at, int why)
{
    if (why == LEFT_SP) c->left_sp++;
    else if (why == LEFT_ROOM) c->left_room++;
    else c->left_form++;
    if (!c->left_why) {
        c->left_first = at;
        c->left_why = why == LEFT_SP ? "x18 written into sp" : why == LEFT_ROOM ? "no island in a branch's reach" : "a form not rewritten";
    }
}

/* Whether `at` (from base) is a site of the pass's: its index in *k. */
static bool site_index(const mg_x18_pass *c, u32 at, u32 *k)
{
    u32 lo = 0, hi = c->ns;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (c->s[mid].at < at) lo = mid + 1;
        else hi = mid;
    }
    *k = lo;
    return lo < c->ns && c->s[lo].at == at;
}

/* The code section `at` (from base) is in: [*lo, *hi). */
static void section_of(const mg_lib *lib, u32 at, u32 *lo, u32 *hi)
{
    int k;
    *lo = 0;
    *hi = (u32)lib->vmax;
    for (k = 0; k < lib->ncode; k++)
        if (lib->code[k][0] <= at && at < lib->code[k][1]) {
            *lo = (u32)lib->code[k][0];
            *hi = (u32)lib->code[k][1];
        }
}

enum { RUN_MAX = 16 };

/*
 * Site `i` and its neighbours in one piece: the instructions after it up to the last of the sites among the next RUN_MAX
 * words, where none between is a branch, names sp, reads the pc or is otherwise not to be moved, and two registers are left
 * that none of them names. x18 is loaded into V once at the start and stored once at the end, the instructions between
 * copied as they are -- the sites renamed -- so that a run of straight-line code that uses x18 takes the piece's way in and
 * out once, not once an instruction. The run's first site branches to it; the others keep pieces of their own, for a
 * branch into the middle. How many sites it took (0: none made, the first takes a piece of its own).
 */
static u32 emit_run(mg_x18_pass *c, u32 i)
{
    mg_lib *lib = c->lib;
    asm64 *a = &c->a;
    u32 at = c->s[i].at, lo, hi, p, k, last = at, sites = 0, used = 1u << 18, free_regs, v;
    int V, B = -1, use = 0, first_use = 0;
    section_of(lib, at, &lo, &hi);
    for (p = at; p < at + 4 * RUN_MAX && p + 4 <= hi; p += 4) {
        bool site = site_index(c, p, &k);
        u32 w = site ? c->s[k].w : mg_rd32(lib->base + p), m;
        a64 r;
        int f;
        /* (A word of the code's own that names x18 and is no site is one the walk patched: tp-in-x18's ldr from the TEB.) */
        if (mg_patch_in_data(lib, p) || (!site && quick18(w) && names18(w))) break;
        a64_decode(w, &r);
        if (r.kind != K_PLAIN) break;
        for (f = 0; f < r.n; f++)
            if (r.sp[f] && reg_at(w, r.at[f]) == 31u) break;
        if (f < r.n) break;
        m = used | regs_named(w, &r);
        for (v = 0, free_regs = 0; v < 31; v++)
            if (!(m & (1u << v))) free_regs++;
        if (free_regs < 2) break;
        used = m;
        if (site) {
            int u = x18_use(w, &r);
            if (!first_use) first_use = u;
            use |= u;
            sites++;
            last = p;
        }
    }
    if (sites < 2) return 0;
    V = take(&used);
    if (use & W_) B = take(&used);
    start(c);
    if (B >= 0) {
        put(a, pair(STP_PRE, V, B, 31, -16));
        put_tp(c, a, B);
        if (first_use & R_) put(a, ldr_x(V, B, SLOT));
    } else {
        put(a, str_pre16(V));
        put_tp(c, a, V);
        put(a, ldr_x(V, V, SLOT));
    }
    for (p = at; p <= last; p += 4) {
        bool site = site_index(c, p, &k);
        u32 w = site ? c->s[k].w : mg_rd32(lib->base + p);
        a64 r;
        a64_decode(w, &r);
        put(a, site ? rename18(w, &r, V, -1) : w);
    }
    if (B >= 0) {
        put(a, str_x(V, B, SLOT));
        put(a, pair(LDP_POST, V, B, 31, 16));
    } else {
        put(a, ldr_post16(V));
    }
    put_to(a, 0x14000000u, FX_B, (mg_addr)(lib->base + last + 4), false);
    if (finish(c, lib->base + at) != DONE) return 0;
    c->runs++;
    c->run_sites += sites;
    return sites;
}

/* The start of the code `at` (from base) is in: its function's, where the unwind tables name one, else its stretch's or section's. */
static u32 code_start(mg_x18_pass *c, u32 at)
{
    u32 lo, hi, start;
    section_of(c->lib, at, &lo, &hi);
    is_code(c, at, lo, hi, &start);
    return start;
}

void mg_x18_rewrite(mg_x18_pass *c, u32 where, u32 offset)
{
    mg_lib *lib = c->lib;
    u32 i, k = 0, nleft;
    u8 *made = c->nq ? (u8 *)mg_alloc(c->nq) : NULL;
    c->where = where;
    c->offset = offset;
    for (i = 0; i < c->nq; i++)
        if (emit_seq(c, &c->q[i]) == DONE) {
            made[i] = 1;
            c->seqs++;
        }
    for (i = 0; i < c->ns; i++) {
        u32 at = c->s[i].at, w = c->s[i].w;
        u8 *site = lib->base + at;
        bool seq = in_seq(c, at, &k);
        int why;
        a64 r;
        a64_decode(w, &r);
        if (seq && !made[k]) {
            left(c, at, LEFT_FORM);                                     /* (its sequence could not be made whole: all of it left) */
            continue;
        }
        if (seq && at == c->q[k].lo) {
            why = DONE;                                                 /* the sequence's head: its piece is the sequence's */
        } else {
            switch (r.kind) {
            case K_PLAIN: why = emit_run(c, i) ? DONE : emit_plain(c, site, w, &r); break;
            case K_SYS: why = emit_sys(c, site, w, &r); break;
            case K_CB: case K_TB: why = emit_cb(c, site, w, &r); break;
            case K_ADR: case K_ADRP: case K_LIT: why = emit_pcrel(c, site, w, &r); break;
            case K_BLR: why = emit_blr(c, site); break;
            case K_BR: case K_RET: why = emit_br(c, site, at, code_start(c, at), r.kind == K_RET); break;
            /* (Inside a sequence made whole: for a branch into its middle, which compiled code never makes.) */
            case K_EXLD: case K_EXST: why = seq ? emit_plain(c, site, w, &r) : LEFT_FORM; break;
            default: why = LEFT_FORM; break;
            }
        }
        if (why != DONE) {
            left(c, at, why);
            continue;
        }
        c->done++;
        if (!(x18_use(w, &r) & W_)) c->reads++;
    }
    free(made);
    nleft = c->left_sp + c->left_form + c->left_room;
    lib->stats.x18_rewritten += c->done;
    lib->stats.x18_reads += c->reads;
    lib->stats.x18_seqs += c->seqs;
    lib->stats.x18_tables += c->tables;
    lib->stats.x18_traps += c->traps;
    lib->stats.x18_runs += c->runs;
    lib->stats.x18_left += nleft;
    lib->stats.x18_doubt += c->doubt;
    lib->stats.x18_outside += c->outside;
    lib->stats.x18_island += (u32)c->island;
    {
        char first_left[64] = "", first_doubt[64] = "";
        if (nleft) snprintf(first_left, sizeof(first_left), ", the first at +0x%x: %s", (unsigned)c->left_first, c->left_why);
        if (c->doubt) snprintf(first_doubt, sizeof(first_doubt), ", the first at +0x%x", (unsigned)c->doubt_first);
        mg_log(nleft || c->doubt ? MG_LOG_WARN : MG_LOG_INFO,
               "ld: %s: x18 made a word of the thread's block, a virtual x18: %u instructions rewritten (%u read it alone, %u write "
               "it; %u of them outside the unwind tables' functions, in %u stretches that read as code), %u exclusive sequences "
               "whole, %u jump tables, %u branches by trap, %u leading a run of neighbours made one piece (%u sites in those); %u KB of island, %llu ms; %u left as they are (%u x18 into sp, %u of "
               "forms not rewritten, %u out of an island's reach%s); %u in doubt, outside the unwind tables' functions among words "
               "that do not read as code%s",
               lib->name, (unsigned)c->done, (unsigned)c->reads, (unsigned)(c->done - c->reads), (unsigned)c->outside,
               (unsigned)c->stretches, (unsigned)c->seqs, (unsigned)c->tables, (unsigned)c->traps, (unsigned)c->runs,
               (unsigned)c->run_sites, (unsigned)((c->island + 1023) / 1024), (unsigned long long)((mg_time_monotonic_ns() - c->t0) / 1000000ull),
               (unsigned)nleft, (unsigned)c->left_sp, (unsigned)c->left_form, (unsigned)c->left_room, first_left,
               (unsigned)c->doubt, first_doubt);
    }
}

u32 mg_x18_writes(const mg_x18_pass *c) { return c ? c->writes : 0; }

void mg_x18_free(mg_x18_pass *c)
{
    if (!c) return;
    free(c->s);
    free(c->q);
    free(c);
}

/*
 * The trap of a br x18 (or ret x18) no piece answers, `udf #0xa7`: the thread goes where the slot of x18 says, every
 * register as it was.
 */
bool mg_patch_x18_fault(mg_addr pc, mg_addr *regs, mg_addr *target)
{
    const mg_lib *lib;
    void **tp;
    (void)regs;
    if (!pc || (pc & 3u) || mg_rd32((const void *)pc) != UDF_BR18) return false;
    /* (In a library whose x18 is made virtual, or its island: an app's own udf #0xa7 elsewhere is its own.) */
    lib = mg_ld_lib_of((const void *)pc);
    if (!lib || !lib->stats.x18_rewritten) return false;
    tp = (void **)mg_guest_tp_get();
    if (!tp) return false;
    *target = (mg_addr)tp[MG_TCB_X18];
    return true;
}

#endif /* MG_ARCH_ARM64 */
