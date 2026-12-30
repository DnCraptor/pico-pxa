/*
 * pico-pxa: functions with __try as Microsoft's compiler for ARM makes them, for seh.c: their prologs,
 * the table .pdata, the parts that are a filter and a __finally. gcc has none of that.
 * SPDX-License-Identifier: MIT
 */
    .syntax unified
    .arch armv5te
    .text
    .balign 4

    .macro func name, scopes=0
    .ifnc \scopes,0
    .word _C_specific_handler, \scopes          /* its handler and what that has to know are in front of it */
    .endif
    .global \name
    .type \name, %function
\name:
    .endm
    .macro ends name, prolog, scopes=0, width=4
    .ifnc \scopes,0
    .set handler_, 1 << 31
    .else
    .set handler_, 0
    .endif
    .section .pdata, "a"
    .word \name, handler_ | (\width / 4) << 30 | ((9b - 8b) / \width) << 8 | \prolog
    .text
    .endm

/* The registers that a function has to find again behind its __except; the stack pointer, too */
    .macro marks
    mov     r4, #0x44
    mov     r5, #0x55
    mov     r6, #0x66
    mov     r7, #0x77
    mov     r8, #0x88
    mov     r9, #0x99
    mov     r10, #0xaa
    .endm
    .macro check size                           /* r0 stays the exception's code, if all is right */
    cmp     r4, #0x44
    cmpeq   r5, #0x55
    cmpeq   r6, #0x66
    cmpeq   r7, #0x77
    cmpeq   r8, #0x88
    cmpeq   r9, #0x99
    cmpeq   r10, #0xaa
    ldr     r1, =\size
    add     r1, sp, r1
    cmpeq   r1, fp
    ldrne   r0, =0xbad
    .endm

/* int except_(int (*body)(int), int arg, int (*filter)(pointers *, int id), int id):
 * __try { return body(arg); } __except (filter(..., id)) { return its code; }
 * fp is 16 below the function's frame: there are r0-r3. */
    .macro try name, size
8:  mov     ip, sp
    push    {r0-r3}
    push    {r4-r10, fp, ip, lr}
    add     fp, sp, #40
    .if \size == 24
    sub     sp, sp, #\size
    .else
    .if \size == 5000
    ldr     ip, =\size
    sub     sp, sp, ip
    .else
    ldr     ip, =-\size
    add     sp, sp, ip
    .endif
    .endif
1:  marks
    mov     r0, r1
    ldr     r3, [fp]
\name\()_begin:
    blx     r3
\name\()_end:
    b       2f
\name\()_target:
    check   \size + 40
2:  sub     sp, fp, #40
    ldm     sp, {r4-r10, fp, sp, pc}
    .ltorg
9:
    .endm
    .macro filter name
\name\()_filter:
8:  str     lr, [sp, #-4]!
    sub     fp, fp, #16
    sub     sp, sp, #4
    ldr     ip, [fp, #8]
    ldr     r2, [fp, #12]
    add     r3, fp, #16
    cmp     r1, r3                              /* the frame is in both of them */
    mov     r1, r2
    ldrne   r1, =0xbad
    blx     ip
    add     sp, sp, #4
    ldmfd   sp!, {pc}
    .ltorg
9:  ends \name\()_filter, 3
    .endm

    func except_, except_scopes
    try except_, 24
    ends except_, 5, except_scopes
    filter except_
except_scopes:
    .word 1, except__begin, except__end, except__filter, except__target

    func except_large, large_scopes             /* its locals take more than a constant in SUB can say */
    try except_large, 5000
    ends except_large, 6, large_scopes
    filter except_large
large_scopes:
    .word 1, except_large_begin, except_large_end, except_large_filter, except_large_target

    func except_added, added_scopes             /* or so */
    try except_added, 6000
    ends except_added, 6, added_scopes
    filter except_added
added_scopes:
    .word 1, except_added_begin, except_added_end, except_added_filter, except_added_target

    func except_all, all_scopes                 /* __except (EXCEPTION_EXECUTE_HANDLER): it has no filter */
    try except_all, 24
    ends except_all, 5, all_scopes
all_scopes:
    .word 1, except_all_begin, except_all_end, 1, except_all_target

/* int finally_(body, arg, void (*last)(int abnormal, int id), int id): __try { return body(arg); } __finally { last(...); } */
    func finally_, finally_scopes
8:  mov     ip, sp
    push    {r0-r3}
    push    {r4, r5, fp, ip, lr}
    sub     fp, ip, #16
    sub     sp, sp, #8
    mov     r4, #1
    mov     r5, #2
    mov     r0, r1
    ldr     r3, [fp]
finally_begin:
    blx     r3
finally_end:
    mov     r4, r0
    mov     r0, #0
    bl      finally_last_here
    mov     r0, r4
    sub     sp, fp, #20
    ldm     sp, {r4, r5, fp, sp, pc}
9:  ends finally_, 5, finally_scopes
finally_last:
8:  sub     fp, fp, #16                         /* only if the system calls it */
finally_last_here:
    str     lr, [sp, #-4]!
    sub     sp, sp, #4
    ldr     ip, [fp, #8]
    ldr     r1, [fp, #12]
    blx     ip
    add     sp, sp, #4
    ldmfd   sp!, {pc}
9:  ends finally_last, 3
finally_scopes:
    .word 1, finally_begin, finally_end, finally_last, 0

/* int both(body, arg, filter, id, last): __try { __try { return body(arg); } __finally { last(..., id); } } __except (filter(..., id)) { }
 * and inside: __try { __try { body(arg) } __except (filter) { } id += 1; } __finally { last(...) } return the code */
    .macro nested name
8:  mov     ip, sp
    push    {r0-r3}
    push    {r4-r10, fp, ip, lr}
    add     fp, sp, #40
    sub     sp, sp, #24
    marks
    mov     r0, r1
    ldr     r3, [fp]
\name\()_begin:
    blx     r3
    .endm
    .macro last name
\name\()_last:
8:  sub     fp, fp, #16
\name\()_last_here:
    str     lr, [sp, #-4]!
    sub     sp, sp, #4
    ldr     ip, [fp, #16]
    ldr     r1, [fp, #12]
    blx     ip
    add     sp, sp, #4
    ldmfd   sp!, {pc}
9:  ends \name\()_last, 3
    .endm

    func both, both_scopes
    nested both
both_inner:
    mov     r4, r0
    mov     r0, #0
    bl      both_last_here
    mov     r0, r4
both_end:
    b       2f
both_target:
    check   64
2:  sub     sp, fp, #40
    ldm     sp, {r4-r10, fp, sp, pc}
    .ltorg
9:  ends both, 5, both_scopes
    last both
    filter both
both_scopes:
    .word 2, both_begin, both_inner, both_last, 0, both_begin, both_end, both_filter, both_target

    func inside, inside_scopes
    nested inside
inside_inner:
    b       1f
inside_target:
    check   64
1:  mov     r4, r0
inside_end:
    mov     r0, #0
    bl      inside_last_here
    mov     r0, r4
    sub     sp, fp, #40
    ldm     sp, {r4-r10, fp, sp, pc}
    .ltorg
9:  ends inside, 5, inside_scopes
    last inside
    filter inside
inside_scopes:
    .word 2, inside_begin, inside_inner, inside_filter, inside_target, inside_begin, inside_end, inside_last, 0

/* Functions between the one that goes wrong and the one that cares: int NAME(int (*body)(int), int arg) */
    .macro spoil
    mvn     r4, #0
    mov     r5, r4
    mov     r6, r4
    mov     r7, r4
    .endm
    func through_push
8:  push    {r4-r9, lr}
    sub     sp, sp, #20
    spoil
    mov     r8, r4
    mov     r9, r4
    mov     r2, r0
    mov     r0, r1
    blx     r2
    add     sp, sp, #20
    ldmfd   sp!, {r4-r9, pc}
9:  ends through_push, 2
    func through_lr
8:  str     lr, [sp, #-4]!
    mov     r2, r0
    mov     r0, r1
    blx     r2
    ldmfd   sp!, {pc}
9:  ends through_lr, 1
    func through_alloca                         /* it moves its stack pointer later, and has a frame for that */
8:  mov     ip, sp
    push    {r4-r7, r10, fp, ip, lr}
    mov     fp, ip
    spoil
    mov     r10, r4
    sub     sp, sp, #512
    mov     r2, r0
    mov     r0, r1
    blx     r2
    sub     sp, fp, #32
    ldm     sp, {r4-r7, r10, fp, sp, pc}
9:  ends through_alloca, 3
    func through_unlisted                       /* an assembler function that .pdata does not know */
8:  push    {r4-r6, fp, ip, lr}
    mov     fp, sp
    and     r4, r1, #3
    sub     sp, sp, r4, lsl #3
    mvn     r4, #0
    mov     r2, r0
    mov     r0, r1
    blx     r2
    mov     sp, fp
    ldmfd   sp!, {r4-r6, fp, ip, pc}
9:

/* What goes wrong: int NAME(int arg). Leaves: no entry, nothing on the stack */
    func reads
    ldr     r0, [r0]
    bx      lr
    func writes
    str     r0, [r0]
    bx      lr
    func swaps                                  /* the translator leaves that to the interpreter */
    mov     r1, #1
    mov     r2, r0
    swp     r0, r1, [r2]
    bx      lr
    func undefined
    .word   0xe7f000f0
    bx      lr
    func breaks                                 /* DebugBreak(): it goes on */
    .word   0xe6000010
    bx      lr
    func reads_r1                               /* a filter puts r1 right, and it goes on */
    mov     r1, r0
    ldr     r0, [r1]
    bx      lr
    func fails_at_once                          /* before the prolog is through */
8:  mov     ip, sp
    push    {r0-r3}
    ldr     r3, [r0]
    push    {r4-r7, fp, ip, lr}
    add     fp, sp, #28
    ldm     sp, {r4-r7, fp, sp, pc}
9:  ends fails_at_once, 5
    func jumps
    bx      r0
    func raises                                 /* RaiseException(arg, 0, 3, {arg + 1, 2, 3}): it may go on, with 77 */
8:  push    {r0-r2, lr}
    add     r1, r0, #1
    mov     r2, #2
    mov     r3, #3
    stm     sp, {r1-r3}
    mov     r3, sp
    mov     r2, #3
    mov     r1, #0
    bl      RaiseException
    mov     r0, #77
    add     sp, sp, #12
    ldmfd   sp!, {pc}
9:  ends raises, 1
    func divides                                /* 100 / arg */
8:  str     lr, [sp, #-4]!
    mov     r1, #100
    bl      __rt_sdiv
    ldmfd   sp!, {pc}
9:  ends divides, 1
    func divides_long
8:  push    {r4, lr}
    mov     r2, r0
    mov     r3, #0
    mov     r0, #100
    mov     r1, #0
    bl      __ll_div
    ldmfd   sp!, {r4, pc}
9:  ends divides_long, 1
    func copies                                 /* native code reads there */
8:  push    {r4, lr}
    sub     sp, sp, #64
    mov     r1, r0
    mov     r0, sp
    mov     r2, #64
    bl      memcpy
    add     sp, sp, #64
    ldmfd   sp!, {r4, pc}
9:  ends copies, 2
    func sorts                                  /* native code calls a function: qsort(three, 3, 4, arg) */
8:  push    {r4-r7, lr}
    sub     sp, sp, #12
    mov     r3, r0
    ldr     r0, =three
    mov     r1, #3
    mov     r2, #4
    spoil
    bl      qsort
    mov     r0, #5
    add     sp, sp, #12
    ldmfd   sp!, {r4-r7, pc}
    .ltorg
9:  ends sorts, 2
    func compares                               /* that function: it raises 0x500 */
8:  push    {r4-r8, lr}
    spoil
    mov     r8, r4
    mov     r0, #0x500
    bl      raises
    ldmfd   sp!, {r4-r8, pc}
9:  ends compares, 1

    func only_once                              /* a filter that raises 0x500, but for that one says no */
    ldr     r2, [r0]
    ldr     r2, [r2]
    cmp     r2, #0x500
    bne     compares
    mov     r0, #0
    bx      lr

/* int NAME(int arg) { return fn(body, arg, filter, id, last); } */
    .macro with name, fn, body, filter=0, id=0, last=0
    func \name
8:  str     lr, [sp, #-4]!
    sub     sp, sp, #4
    mov     r1, r0
    ldr     r0, =\last
    str     r0, [sp]
    ldr     r0, =\body
    ldr     r2, =\filter
    mov     r3, #\id
    ldr     ip, =\fn
    blx     ip
    add     sp, sp, #4
    ldmfd   sp!, {pc}
    .ltorg
9:  ends \name, 2
    .endm
    with    pushed, through_push, reads
    with    alone, through_lr, reads
    with    moved, through_alloca, reads
    with    unlisted, through_unlisted, writes
    with    deep4, through_push, moved
    with    deep3, through_unlisted, deep4
    with    deep2, through_alloca, deep3
    with    deep1, through_lr, deep2
    with    thumb1, thumb_through, reads
    with    thumb2, through_push, thumb1
    with    thumb3, thumb_through, thumb2
    with    thumb4, thumb_through, thumb_reads
    with    refused, except_, raises, no, 1
    with    ended, finally_, raises, done, 1
    with    ended2, finally_, ended, done, 2
    with    ended3, finally_, refused, done, 3
    with    ended4, finally_, sorts, done, 4
    with    filter_raises, except_, raises, only_once, 7
    with    end_raises, finally_, raises, compares, 8
    with    normal_end_raises, finally_, fine, compares, 8
    with    level2, both, raises, no, 2, done
    with    only, except_, raises, only_500, 9
    with    caught, except_all, compares

/* ---- Thumb code. r7 is the frame, a prolog's length need not be there ---- */

    .thumb
    .balign 4
    .word   _C_specific_handler, thumb_scopes
    .global thumb_except
    .thumb_func
thumb_except:                                   /* as except_, with no filter */
8:  push    {r0-r3}
    push    {r4-r7, lr}
    sub     sp, #20
    mov     r7, sp
    movs    r4, #0x44
    movs    r5, #0x55
    movs    r3, r0
    movs    r0, r1
thumb_begin:
    blx     r3
thumb_end:
    b       2f
thumb_target:
    cmp     r4, #0x44
    bne     1f
    cmp     r5, #0x55
    bne     1f
    mov     r1, sp
    cmp     r7, r1
    beq     2f
1:  movs    r0, #0xbd
2:  add     sp, #20
    pop     {r4-r7}
    pop     {r3}
    add     sp, #16
    bx      r3
9:  .balign 4
    ends thumb_except + 1, 0, thumb_scopes, 2
    .thumb
    .balign 4
thumb_scopes:
    .word   1, thumb_begin + 1, thumb_end + 1, 1, thumb_target + 1
    .global thumb_through
    .thumb_func
thumb_through:                                  /* saves r8, r9 through low registers */
8:  push    {r4-r7, lr}
    mov     r4, r8
    mov     r5, r9
    push    {r4, r5}
    sub     sp, #8
    movs    r2, r0
    movs    r0, r1
    movs    r4, #1
    mov     r8, r4
    mov     r9, r4
    movs    r6, r4
    movs    r7, r4
    blx     r2
    add     sp, #8
    pop     {r4, r5}
    mov     r8, r4
    mov     r9, r5
    pop     {r4-r7, pc}
9:  .balign 4
    ends thumb_through + 1, 5, 0, 2
    .thumb
    .global thumb_reads
    .thumb_func
thumb_reads:
    ldr     r0, [r0]
    bx      lr
