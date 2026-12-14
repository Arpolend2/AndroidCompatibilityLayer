    .syntax unified
    .text
    .thumb
    .balign 4
    .global thumb_begin, thumb_end
thumb_begin:
    movs r1, #7
    cmp r0, #0
    ite eq
    mrceq p15, 0, r1, c13, c0, 3
    movne r1, #9
    mov r0, r1
    bx lr
thumb_end:

    .arm
    .balign 4
    .global arm_begin, arm_end
arm_begin:
    mrc p15, 0, r0, c13, c0, 3
    bx lr
arm_end:
    .section .note.GNU-stack,"",%progbits
