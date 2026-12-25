@ The shell's calls into the core (MGCore.h).
@
@ The core is compiled to Android's calling convention (docs/IOS-ABI.md), which
@ takes it that sp is a multiple of 8 at every call; the shell is iOS code,
@ which keeps it to 4. So every call from the shell into the core goes through
@ here: the stack is aligned, the arguments are put where both conventions put
@ 32-bit words, and the core's function is called -- with Android's floating
@ point: no flushing of denormal numbers to zero, NaNs as they are (FPSCR's FZ
@ and DN, both on in an iOS thread: mg_ios_asm.S, mg_call_aligned), the
@ caller's FPSCR put back after.

    .syntax unified
    .text
    .thumb

@ uint64_t mg_aligned_callv(void *fn, const uint32_t *args, uint32_t n)
@
@ fn(args[0], ..., args[n - 1]): the first four in r0-r3, the rest on a stack
@ aligned to 8. `args` has at least four words, whatever n is.
    .globl _mg_aligned_callv
    .p2align 2
    .thumb_func _mg_aligned_callv
_mg_aligned_callv:
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #12
    push.w  {r8, r10, r11}
    vmrs    r11, fpscr
    bic     r12, r11, #0x03000000
    vmsr    fpscr, r12
    mov     r4, sp
    mov     r5, r0
    mov     r6, r1
    mov     r8, r2
    subs    r3, r8, #4
    it      lt
    movlt   r3, #0
    lsls    r3, r3, #2
    sub     r12, sp, r3
    bic     r12, r12, #7
    mov     sp, r12
    movs    r10, #4
Lcopy:
    cmp     r10, r8
    bge     Lcall
    ldr     r3, [r6, r10, lsl #2]
    sub     r12, r10, #4
    str     r3, [sp, r12, lsl #2]
    add     r10, r10, #1
    b       Lcopy
Lcall:
    ldr     r0, [r6]
    ldr     r1, [r6, #4]
    ldr     r2, [r6, #8]
    ldr     r3, [r6, #12]
    blx     r5
    mov     sp, r4
    vmsr    fpscr, r11
    pop.w   {r8, r10, r11}
    pop     {r4, r5, r6, r7, pc}
