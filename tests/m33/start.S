/* pico-pxa tests: reset and faults on Cortex-M33. SPDX-License-Identifier: MIT */
    .syntax unified
    .cpu cortex-m33
    .fpu fpv5-sp-d16
    .thumb
    .section .vectors, "a"
    .word   __stack_top
    .word   reset
    .word   dead            /* NMI */
    .word   fault           /* HardFault */
    .word   fault           /* MemManage */
    .word   fault           /* BusFault */
    .word   fault           /* UsageFault */
    .rept   7
    .word   dead
    .endr
    .word   ce_isr_pendsv
    .word   ce_isr_systick
    .rept   4
    .word   dead
    .endr
    .word   isr_sound       /* CMSDK timer 1 */
    .rept   28
    .word   dead
    .endr
    .word   isr_wire        /* UART 0 has a byte */
    .rept   14
    .word   dead
    .endr
    .weak   ce_isr_pendsv, ce_isr_systick, isr_sound, isr_wire    /* xlat.elf has no threads */
    .text
    .thumb_func
    .global reset
reset:
    ldr     r0, =0xe000ed88     /* the FPU on */
    ldr     r1, [r0]
    orr     r1, r1, #0xf00000
    str     r1, [r0]
    dsb
    isb
    ldr     r0, =__bss_start
    ldr     r1, =__bss_end
    movs    r2, #0
1:  cmp     r0, r1
    bhs     2f
    str     r2, [r0], #4
    b       1b
2:  bl      main
    b       dead
    .thumb_func
dead:
    b       dead
    /* the same as the firmware's handler: src/fault.S */
    .thumb_func
fault:
    tst     lr, #4
    ite     eq
    mrseq   r0, msp
    mrsne   r0, psp
    mov     r2, lr
    push    {r3, r4-r11, lr}
    add     r1, sp, #4
    bl      fault_c
    pop     {r3, r4-r11, pc}
    .global semihost
    .thumb_func
semihost:
    bkpt    0xab
    bx      lr
