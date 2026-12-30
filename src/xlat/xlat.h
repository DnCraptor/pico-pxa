/*
 * pico-pxa: ARMv5TE (A32, Thumb) -> Thumb-2 (Cortex-M33) translator.
 * SPDX-License-Identifier: MIT
 *
 * Model (docs/ARCHITECTURE.md, section 3):
 *   guest r0-r11, sp, lr   the same host register, always
 *   guest r12              s18 (moved in and out of the scratch register)
 *   guest NZCVQ            the host's APSR, always live
 *   host r12               the translator's scratch register (T)
 *   s16-s31                the translator's own; compiled C keeps them
 *   guest addresses        host addresses ("identity"), except the window of a
 *                          fixed EXE (0x00010000...), see xlat_set_low(); of code: bit 0 set for Thumb
 */
#ifndef XLAT_H
#define XLAT_H

#include <stdbool.h>
#include <stdint.h>

/* The guest state a trap handler sees and may change. */
typedef struct {
    uint32_t r[16];     /* r15: the address of the trapping instruction, bit 0: Thumb; on return, where to go on */
    uint32_t apsr;      /* NZCVQ in bits 31..27 */
} xlat_regs_t;

typedef struct {
    uint32_t regions;       /* translated since the start */
    uint32_t guest_insns;   /* in them */
    uint32_t host_insns;    /* Thumb-2 instructions made of them, exits not counted */
    uint32_t one_to_one;    /* guest instructions that became exactly one host instruction */
    uint32_t host_bytes;    /* arena bytes, exits and literals included */
    uint32_t exit_bytes;    /* of them the not yet linked exits */
    uint32_t flushes;
    uint32_t links;         /* exits patched into direct branches */
    uint32_t dispatch_miss; /* slow lookups */
    uint32_t low_traps;     /* accesses to the low window emulated by the fault handler */
    uint32_t low_promoted;  /* instructions translated again with an address check */
    uint32_t traps;         /* instructions run by xlat_trap_hook or the small interpreter */
} xlat_stats_t;
extern xlat_stats_t xlat_stats;

/* `arena`: SRAM, 4-byte aligned, within +-16 MB of xlat_rt.S's code. */
void xlat_init(void *arena, uint32_t bytes);
void xlat_flush(void);                      /* FlushInstructionCache, FreeLibrary */

/* Threads (docs/ARCHITECTURE.md, section 4). One may be stopped at any instruction that
 * xlat_can_stop() allows: its whole state is then its registers, s16-s31 and xlat_acc0. Native code
 * is not stopped; if a switch is wanted meanwhile, xlat_yield is called when the API function is
 * done, as another one of the thread. Emptying the arena keeps the regions that stopped threads are
 * in: xlat_stopped_hook writes their host addresses to `pc` and says how many. */
#define XLAT_STOPPED 32
bool xlat_can_stop(uint32_t host_pc);
extern void (*volatile xlat_yield)(void);   /* NULL: nobody waits */
extern uint32_t (*xlat_stopped_hook)(uint32_t pc[XLAT_STOPPED]);
extern int64_t xlat_acc0;                   /* XScale's accumulator, the running thread's */

/* Addresses [lo, hi) hold native code: a guest branch there is an API call. */
void xlat_set_native(uint32_t lo, uint32_t hi);
/* The program's code is in host addresses [lo, hi): a branch to anywhere else is xlat_undefined()'s,
 * with 0 for the instruction. */
void xlat_set_code(uint32_t lo, uint32_t hi);
/* An EXE without relocations is linked at `lo` (0x00010000 for CE) and loaded at
 * `host`; host - lo must be a multiple of 64 KB. hi == lo: no such EXE. */
void xlat_set_low(uint32_t lo, uint32_t hi, uint32_t host);
/* CE programs read the kernel's data page themselves (GetCurrentThreadId, TlsGetValue of the SDK
 * headers): accesses to 0xFFFFC800... go to this block. 0: they are a fault. */
#define XLAT_KDATA      0xffffc800u
#define XLAT_KDATA_SIZE 0x400u
extern uint32_t xlat_kdata;
/* They also branch to 0xF0010000 - 4 * n: a trap in CE, system call n without a DLL. The hook
 * says which native function that is, 0: none. */
#define XLAT_KCALL      0xf0000000u
#define XLAT_KCALL_SIZE 0x10000u
extern uint32_t (*xlat_kernel_hook)(uint32_t guest);
/* Host addresses [lo, hi) never change once the program runs (code, literal pools,
 * the import table): loads from there become constants. false: no more room, they stay loads.
 * All that begins in [lo, hi) is forgotten when a DLL goes; then xlat_flush(). */
#define XLAT_CONST_RANGES 48
void xlat_clear_const(void);
bool xlat_add_const(uint32_t lo, uint32_t hi);
void xlat_remove_const(uint32_t lo, uint32_t hi);

/* Guest pointer -> host pointer (CE's MapPtrToProcess). */
typedef struct { uint32_t lo, size, delta; } xlat_low_t;
extern xlat_low_t xlat_low;
static inline uint32_t xlat_map(uint32_t a) {
    return a - xlat_low.lo < xlat_low.size ? a + xlat_low.delta : a;
}
#define XLAT_PTR(type, a) ((type *)(uintptr_t)xlat_map((uint32_t)(uintptr_t)(a)))

/* Run guest code at `fn` as a C function, on the current stack. Nests: native API code
 * calls window procedures with it. */
uint64_t xlat_call(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t fn);
uint64_t xlat_call5(const uint32_t args[5], uint32_t fn);        /* with a fifth argument, on the stack */
/* The same on a stack of its own (PSP), for a new guest thread. */
uint64_t xlat_run(uint32_t fn, uint32_t sp, const uint32_t args[4]);
/* From an API function on such a stack or from xlat_undefined(), however deep: that xlat_run() returns this. */
void __attribute__((noreturn)) xlat_exit(uint32_t code);
/* The program goes on with these registers; r15 as in a trap. From a thread's stack: `r` lies on it,
 * and what is below may be lost. */
void __attribute__((noreturn)) xlat_resume(const xlat_regs_t *r);
/* fn(arg), which must not return, on the program's stack below `sp`: from wherever C is running. */
void __attribute__((noreturn)) xlat_to_native(void (*fn)(void *), void *arg, uint32_t sp);

/* Exceptions (src/ce/seh.c) have to find who called whom, back through native code. What an API function
 * was called with is in s22-s31 as long as it runs: lr, sp, r4-r11. An xlat_call() saves s16-s31, and
 * the guest function it calls gets XLAT_RETURN as the address to return to; sp is at the 16 saved
 * registers then. A new thread has 0 for lr, xlat_call_marked() 1, and `mark` for sp; the
 * function that it calls finds `frame` in r11, a Thumb one in r7, too. */
#define XLAT_RETURN 0xffff0ff0u
enum { XLAT_S18 = 2, XLAT_S19, XLAT_LR = 6, XLAT_SP, XLAT_R4 };     /* in the 16 */
uint64_t xlat_call_marked(const uint32_t args[4], uint32_t fn, uint32_t frame, const void *mark);
/* The native functions for which nobody will ask that: they touch no memory and call nobody. A call
 * takes less time. */
extern bool (*xlat_plain_hook)(uint32_t fn);

/* SWI, BKPT and what the translator does not know; those of Thumb code as the A32 instruction that does
 * the same, 0xffff0000 | it if there is none. false: undefined instruction. */
extern bool (*xlat_trap_hook)(xlat_regs_t *r, uint32_t insn);
/* An instruction nobody handles, or a jump to where no code is: insn is 0, r15 is the address. `r` lies on
 * the program's stack. If r is NULL the translator itself is at its end. Must not return. */
void xlat_undefined(const xlat_regs_t *r, uint32_t insn);

/* From the MemManage / BusFault handler: `frame` is the stacked r0-r3, r12, lr, pc, xpsr,
 * `r4_11` the saved r4-r11 (changed in place). true: emulated, return from the fault. */
bool xlat_low_fault(uint32_t *frame, uint32_t *r4_11, uint32_t exc_return);

#ifdef XLAT_SWEEP                       /* tests only */
uint32_t xlat_sweep(uint32_t g, const uint32_t **gpc);
void xlat_sweep_trap(uint32_t insn);
#endif

/* The guest address of a host address in the arena, bit 0: Thumb; 0 if there is none. */
uint32_t xlat_guest_pc(uint32_t host_pc);
/* A fault in translated code. r: the host's r0-r14 as they were and its pc; s: s16-s31. r becomes the
 * guest's, r15 as in xlat_guest_pc(). false: it was in the runtime. */
bool xlat_guest_regs(uint32_t r[16], const uint32_t s[16]);
/* A fault while a trapped instruction was being run, on the main stack: the guest's registers before it,
 * on the program's stack. NULL: none is. */
extern xlat_regs_t *volatile xlat_trapped;
/* For a fault: is this translated code or the runtime's, with the program's registers? */
bool xlat_ours(uint32_t host_pc);
extern uint32_t xlat_at;                /* the guest address that the translator or the interpreter saw last */

#endif
