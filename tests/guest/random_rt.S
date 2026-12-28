/* pico-pxa: enters and leaves a random case. SPDX-License-Identifier: MIT */
    .syntax unified
    .arch armv5te
    .arm
    .text
    .global run_case, case_end
run_case:
    stmfd   sp!, {r4-r11, lr}
    ldr     r1, =keep
    str     sp, [r1]
#ifdef OWN_STACK
    ldr     sp, =stack_top      /* the same address in both runs: cases read sp */
#endif
    str     sp, [r1, #4]
    mov     lr, pc
    bx      r0
    b       .
case_end:                       /* everything live: nothing may be lost before it is stored */
    str     r0, [sp, #-4]!
    ldr     r0, =saved
    str     r1, [r0, #4]!
    str     r2, [r0, #4]!
    str     r3, [r0, #4]!
    str     r4, [r0, #4]!
    str     r5, [r0, #4]!
    str     r6, [r0, #4]!
    str     r7, [r0, #4]!
    str     r8, [r0, #4]!
    str     r9, [r0, #4]!
    str     r10, [r0, #4]!
    str     r11, [r0, #4]!
    str     r12, [r0, #4]!
    str     lr, [r0, #4]!
    mrs     r1, cpsr
    and     r1, r1, #0xf8000000
    str     r1, [r0, #4]!
    ldr     r2, [sp], #4
    ldr     r3, =saved
    str     r2, [r3]
    ldr     r1, =keep
    ldr     r3, [r1, #4]
    sub     r2, r3, sp          /* 4: the return address the case keeps there */
    str     r2, [r0, #4]!
    ldr     sp, [r1]
    ldmfd   sp!, {r4-r11, pc}
    .ltorg
    .bss
    .balign 4
keep: .space 8
    .balign 8
    .space 1024
stack_top:
