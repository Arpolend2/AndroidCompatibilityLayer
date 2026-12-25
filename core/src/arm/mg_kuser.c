/* The kernel's user helpers, done where Windows has no such page, and the instructions Linux's kernel does for old ARM code:
   see mg_kuser.h. */
#include "mg_kuser.h"

#include "../host/mg_host.h"

#define KUSER_CMPXCHG64 0xffff0f60u
#define KUSER_BARRIER 0xffff0fa0u
#define KUSER_CMPXCHG 0xffff0fc0u
#define KUSER_GET_TLS 0xffff0fe0u
#define KUSER_VERSION 0xffff0ffcu
#define CPSR_C 0x20000000u

static volatile i32 g_fence;

static void set_carry(u32 *cpsr, bool on)
{
    if (cpsr) *cpsr = on ? (*cpsr | CPSR_C) : (*cpsr & ~CPSR_C);
}

bool mg_kuser_call(mg_addr pc, u32 *regs, u32 *cpsr, u32 tls, mg_addr *resume)
{
    switch ((u32)pc) {
    case KUSER_GET_TLS:
        regs[0] = tls;
        break;
    case KUSER_BARRIER:
        mg_atomic_add(&g_fence, 0);    /* an interlocked operation: a full barrier */
        break;
    case KUSER_CMPXCHG: {
        /* int __kuser_cmpxchg(int oldval, int newval, volatile int *ptr): 0 and C set when *ptr was oldval and is now newval. */
        bool swapped = (u32)mg_atomic_cas((volatile i32 *)(mg_addr)regs[2], (i32)regs[0], (i32)regs[1]) == regs[0];
        regs[0] = swapped ? 0u : 1u;
        set_carry(cpsr, swapped);
        break;
    }
    case KUSER_CMPXCHG64: {
        /* int __kuser_cmpxchg64(const int64_t *oldval, const int64_t *newval, volatile int64_t *ptr), as the other. */
        i64 expect = *(const i64 *)(mg_addr)regs[0];
        bool swapped = mg_atomic_cas64((volatile i64 *)(mg_addr)regs[2], expect, *(const i64 *)(mg_addr)regs[1]) == expect;
        regs[0] = swapped ? 0u : 1u;
        set_carry(cpsr, swapped);
        break;
    }
    default:
        return false;
    }
    *resume = regs[14];
    return true;
}

static u16 half(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }

bool mg_kuser_read(mg_addr address, const u8 *insn, bool thumb, u32 *regs, mg_addr *next)
{
    u32 rt, rn, base, at, len;
    bool wb = false;
    if ((u32)address != KUSER_VERSION) return false;
    if (thumb) {
        u16 h = half(insn);
        if ((h & 0xf800) == 0x6800) {                          /* LDR Rt, [Rn, #imm5 * 4] */
            rt = h & 7;
            rn = (h >> 3) & 7;
            base = regs[rn];
            at = base + ((h >> 6) & 31) * 4;
            len = 2;
        } else if ((h & 0xfe00) == 0x5800) {                   /* LDR Rt, [Rn, Rm] */
            rt = h & 7;
            rn = (h >> 3) & 7;
            base = regs[rn];
            at = base + regs[(h >> 6) & 7];
            len = 2;
        } else if ((h & 0xfff0) == 0xf8d0) {                   /* LDR.W Rt, [Rn, #imm12] */
            u16 h2 = half(insn + 2);
            rn = h & 15;
            rt = h2 >> 12;
            base = regs[rn];
            at = base + (h2 & 0xfff);
            len = 4;
        } else if ((h & 0xfff0) == 0xf850 && (half(insn + 2) & 0x0800)) {   /* LDR Rt, [Rn, #+/-imm8] with P, U and W */
            u16 h2 = half(insn + 2);
            u32 imm = h2 & 0xff, off;
            bool p = (h2 >> 10) & 1, u = (h2 >> 9) & 1, w = (h2 >> 8) & 1;
            rn = h & 15;
            rt = h2 >> 12;
            base = regs[rn];
            off = u ? base + imm : base - imm;
            at = p ? off : base;
            wb = w || !p;
            if (wb) base = off;
            len = 4;
        } else {
            return false;
        }
    } else {
        u32 w32 = (u32)insn[0] | ((u32)insn[1] << 8) | ((u32)insn[2] << 16) | ((u32)insn[3] << 24);
        u32 imm = w32 & 0xfff, off;
        bool p, u, w;
        if ((w32 & 0x0e500000u) != 0x04100000u) return false;   /* LDR (immediate), not byte, not a register offset */
        p = (w32 >> 24) & 1;
        u = (w32 >> 23) & 1;
        w = (w32 >> 21) & 1;
        rn = (w32 >> 16) & 15;
        rt = (w32 >> 12) & 15;
        base = regs[rn];
        off = u ? base + imm : base - imm;
        at = p ? off : base;
        wb = w || !p;
        if (wb) base = off;
        len = 4;
    }
    if (rt == 15 || rn == 15 || at != KUSER_VERSION) return false;
    if (wb) regs[rn] = base;
    regs[rt] = MG_KUSER_VERSION;
    *next = ((mg_addr)insn + len) | (thumb ? 1u : 0u);
    return true;
}

/* Whether an instruction of the condition `cond` (its top four bits, not 1111) runs with the flags of `cpsr`. */
static bool cond_holds(u32 cond, u32 cpsr)
{
    bool n = (cpsr >> 31) & 1, z = (cpsr >> 30) & 1, c = (cpsr >> 29) & 1, v = (cpsr >> 28) & 1, r;
    switch (cond >> 1) {
    case 0: r = z; break;                  /* EQ, NE */
    case 1: r = c; break;                  /* CS, CC */
    case 2: r = n; break;                  /* MI, PL */
    case 3: r = v; break;                  /* VS, VC */
    case 4: r = c && !z; break;            /* HI, LS */
    case 5: r = n == v; break;             /* GE, LT */
    case 6: r = n == v && !z; break;       /* GT, LE */
    default: return true;                  /* AL */
    }
    return (cond & 1) ? !r : r;
}

bool mg_kuser_swp(const u8 *insn, u32 *regs, u32 cpsr)
{
    u32 w32 = (u32)insn[0] | ((u32)insn[1] << 8) | ((u32)insn[2] << 16) | ((u32)insn[3] << 24);
    u32 rn = (w32 >> 16) & 15, rt = (w32 >> 12) & 15, rt2 = w32 & 15, at, value;
    if ((w32 & 0x0fb00ff0u) != 0x01000090u || (w32 >> 28) == 15 || rn == 15 || rt == 15 || rt2 == 15) return false;
    if (!cond_holds(w32 >> 28, cpsr)) return true;
    at = regs[rn];
    value = regs[rt2];
    if (!(w32 & 0x00400000u) && (at & 3u)) return false;
    if (w32 & 0x00400000u) {
        /* A byte: the word it is in, put back whole with the one byte new, until no other thread wrote between. */
        volatile i32 *word = (volatile i32 *)(mg_addr)(at & ~3u);
        u32 shift = (at & 3u) * 8, was;
        do was = (u32)*word;
        while ((u32)mg_atomic_cas(word, (i32)was, (i32)((was & ~(0xffu << shift)) | ((value & 0xffu) << shift))) != was);
        regs[rt] = (was >> shift) & 0xffu;
    } else {
        regs[rt] = (u32)mg_atomic_xchg((volatile i32 *)(mg_addr)at, (i32)value);
    }
    return true;
}

/* ------------------------------------------------- loads and stores of several words not aligned */

static u32 rd_word(u32 at)
{
    u32 v;
    memcpy(&v, (const void *)(mg_addr)at, 4);
    return v;
}

static void wr_word(u32 at, u32 v) { memcpy((void *)(mg_addr)at, &v, 4); }

/* An IT block's state moved on past one instruction, as the processor moves it (ITSTATE in CPSR[15:10] and [26:25]). */
static void it_advance(u32 *cpsr)
{
    u32 it;
    if (!cpsr) return;
    it = ((*cpsr >> 8) & 0xFCu) | ((*cpsr >> 25) & 3u);
    if (!it) return;
    it = (it & 7u) == 0 ? 0 : (it & 0xE0u) | ((it << 1) & 0x1Fu);
    *cpsr = (*cpsr & ~0x0600FC00u) | ((it & 0xFCu) << 8) | ((it & 3u) << 25);
}

/* LDRD or STRD of rt and rt2 at `at`, the base rn written back with `wb` (its new value) where `write_back`. */
static void do_pair(u32 *regs, bool load, u32 rt, u32 rt2, u32 at, u32 rn, bool write_back, u32 wb)
{
    if (load) {
        u32 a = rd_word(at), b = rd_word(at + 4);
        if (write_back) regs[rn] = wb;
        regs[rt] = a;
        regs[rt2] = b;
    } else {
        wr_word(at, regs[rt]);
        wr_word(at + 4, regs[rt2]);
        if (write_back) regs[rn] = wb;
    }
}

/*
 * LDM or STM of `list` from `at` up (the lowest register at the lowest address), the base rn then `wb` where `write_back`
 * (not where an LDM loads rn itself). pc loaded: *jump says so and where, as a BX takes it.
 */
static void do_multiple(u32 *regs, bool load, u32 list, u32 at, u32 rn, bool write_back, u32 wb, bool *jump, u32 *to)
{
    u32 saved[16], r;
    memcpy(saved, regs, sizeof(saved));
    *jump = false;
    for (r = 0; r < 16; r++) {
        if (!(list & (1u << r))) continue;
        if (load) {
            u32 v = rd_word(at);
            if (r == 15) {
                *jump = true;
                *to = v;
            } else {
                regs[r] = v;
            }
        } else {
            wr_word(at, saved[r]);
        }
        at += 4;
    }
    if (write_back && !(load && (list & (1u << rn)))) regs[rn] = wb;
}

static u32 popcount16(u32 v)
{
    u32 n = 0;
    for (v &= 0xFFFFu; v; v &= v - 1) n++;
    return n;
}

bool mg_kuser_align(const u8 *insn, bool thumb, u32 *regs, u32 *cpsr, mg_addr *next)
{
    u32 cpsr_now = cpsr ? *cpsr : 0, to = 0;
    bool jump = false;
    if (thumb) {
        u32 h1 = (u32)insn[0] | ((u32)insn[1] << 8), pc = (u32)(mg_addr)insn + 4, len = 2;
        if (h1 >= 0xE800) {
            u32 h2 = (u32)insn[2] | ((u32)insn[3] << 8);
            len = 4;
            if ((h1 & 0xFE40) == 0xE840 && (h1 & 0x0120)) {
                /* LDRD or STRD (immediate; literal for LDRD with Rn 15): 1110 100P U1WL Rn | Rt Rt2 imm8 */
                bool p = (h1 >> 8) & 1, u = (h1 >> 7) & 1, w = (h1 >> 5) & 1, l = (h1 >> 4) & 1;
                u32 rn = h1 & 15, rt = h2 >> 12, rt2 = (h2 >> 8) & 15, imm = (h2 & 0xFF) << 2;
                u32 base = rn == 15 ? (pc & ~3u) : regs[rn], off = u ? base + imm : base - imm;
                if (rt == 13 || rt == 15 || rt2 == 13 || rt2 == 15 || (l && rt == rt2) || (w && (rn == 15 || rn == rt || rn == rt2))) return false;
                if (rn == 15 && (w || !l)) return false;
                do_pair(regs, l, rt, rt2, p ? off : base, rn, w, off);
            } else if ((h1 & 0xFFC0) == 0xE880 || (h1 & 0xFFC0) == 0xE900) {
                /* LDM or STM, IA or DB (PUSH.W and POP.W among them): 1110 100 op 0 W L Rn | P M 0 list */
                bool ia = (h1 & 0xFFC0) == 0xE880, w = (h1 >> 5) & 1, l = (h1 >> 4) & 1;
                u32 rn = h1 & 15, list = h2, n = popcount16(list), base = regs[rn];
                /* (Unpredictable, and not done: sp in the list, pc stored, pc and lr both loaded, fewer than two registers.) */
                if (rn == 15 || n < 2 || (list & 0x2000u) || (!l && (list & 0x8000u)) || (l && (list & 0xC000u) == 0xC000u)) return false;
                do_multiple(regs, l, list, ia ? base : base - 4 * n, rn, w, ia ? base + 4 * n : base - 4 * n, &jump, &to);
            } else {
                return false;
            }
        } else if ((h1 & 0xF000) == 0xC000) {
            /* LDM or STM (16-bit): 1100 L Rn list -- STM writes back always, LDM unless it loads Rn */
            bool l = (h1 >> 11) & 1;
            u32 rn = (h1 >> 8) & 7, list = h1 & 0xFF, n = popcount16(list), base = regs[rn];
            if (!n) return false;
            do_multiple(regs, l, list, base, rn, true, base + 4 * n, &jump, &to);
        } else if ((h1 & 0xFE00) == 0xB400 || (h1 & 0xFE00) == 0xBC00) {
            /* PUSH (1011 010M list, M lr) or POP (1011 110P list, P pc) */
            bool l = (h1 & 0x0800) != 0;
            u32 list = (h1 & 0xFF) | ((h1 & 0x100) ? (l ? 0x8000u : 0x4000u) : 0), n = popcount16(list), sp = regs[13];
            if (!n) return false;
            do_multiple(regs, l, list, l ? sp : sp - 4 * n, 13, true, l ? sp + 4 * n : sp - 4 * n, &jump, &to);
        } else {
            return false;
        }
        it_advance(cpsr);
        *next = jump ? (mg_addr)to : (((mg_addr)insn + len) | 1u);
        return true;
    }
    {
        u32 w32 = (u32)insn[0] | ((u32)insn[1] << 8) | ((u32)insn[2] << 16) | ((u32)insn[3] << 24), cond = w32 >> 28;
        bool p = (w32 >> 24) & 1, u = (w32 >> 23) & 1, w = (w32 >> 21) & 1;
        bool pair = (w32 & 0x0E1000D0u) == 0x000000D0u, multiple = (w32 & 0x0E400000u) == 0x08000000u;
        u32 rn = (w32 >> 16) & 15;
        if (cond == 15 || (!pair && !multiple)) return false;
        if (pair) {
            /* LDRD (op 1101) or STRD (1111): cond 000P UIW0 Rn Rt imm4H|0000 1101|1111 imm4L|Rm */
            bool l = ((w32 >> 5) & 3u) == 2, imm = (w32 >> 22) & 1, wb = w || !p;
            u32 rt = (w32 >> 12) & 15, rm = w32 & 15;
            if ((rt & 1) || rt == 14 || (!p && w) || (!imm && ((w32 >> 8) & 15))) return false;
            if (wb && (rn == 15 || rn == rt || rn == rt + 1)) return false;
            if (!imm && (rm == 15 || (l && (rm == rt || rm == rt + 1)))) return false;
            if (cond_holds(cond, cpsr_now)) {
                u32 offset = imm ? (((w32 >> 4) & 0xF0u) | (w32 & 15)) : regs[rm];
                u32 base = rn == 15 ? (u32)(mg_addr)insn + 8 : regs[rn], off = u ? base + offset : base - offset;
                do_pair(regs, l, rt, rt + 1, p ? off : base, rn, wb, off);
            }
        } else {
            /* LDM or STM, not the user registers' form (S): cond 100P U0WL Rn list */
            bool l = (w32 >> 20) & 1;
            u32 list = w32 & 0xFFFFu, n = popcount16(list);
            if (rn == 15 || !n || (!l && (list & 0x8000u))) return false;
            if (cond_holds(cond, cpsr_now)) {
                u32 base = regs[rn], lo = u ? (p ? base + 4 : base) : (p ? base - 4 * n : base - 4 * n + 4);
                do_multiple(regs, l, list, lo, rn, w, u ? base + 4 * n : base - 4 * n, &jump, &to);
            }
        }
        *next = jump ? (mg_addr)to : (mg_addr)insn + 4;
        return true;
    }
}
