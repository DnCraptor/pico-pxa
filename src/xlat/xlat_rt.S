/*
 * pico-pxa: the translator's runtime: entry, dispatcher, exits, traps.
 * SPDX-License-Identifier: MIT
 *
 * r12 is the scratch register everywhere here, s18 guest r12, s20/s21 the dispatcher's.
 * In guest code every other register and the flags are the guest's.
 */
    .syntax unified
    .cpu cortex-m33
    .fpu fpv5-sp-d16
    .thumb

#ifndef XLAT_ASM_SECTION
#define XLAT_ASM_SECTION .text.xlat_rt
#endif
#define L1_BITS   10
#define RET_MAGIC 0xffff0ff0

    .section XLAT_ASM_SECTION, "ax", %progbits

    .macro func name
    .balign 4
    .global \name
    .type \name, %function
    .thumb_func
\name:
    .endm

/* r12: the guest address to go to. 13 instructions on a hit, the flags untouched. */
func xlat_dispatch
    vmov    s20, r0
    vmov    s21, r1
    vmov    r1, s17
    ubfx    r0, r12, #2, #L1_BITS
    add.w   r1, r1, r0, lsl #3
    ldrd    r0, r1, [r1]
    sub.w   r0, r0, r12
    cbnz    r0, 1f
    mov     r12, r1
    vmov    r0, s20
    vmov    r1, s21
    bx      r12
1:  vmov    r0, s20
    vmov    r1, s21
    /* fall through */

/* Calls a C function with r0 = r12 on the main stack, goes where it says. */
    .macro go_where_c_says fn
    push    {r0-r5, r12, lr}
    mrs     r4, apsr
    mrs     r5, control
    mov     r0, r12
    bic     r1, r5, #2
    msr     control, r1
    isb
    bl      \fn
    msr     control, r5
    isb
    str     r0, [sp, #24]
    msr     apsr_nzcvqg, r4
    pop     {r0-r5, r12, lr}
    bx      r12
    .endm
    go_where_c_says xlat_miss_c

/* From an exit not linked yet: r12 = its exit_t. */
func xlat_link
    go_where_c_says xlat_link_c

/* An API function: r12 = its address, lr = the guest's return address. The only host
 * return address is this one, and it is not in the arena. */
func xlat_native
    vmov    s22, lr
    blx     r12
    ldr.w   r12, =xlat_yield
    ldr.w   r12, [r12]
    cmp.w   r12, #0
    bne     1f
func xlat_native_done               /* longjmp() comes here too */
2:  vmov    r12, s22
    b.w     xlat_dispatch
1:  push    {r0, r1}                /* another thread's turn */
    blx     r12
    pop     {r0, r1}
    b       2b

/* r12 -> { guest pc, instruction } */
func xlat_trap
    sub     sp, #72
    stmia.w sp, {r0-r11}
    vmov    r0, s18
    add     r1, sp, #72
    ldrd    r3, r4, [r12]
    add.w   r12, sp, #48
    mov     r2, lr
    stmia.w r12, {r0-r3}            /* r12, sp, lr, pc */
    mrs     r0, apsr
    str     r0, [sp, #64]
    mov     r0, sp
    mov     r1, r4
    mrs     r5, control
    bic     r2, r5, #2
    msr     control, r2
    isb
    bl      xlat_trap_c
    msr     control, r5
    isb
    ldr     r0, [sp, #48]
    vmov    s18, r0
    ldr     r0, [sp, #64]
    msr     apsr_nzcvqg, r0
    ldr.w   lr, [sp, #56]
    ldr.w   r12, [sp, #60]
    ldmia.w sp, {r0-r11}
    ldr.w   sp, [sp, #52]           /* one instruction: nothing below sp is needed after it */
    b.w     xlat_dispatch

/* uint64_t xlat_call(a0, a1, a2, a3, fn) */
func xlat_call
    push    {r3-r11, lr}
    vpush   {s16-s23}
    ldr.w   r12, =xlat_ctx_regs
    vldmia  r12, {s16-s17}
    ldr.w   r12, [sp, #72]
    ldr.w   lr, =RET_MAGIC
    b.w     xlat_dispatch

/* The guest returned to RET_MAGIC. */
func xlat_leave
    vpop    {s16-s23}
    pop     {r2, r4-r11, pc}

/* uint64_t xlat_run(fn, sp, args) */
func xlat_run
    push    {r4-r11, lr}
    sub     sp, #4
    vpush   {s16-s31}
    ldr.w   r12, =xlat_main_sp
    str     sp, [r12]
    bic     r1, r1, #7
    msr     psp, r1
    mrs     r3, control
    orr     r3, r3, #2
    msr     control, r3
    isb
    push    {r0, r1}                /* fn for xlat_call, and a word to keep sp a multiple of 8 */
    ldmia   r2, {r0-r3}
    bl      xlat_call
/* void xlat_exit(code): from the thread's stack or, out of the translator, from the main one */
func xlat_exit
    mrs     r3, control
    bic     r3, r3, #2
    msr     control, r3
    isb
    ldr.w   r3, =xlat_main_sp
    ldr.w   sp, [r3]
    vpop    {s16-s31}
    add     sp, #4
    pop     {r4-r11, pc}
    .global xlat_rt_end
xlat_rt_end:

    .ltorg

    .section .rodata.xlat_ctx, "a", %progbits
    .balign 4
xlat_ctx_regs:                      /* s16, s17 */
    .word   xlat_stats
    .word   xlat_l1

    .bss
    .balign 4
xlat_main_sp:                       /* where xlat_run left the main stack */
    .space  4
