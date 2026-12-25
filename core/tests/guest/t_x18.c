/*
 * Code that uses x18 as a register of its own, as compilers before Android 10's made it (Unity 6's PhysX, Enlighten,
 * NvCloth and FMOD): the loader makes x18 a word of the thread's block, rewriting every instruction that names it
 * (arm64/mg_x18_arm64.c). Built twice: libt_x18.so, loaded with that on, and libt_x18_plain.so, loaded with it off, whose
 * results -- run while nothing touches x18 behind the code's back -- are what the first one's must be while the tests'
 * host writes junk into x18 at its timer's signals, as Windows puts the TEB there at every interrupt
 * (core/tests/mg_tests.c, test_virtual_x18). What each function is:
 *
 *   t_x18_forms(out)      x18 in every form, each step's result in out[0..63] (differences, never addresses): data
 *                         processing (mov, movk, add and sub shifted and extended, logic, cmp/cmn/tst, the csel family,
 *                         madd, msub, umulh, udiv, bitfields, extr), loads and stores with x18 as the base (offsets, pre-
 *                         and post-index, a register offset, ldp, stp) and as the register moved (w18, ldrsh, strb, ldp
 *                         with x17), sp's forms (offsets, add x18, sp; cmp sp, x18; a push and a pop by writeback; a
 *                         register offset from sp), cbz, cbnz, tbz, tbnz, adr, adrp, ldr of literals, msr and mrs of
 *                         nzcv, mrs of tpidr_el0 and fpcr, fmov, ins, umov, dup, smov, scvtf, fcvtzs, and LSE's ldadd,
 *                         cas and swp; out[512..1023] its scratch
 *   t_x18_allregs(io)     every register but x18 given io[n], x18 the only one to work with -- 408 of the 412 functions
 *                         of libunity.so's unwind tables that write x18 have no other -- and every register back in io,
 *                         x18's result in io[18]
 *   t_x18_switch(i)       a jump table dispatched by br x18, clang's way: 100 + i for 0..4, -1 else
 *   t_x18_switch2(i)      the same with the table's address in x18 and its entry loaded elsewhere, FreeType's way in
 *                         libminecraftpe.so: 199 + i for 1..5, -1 else
 *   t_x18_switch3(i)      clang's way with x18 the index, loaded over: 299 + i for 1..5, -1 else
 *   t_x18_jump(i)         br x18 to an address made by adr and add, no table: 7 + i for 0, 1
 *   t_x18_call(fn, arg)   blr x18: fn(arg); t_x18_tail(fn, arg) the same by ret x18 to fn, as a tail call
 *   t_x18_middle(i)       a branch into the middle of what is rewritten: 101 for 0, 111 else
 *   t_x18_atomic_add(p, n)  *p += 1, n times, by ldaxr x18 ... stlxr: an exclusive sequence that names x18
 *   t_x18_cas(p, old, new)  compare and swap by an exclusive sequence leaving it by b.ne: 1 swapped, else the value seen
 *   t_x18_spin(n)         a loop of n turns with x18 live throughout
 *   t_x18_walk(table, n, reps)  FMOD's +0x185a4e8's way: x18 the pointer of a walk through 0x38-byte entries
 *   t_x18_sigmask(how, set, mark)  x18 = mark, rt_sigprocmask by svc, then x18: a signal's handler that runs inside the
 *                         call and writes x18 itself (t_x18_set) leaves the caller's x18 as it was
 *   t_x18_set(v)          x18 = v
 */
#include "t_abi.h"

typedef unsigned long t_u64;

__asm__(".text\n"
        ".arch armv8.1-a\n"

        ".globl t_x18_forms\n.type t_x18_forms, %function\n"
        "t_x18_forms:\n"
        "  stp x29, x30, [sp, #-32]!\n"
        "  mov x29, sp\n"
        /* data processing */
        "  mov x1, #0x1111\n  mov x2, #-7\n"
        "  mov x18, #0x1234\n  movk x18, #0x5678, lsl #16\n  str x18, [x0, #0]\n"
        "  add x18, x18, #3\n  add x18, x18, x1, lsl #2\n  sub x18, x18, w2, sxtw\n  str x18, [x0, #8]\n"
        "  orr x18, x18, #0xff00\n  eor x18, x18, x1\n  and w18, w18, #0xfffff\n  str x18, [x0, #16]\n"
        "  cmp x18, #5\n  cset x3, hi\n  cmn x18, x1\n  cset x4, eq\n  tst x18, #1\n  cset x5, ne\n"
        "  add x3, x3, x4, lsl #1\n  add x3, x3, x5, lsl #2\n  str x3, [x0, #24]\n"
        "  cmp x1, x18\n  csel x18, x1, x2, lo\n  csinc x18, x18, x1, ne\n  cneg x18, x18, mi\n  str x18, [x0, #32]\n"
        "  mov x18, #77\n  madd x18, x1, x2, x18\n  msub x6, x18, x1, x2\n  umulh x7, x18, x18\n  mov x9, #3\n  udiv x18, x18, x9\n"
        "  stp x18, x6, [x0, #40]\n  str x7, [x0, #56]\n"
        "  bfi x18, x1, #8, #8\n  ubfx x8, x18, #4, #12\n  sbfiz x18, x18, #3, #10\n  extr x18, x18, x1, #7\n  stp x18, x8, [x0, #64]\n"
        "  mvn x18, x18\n  neg w18, w18\n  lsl x18, x18, #5\n  asr x18, x18, #2\n  ror x18, x18, #9\n  rbit x18, x18\n  clz x9, x18\n"
        "  stp x18, x9, [x0, #80]\n"
        /* loads and stores with x18 as the base, in out[64..] */
        "  add x18, x0, #512\n"
        "  str x1, [x18, #8]\n  ldr x9, [x18, #8]\n"
        "  str x2, [x18], #16\n"
        "  ldr x10, [x18, #-8]!\n"
        "  stp x1, x2, [x18, #16]!\n  ldp x11, x12, [x18, #-8]\n"
        "  mov x14, #8\n  ldr x13, [x18, x14]\n  ldrb w15, [x18, #1]\n  ldrsw x16, [x18]\n  ldur x17, [x18, #-4]\n"
        "  sub x18, x18, x0\n"
        "  stp x18, x9, [x0, #96]\n  stp x10, x11, [x0, #112]\n  stp x12, x13, [x0, #128]\n  stp x15, x16, [x0, #144]\n  str x17, [x0, #160]\n"
        /* x18 the register moved */
        "  ldr x18, [x0, #8]\n  str x18, [x0, #168]\n"
        "  ldp x18, x17, [x0, #16]\n  stp x17, x18, [x0, #176]\n"
        "  ldr w18, [x0, #36]\n  str w18, [x0, #192]\n  strb w18, [x0, #196]\n  ldrsh x18, [x0, #194]\n  str x18, [x0, #200]\n"
        /* sp's forms */
        "  sub sp, sp, #64\n"
        "  mov x18, #0x5151\n  str x18, [sp, #8]\n  ldr x9, [sp, #8]\n"
        "  stp x18, x1, [sp, #16]\n  ldp x10, x11, [sp, #16]\n  ldr x18, [sp, #24]\n  mov x13, x18\n"
        "  add x18, sp, #32\n  mov x12, sp\n  sub x12, x18, x12\n"
        "  mov x18, sp\n  cmp sp, x18\n  cset x14, eq\n"
        "  mov x18, #0x6262\n  stp x18, x2, [sp, #-16]!\n  ldp x15, x16, [sp]\n  mov x18, #0\n  ldp x18, x2, [sp], #16\n  add x15, x15, x18\n"
        "  mov x16, #40\n  str x18, [sp, x16]\n  ldr x17, [sp, #40]\n  ldr x18, [sp, x16]\n  add x17, x17, x18\n"
        "  add sp, sp, #64\n"
        "  stp x9, x10, [x0, #208]\n  stp x11, x12, [x0, #224]\n  stp x13, x14, [x0, #240]\n  stp x15, x16, [x0, #256]\n  str x17, [x0, #272]\n"
        /* compare and branch, test and branch */
        "  mov x9, #0\n  mov x18, #0\n"
        "  cbz x18, 1f\n  orr x9, x9, #1\n1:\n"
        "  cbnz x18, 2f\n  orr x9, x9, #2\n2:\n"
        "  mov x18, #6\n"
        "  tbz x18, #1, 3f\n  orr x9, x9, #4\n3:\n"
        "  tbnz w18, #0, 4f\n  orr x9, x9, #8\n4:\n"
        "  tbz x18, #63, 5f\n  orr x9, x9, #16\n5:\n"
        "  cbnz w18, 6f\n  orr x9, x9, #32\n6:\n"
        "  str x9, [x0, #280]\n"
        /* adr, adrp, literals */
        "  adr x18, 7f\n  adr x9, 7f\n  sub x9, x18, x9\n"
        "  adrp x18, 7f\n  adrp x10, 7f\n  sub x10, x18, x10\n"
        "  ldr x18, 7f\n  mov x11, x18\n"
        "  ldr w18, 8f\n  mov x12, x18\n"
        "  ldrsw x18, 8f\n  mov x13, x18\n"
        "  b 9f\n"
        "  .p2align 3\n"
        "7: .quad 0x0123456789abcdef\n"
        "8: .word 0x89abcdef\n  .word 0\n"
        "9:\n"
        "  stp x9, x10, [x0, #288]\n  stp x11, x12, [x0, #304]\n  str x13, [x0, #320]\n"
        /* the system's registers */
        "  mov x18, #0x60000000\n  msr nzcv, x18\n  cset x9, eq\n  cset x10, cs\n"
        "  mrs x18, nzcv\n  mov x11, x18\n"
        "  mrs x18, tpidr_el0\n  mrs x12, tpidr_el0\n  sub x12, x18, x12\n"
        "  mrs x18, fpcr\n  mov x13, x18\n"
        "  stp x9, x10, [x0, #328]\n  stp x11, x12, [x0, #344]\n  str x13, [x0, #360]\n"
        /* vector and floating point registers */
        "  mov x18, #0x3ff0000000000000\n  fmov d0, x18\n  fadd d0, d0, d0\n  fmov x18, d0\n  mov x9, x18\n"
        "  mov x18, #0x77\n  ins v1.d[1], x18\n  ins v1.d[0], xzr\n  umov x18, v1.d[1]\n  mov x10, x18\n"
        "  mov w18, #0x4242\n  dup v2.4s, w18\n  umov w11, v2.s[2]\n"
        "  mov x18, #-12\n  scvtf d3, x18\n  fcvtzs x18, d3\n  mov x12, x18\n"
        "  fmov x18, v1.d[1]\n  mov x13, x18\n"
        "  smov x18, v2.h[1]\n  mov x14, x18\n"
        "  stp x9, x10, [x0, #368]\n  stp x11, x12, [x0, #384]\n  stp x13, x14, [x0, #400]\n"
        /* LSE's atomics, on out[75] */
        "  add x9, x0, #600\n  mov x10, #5\n  str x10, [x9]\n"
        "  mov x18, #3\n  ldadd x18, x11, [x9]\n"
        "  mov x18, #0\n  ldaddal x10, x18, [x9]\n  mov x12, x18\n"
        "  mov x18, #13\n  mov x13, #40\n  cas x18, x13, [x9]\n  ldr x14, [x9]\n  mov x15, x18\n"
        "  mov x18, #1\n  swp x18, x18, [x9]\n  mov x16, x18\n  ldr x17, [x9]\n"
        "  stp x11, x12, [x0, #416]\n  stp x14, x15, [x0, #432]\n  stp x16, x17, [x0, #448]\n"
        "  ldp x29, x30, [sp], #32\n"
        "  ret\n"
        ".size t_x18_forms, .-t_x18_forms\n"

        /* Every register a mark, x18 the only one to work with. */
        ".globl t_x18_allregs\n.type t_x18_allregs, %function\n"
        "t_x18_allregs:\n"
        "  stp x29, x30, [sp, #-112]!\n"
        "  stp x19, x20, [sp, #16]\n  stp x21, x22, [sp, #32]\n  stp x23, x24, [sp, #48]\n  stp x25, x26, [sp, #64]\n"
        "  stp x27, x28, [sp, #80]\n  str x0, [sp, #96]\n"
        "  ldp x1, x2, [x0, #8]\n  ldp x3, x4, [x0, #24]\n  ldp x5, x6, [x0, #40]\n  ldp x7, x8, [x0, #56]\n"
        "  ldp x9, x10, [x0, #72]\n  ldp x11, x12, [x0, #88]\n  ldp x13, x14, [x0, #104]\n  ldp x15, x16, [x0, #120]\n"
        "  ldr x17, [x0, #136]\n  ldp x19, x20, [x0, #152]\n  ldp x21, x22, [x0, #168]\n  ldp x23, x24, [x0, #184]\n"
        "  ldp x25, x26, [x0, #200]\n  ldp x27, x28, [x0, #216]\n  ldp x29, x30, [x0, #232]\n  ldr x0, [x0]\n"
        "  mov x18, x0\n  add x18, x18, x1\n  eor x18, x18, x2\n  add x18, x18, x3, lsl #1\n  eor x18, x18, x4, lsr #3\n"
        "  add x18, x18, x5\n  sub x18, x18, x6\n  eor x18, x18, x7\n  add x18, x18, x8\n  madd x18, x18, x9, x10\n"
        "  eor x18, x18, x11\n  add x18, x18, x12\n  orr x18, x18, x13, lsl #2\n  add x18, x18, x14\n  eor x18, x18, x15\n"
        "  add x18, x18, x16\n  sub x18, x18, x17\n  add x18, x18, x19\n  eor x18, x18, x20\n  add x18, x18, x21\n"
        "  eor x18, x18, x22\n  add x18, x18, x23\n  eor x18, x18, x24\n  add x18, x18, x25\n  eor x18, x18, x26\n"
        "  add x18, x18, x27\n  eor x18, x18, x28\n  add x18, x18, x29\n  eor x18, x18, x30\n"
        "  str x18, [sp, #104]\n  ldr x18, [sp, #104]\n  ror x18, x18, #13\n  cmp x18, x5\n  csel x18, x18, x6, ne\n"
        "  str x18, [sp, #104]\n"
        "  ldr x18, [sp, #96]\n"
        "  stp x0, x1, [x18]\n  stp x2, x3, [x18, #16]\n  stp x4, x5, [x18, #32]\n  stp x6, x7, [x18, #48]\n"
        "  stp x8, x9, [x18, #64]\n  stp x10, x11, [x18, #80]\n  stp x12, x13, [x18, #96]\n  stp x14, x15, [x18, #112]\n"
        "  stp x16, x17, [x18, #128]\n  stp x19, x20, [x18, #152]\n  stp x21, x22, [x18, #168]\n  stp x23, x24, [x18, #184]\n"
        "  stp x25, x26, [x18, #200]\n  stp x27, x28, [x18, #216]\n  stp x29, x30, [x18, #232]\n"
        "  ldr x0, [sp, #104]\n  str x0, [x18, #144]\n"
        "  ldp x19, x20, [sp, #16]\n  ldp x21, x22, [sp, #32]\n  ldp x23, x24, [sp, #48]\n  ldp x25, x26, [sp, #64]\n"
        "  ldp x27, x28, [sp, #80]\n"
        "  ldp x29, x30, [sp], #112\n"
        "  ret\n"
        ".size t_x18_allregs, .-t_x18_allregs\n"

        /* A jump table dispatched by br x18, as clang makes one. */
        ".globl t_x18_switch\n.type t_x18_switch, %function\n"
        "t_x18_switch:\n"
        "  cmp w0, #4\n  b.hi 19f\n"
        "  adrp x9, t_x18_table\n  add x9, x9, :lo12:t_x18_table\n"
        "  ldrsw x18, [x9, x0, lsl #2]\n  add x18, x18, x9\n  br x18\n"
        "10: mov x0, #100\n  ret\n"
        "11: mov x0, #101\n  ret\n"
        "12: mov x0, #102\n  ret\n"
        "13: mov x0, #103\n  ret\n"
        "14: mov x0, #104\n  ret\n"
        "19: mov x0, #-1\n  ret\n"
        ".size t_x18_switch, .-t_x18_switch\n"
        ".section .rodata\n  .p2align 2\n"
        "t_x18_table: .word 10b - t_x18_table, 11b - t_x18_table, 12b - t_x18_table, 13b - t_x18_table, 14b - t_x18_table\n"
        ".text\n"

        /*
         * The same with the table's address in x18 itself and the entry loaded into another register, other loads between,
         * as FreeType's switches in Minecraft's libminecraftpe.so (1.14.60, +0x37327f4 and +0x44d1ef4) have it.
         */
        ".globl t_x18_switch2\n.type t_x18_switch2, %function\n"
        "t_x18_switch2:\n"
        "  sub w9, w0, #1\n  cmp w9, #4\n  b.hi 29f\n"
        "  adrp x18, t_x18_table2\n  add x18, x18, :lo12:t_x18_table2\n"
        "  ldrsw x0, [x18, x9, lsl #2]\n  ldrb w10, [x18]\n  ldrb w11, [x18, #1]\n"
        "  add x18, x0, x18\n  br x18\n"
        "20: mov x0, #200\n  ret\n"
        "21: mov x0, #201\n  ret\n"
        "22: mov x0, #202\n  ret\n"
        "23: mov x0, #203\n  ret\n"
        "24: mov x0, #204\n  ret\n"
        "29: mov x0, #-1\n  ret\n"
        ".size t_x18_switch2, .-t_x18_switch2\n"
        ".section .rodata\n  .p2align 2\n"
        "t_x18_table2: .word 20b - t_x18_table2, 21b - t_x18_table2, 22b - t_x18_table2, 23b - t_x18_table2, 24b - t_x18_table2\n"
        ".text\n"

        /* And clang's with x18 the index too, loaded over (FreeType's +0x44bc9c0 there). */
        ".globl t_x18_switch3\n.type t_x18_switch3, %function\n"
        "t_x18_switch3:\n"
        "  sub w18, w0, #1\n  cmp w18, #4\n  b.hi 39f\n"
        "  adrp x9, t_x18_table3\n  add x9, x9, :lo12:t_x18_table3\n"
        "  ldrsw x18, [x9, x18, lsl #2]\n  add x18, x18, x9\n  br x18\n"
        "30: mov x0, #300\n  ret\n"
        "31: mov x0, #301\n  ret\n"
        "32: mov x0, #302\n  ret\n"
        "33: mov x0, #303\n  ret\n"
        "34: mov x0, #304\n  ret\n"
        "39: mov x0, #-1\n  ret\n"
        ".size t_x18_switch3, .-t_x18_switch3\n"
        ".section .rodata\n  .p2align 2\n"
        "t_x18_table3: .word 30b - t_x18_table3, 31b - t_x18_table3, 32b - t_x18_table3, 33b - t_x18_table3, 34b - t_x18_table3\n"
        ".text\n"

        /* br x18 with no table: the trap. */
        ".globl t_x18_jump\n.type t_x18_jump, %function\n"
        "t_x18_jump:\n"
        "  adr x18, 1f\n  add x18, x18, x0, lsl #3\n  br x18\n"
        "1: mov x0, #7\n  ret\n"
        "  mov x0, #8\n  ret\n"
        ".size t_x18_jump, .-t_x18_jump\n"

        ".globl t_x18_call\n.type t_x18_call, %function\n"
        "t_x18_call:\n"
        "  stp x29, x30, [sp, #-16]!\n  mov x29, sp\n"
        "  mov x18, x0\n  mov x0, x1\n  blr x18\n"
        "  ldp x29, x30, [sp], #16\n  ret\n"
        ".size t_x18_call, .-t_x18_call\n"

        ".globl t_x18_tail\n.type t_x18_tail, %function\n"
        "t_x18_tail:\n"
        "  mov x18, x0\n  mov x0, x1\n  ret x18\n"
        ".size t_x18_tail, .-t_x18_tail\n"

        ".globl t_x18_twice\n.type t_x18_twice, %function\n"
        "t_x18_twice:\n"
        "  add x0, x0, x0\n  ret\n"
        ".size t_x18_twice, .-t_x18_twice\n"

        ".globl t_x18_middle\n.type t_x18_middle, %function\n"
        "t_x18_middle:\n"
        "  mov x18, #100\n  cbz x0, 1f\n  add x18, x18, #10\n"
        "1: add x18, x18, #1\n  mov x0, x18\n  ret\n"
        ".size t_x18_middle, .-t_x18_middle\n"

        ".globl t_x18_atomic_add\n.type t_x18_atomic_add, %function\n"
        "t_x18_atomic_add:\n"
        "  mov x9, x1\n"
        "1: ldaxr x18, [x0]\n  add x18, x18, #1\n  stlxr w10, x18, [x0]\n  cbnz w10, 1b\n"
        "  subs x9, x9, #1\n  b.ne 1b\n"
        "  ret\n"
        ".size t_x18_atomic_add, .-t_x18_atomic_add\n"

        ".globl t_x18_cas\n.type t_x18_cas, %function\n"
        "t_x18_cas:\n"
        "1: ldaxr x18, [x0]\n  cmp x18, x1\n  b.ne 2f\n  stlxr w9, x2, [x0]\n  cbnz w9, 1b\n"
        "  mov x0, #1\n  ret\n"
        "2: clrex\n  mov x0, x18\n  ret\n"
        ".size t_x18_cas, .-t_x18_cas\n"

        ".globl t_x18_spin\n.type t_x18_spin, %function\n"
        "t_x18_spin:\n"
        "  mov x18, #0\n  mov x9, x0\n"
        "1: add x18, x18, #3\n  eor x18, x18, x9\n  subs x9, x9, #1\n  b.ne 1b\n"
        "  mov x0, x18\n  ret\n"
        ".size t_x18_spin, .-t_x18_spin\n"

        ".globl t_x18_walk\n.type t_x18_walk, %function\n"
        "t_x18_walk:\n"
        "  mov x9, #0\n"
        "1: mov x18, x0\n  mov x10, x1\n"
        "2: ldr w11, [x18]\n  ldr w12, [x18, #8]\n  add x9, x9, x11\n  eor x9, x9, x12, lsl #1\n  add x18, x18, #0x38\n"
        "  subs x10, x10, #1\n  b.ne 2b\n"
        "  subs x2, x2, #1\n  b.ne 1b\n"
        "  mov x0, x9\n  ret\n"
        ".size t_x18_walk, .-t_x18_walk\n"

        ".globl t_x18_sigmask\n.type t_x18_sigmask, %function\n"
        "t_x18_sigmask:\n"
        "  mov x18, x2\n  mov x2, #0\n  mov x3, #8\n  mov x8, #135\n  svc #0\n"
        "  mov x0, x18\n  ret\n"
        ".size t_x18_sigmask, .-t_x18_sigmask\n"

        ".globl t_x18_set\n.type t_x18_set, %function\n"
        "t_x18_set:\n"
        "  mov x18, x0\n  ret\n"
        ".size t_x18_set, .-t_x18_set\n");

long t_x18_sigmask(long how, const t_word *set, long mark);
void t_x18_set(long v);
int pthread_kill(pthread_t, int);
pthread_t pthread_self(void);
/* bionic's LP64 struct sigaction: the flags first. */
typedef struct {
    int flags;
    void (*handler)(int);
    t_word mask;
    void (*restorer)(void);
} t_sigaction64;
int sigaction(int, const t_sigaction64 *, t_sigaction64 *);
int sigprocmask(int, const t_word *, t_word *);
void *memset(void *, int, size_t);

static volatile long g_x18_handled;

static void on_usr2(int sig)
{
    (void)sig;
    g_x18_handled++;
    t_x18_set(0xBAD);
}

/*
 * Signal 12 held back, sent to this thread, then let through by rt_sigprocmask by svc with x18 = 0x600D: its handler runs
 * inside the call and writes x18 itself. 0, or the step that failed (5: x18 after the call was not 0x600D).
 */
long t_x18_signal(void)
{
    t_sigaction64 act, old;
    t_word usr2 = (t_word)1 << 11, was = 0;
    long r = 0, x18;
    memset(&act, 0, sizeof(act));
    act.handler = on_usr2;
    if (sigaction(12, &act, &old)) return 1;
    if (sigprocmask(0 /* SIG_BLOCK */, &usr2, &was)) return 2;
    g_x18_handled = 0;
    if (pthread_kill(pthread_self(), 12)) r = 3;
    else if (g_x18_handled) r = 4;
    else if ((x18 = t_x18_sigmask(1 /* SIG_UNBLOCK */, &usr2, 0x600D)) != 0x600D) r = 5;
    else if (g_x18_handled != 1) r = 6;
    sigprocmask(2 /* SIG_SETMASK */, &was, 0);
    sigaction(12, &old, 0);
    return r;
}
