/*
 * pico-pxa: Windows CE's API as native code: what its parts share.
 * SPDX-License-Identifier: MIT
 *
 * An API function is an ordinary C function called with the guest's registers and stack, as
 * Microsoft's ARM calling convention and the AAPCS agree on 32-bit arguments (r0-r3, then the
 * stack). Four things differ:
 *   - A pointer may be a fixed EXE's low address: G(type, p) first, for pointers inside structures
 *     too (CE's own MapPtrToProcess). A forgotten one still works, by a slow fault.
 *   - A 64-bit argument takes the next two registers or slots, even or odd: declare two words.
 *   - The program's "..." is read as raw words.
 *   - The stack is a multiple of 4, not of 8: no va_arg() of 64-bit types (printf's %f, %lld)
 *     and no aligned(8) locals below an API function, except through aligned() in coredll.c.
 * Guest functions (window procedures, qsort's compare) are called with xlat_call().
 * No other thread runs during an API function, unless it waits or calls the program: thread.c.
 */
#ifndef CE_H
#define CE_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pe.h"
#include "xlat.h"

typedef uint16_t WCHAR;
#define G(type, p) XLAT_PTR(type, p)

/* ---- coredll_tab.c ---- */

/* What a program's import of any DLL gets: our function, else a stub that says what is missing. */
uint32_t ce_import(const char *dll, uint32_t ordinal, const char *name);
extern uint32_t ce_missing_imports;             /* since the start */
void ce_missing_init(void);
/* The same for a system call made directly: xlat_kernel_hook */
uint32_t ce_kernel_call(uint32_t guest);

/* ---- coredll.c ---- */

/* The program about to run. cmdline: UTF-16, without the EXE's name, as CE has it */
void ce_process_init(const ce_module_t *exe, const WCHAR *path, const WCHAR *cmdline);
/* Runs it on the stack [lo, hi) and returns its exit code. */
uint32_t ce_process_run(uint32_t stack_lo, uint32_t stack_hi, const WCHAR *cmdline, uint32_t show);

/* ---- thread.c ---- */

typedef struct {
    uint32_t tls[64];                           /* TLS_MINIMUM_AVAILABLE */
    uint32_t error;                             /* GetLastError */
} ce_thread_data_t;
extern ce_thread_data_t *ce_data;               /* the running thread's (coredll.c) */
#define ce_last_error ce_data->error
void ce_thread_kdata(ce_thread_data_t *data, uint32_t handle);  /* shows them to the program: coredll.c */

extern uint32_t ce_exe_stack;                   /* what the EXE's header asks for each thread */
uint32_t ce_stack_size(uint32_t asked);         /* what it gets */
void ce_threads_init(uint32_t *process);        /* the process's handle */
/* The program's first thread runs `entry`; returns when the program ends. */
uint32_t ce_threads_run(uint32_t entry, uint32_t stack_lo, uint32_t stack_hi, const uint32_t args[4]);
/* All TLS slots `slot` are 0 from now on. */
void ce_threads_clear_slot(uint32_t slot);
void ce_isr_pendsv(void);                       /* for the vector table */
void ce_isr_systick(void);

/* ---- */

/* printf for both character sizes; `args`: the raw words after the format */
int ce_format(void *to, uint32_t cap, bool to_wide, const void *fmt, bool fmt_wide, const uint32_t *args);

/* ---- block.c ---- */

void ce_copy(void *to, const void *from, uint32_t n);   /* memmove and memset, faster with large blocks in PSRAM */
void ce_fill(void *to, uint32_t c, uint32_t n);

/* ---- the platform: firmware or test harness ---- */

void *plat_alloc(uint32_t bytes, uint32_t align);       /* PSRAM; NULL when it is full */
void plat_free(void *p);
uint32_t plat_size(const void *p);
void plat_debug(const char *utf8);                      /* the debug port */
uint32_t plat_ticks(void);                              /* milliseconds */
uint32_t plat_tick_clocks(void);                        /* the processor's clocks in one */

#endif
