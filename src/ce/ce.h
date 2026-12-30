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

/* What an import of any DLL gets: our function, else that of the program's own DLL, else a stub that
 * says what is missing. ce_proc: 0 instead of a stub */
uint32_t ce_import(const ce_module_t *m, const char *dll, uint32_t ordinal, const char *name);
uint32_t ce_proc(const char *dll, uint32_t ordinal, const char *name);
extern uint32_t ce_missing_imports;             /* since the start */
void ce_missing_init(void);
void ce_missing_forget(uint32_t of);            /* the module that was at this address: its stubs are free */
/* The same for a system call made directly: xlat_kernel_hook */
uint32_t ce_kernel_call(uint32_t guest);
uint32_t ce_gx_proc(const char *name);          /* gx.c: gx.dll's; 0: it has none */
extern uint32_t ce_font_smooth;                 /* fonts.c: smooth letters: 0 the font's own idea, 1 all, 2 none */
extern bool ce_stylus;                          /* module.c: the program needs gx.dll to start: a game for a Pocket PC, its 240x320 and its stylus.
                                                 * What only looks whether there is one comes from elsewhere, with a pointer of its own (PocketSCUMM) */
enum { CE_ARROW_AUTO, CE_ARROW_SHOWN, CE_ARROW_HIDDEN };
extern uint32_t ce_gapi_arrow;                  /* message.c: the arrow over a program that draws through GAPI; AUTO: if ce_stylus */
/* LoadLibrary and GetProcAddress for the DLLs that are native code; 0: there is none */
uint32_t ce_native_dll(const WCHAR *name);
uint32_t ce_native_proc(uint32_t module, uint32_t ordinal, const char *name);
const char *ce_native_name(uint32_t module);    /* NULL: it is none of them */

/* ---- module.c ---- */

const ce_module_t *ce_module_of(uint32_t h);    /* 0: the program */
uint32_t ce_own_proc(const char *dll, uint32_t ordinal, const char *name);      /* of a DLL of the program's own */
/* For coredll.c: gives the EXE and all the DLLs that it needs their imports */
ce_error_t ce_modules_init(const ce_module_t *exe, const WCHAR *path);
/* For thread.c. In the program's first thread, before its entry; false: a DLL does not want to start */
bool ce_modules_start(void);
bool ce_modules_any(void);
void ce_modules_end(void);                      /* in the last thread */
void ce_modules_thread(bool starts);            /* in that thread, else it ends */
/* "alpha.dll + 12ab": what lies at this address of the program's; false: no module */
bool ce_where(uint32_t address, char *to, uint32_t cap);
bool ce_module_at(uint32_t address);             /* the EXE or a DLL of its own */
const ce_module_t *ce_module_with(uint32_t address);            /* that one, NULL: none */

/* ---- coredll.c ---- */

/* The program about to run, as ce_load() has left it: gets its imports, with its own DLLs from the card.
 * cmdline: UTF-16, without the EXE's name, as CE has it */
ce_error_t ce_process_init(const ce_module_t *exe, const WCHAR *path, const WCHAR *cmdline);
/* Runs it on the stack [lo, hi) and returns its exit code; its files are closed then. */
uint32_t ce_process_run(uint32_t stack_lo, uint32_t stack_hi, uint32_t show);

/* UTF-16 and UTF-8. Both end `to` with a 0 and return the length without it, ~0: it was too long. */
uint32_t ce_to_utf8(char *to, uint32_t cap, const WCHAR *s);
uint32_t ce_to_utf16(WCHAR *to, uint32_t cap, const char *s);
uint32_t ce_wide_length(const WCHAR *s);
int ce_wide_compare(const WCHAR *a, const WCHAR *b, uint32_t n);        /* up to n characters, small and capital ones are equal */
/* printf for both character sizes; `args`: the raw words after the format */
int ce_format(void *to, uint32_t cap, bool to_wide, const void *fmt, bool fmt_wide, const uint32_t *args);
/* The variable arguments as raw words: a variadic function stores r0-r3 next to the stack's. */
static inline const uint32_t *ce_raw(va_list ap) { union { va_list v; const uint32_t *p; } u; u.v = ap; return u.p; }

/* ---- thread.c ---- */

typedef struct {
    uint32_t tls[64];                           /* TLS_MINIMUM_AVAILABLE */
    uint32_t error;                             /* GetLastError */
    void *queue;                                /* message.c's */
} ce_thread_data_t;
extern ce_thread_data_t *ce_data;               /* the running thread's (coredll.c) */
#define ce_last_error ce_data->error
void ce_thread_kdata(ce_thread_data_t *data, uint32_t handle);  /* shows them to the program: coredll.c */

extern uint32_t ce_exe_stack;                   /* what the EXE's header asks for each thread */
uint32_t ce_stack_size(uint32_t asked);         /* what it gets */
void ce_threads_init(uint32_t *process);        /* the process's handle */
/* The program's first thread runs `entry`; returns when the program ends. */
void __attribute__((noreturn)) ce_process_exit(uint32_t code);  /* by the running thread */
uint32_t ce_threads_run(uint32_t entry, uint32_t stack_lo, uint32_t stack_hi, const uint32_t args[4]);
/* Threads for message.c, by handle. ce_wait_or_message: like WaitForMultipleObjects, but
 * ce_thread_wake() and new input (ce_input_waits) end it too: then the result is n. */
uint32_t ce_thread_self(void);
ce_thread_data_t *ce_thread_data(uint32_t thread);              /* NULL: it runs no more */
uint32_t ce_wait_or_message(uint32_t n, uint32_t handles, uint32_t ms);
void ce_thread_wake(uint32_t thread);
/* All TLS slots `slot` are 0 from now on. */
void ce_threads_clear_slot(uint32_t slot);
void ce_isr_pendsv(void);                       /* for the vector table */
void ce_isr_systick(void);
/* From an interrupt or a native function: the program is to stand still, all its threads. As soon as
 * it can, plat_paused() is called, once, on the main stack; the program goes on when that returns.
 * Nothing if no program runs. */
void ce_pause(void);
bool ce_threads_running(void);
void ce_stack_of_thread(uint32_t *lo, uint32_t *hi);

/* ---- seh.c ---- */

typedef struct {
    uint32_t r[16], cfsr, address, guest;       /* guest: near this address of the program's code */
    uint32_t insn;                              /* undefined: this instruction (as xlat_undefined() has it), or 0: no code at `address` */
    bool undefined, caught;                     /* caught: the program itself has seen to it */
} ce_fault_t;
enum { CE_ACCESS_VIOLATION = (int)0xc0000005, CE_ILLEGAL_INSTRUCTION = (int)0xc000001d, CE_DIVISION_BY_ZERO = (int)0xc0000094 };
enum { CE_STACK_FULL = 1 << 20 };              /* in cfsr */
/* From the fault handlers, with the stacked frame: writes down what happened, in `f`, which has to stay.
 * true: the fault is the program's or that of native code it called, and on return from it its
 * handlers are asked; it goes on, or ends with CE_ACCESS_VIOLATION. false: no program runs, or it was in
 * an interrupt: the board has to start again. */
bool ce_fault(uint32_t *frame, const uint32_t *r4_11, uint32_t exc_return, ce_fault_t *f);
/* The same for xlat_undefined(), with its arguments. */
void __attribute__((noreturn)) ce_undefined(const xlat_regs_t *r, uint32_t insn, ce_fault_t *f);
/* RaiseException() for whoever called the API function that is running: only from one that has not
 * used s16-s31, as no function without floating point does. */
void __attribute__((noreturn)) ce_raise(uint32_t code);
void ce_seh_init(void);                         /* a new program */
bool ce_plain(uint32_t fn);                     /* xlat_plain_hook: coredll_tab.c */

/* A handle for something of another part, which `close` gets with the last CloseHandle or when the
 * program ends. 0: no more handles. */
enum { CE_FILE = 16, CE_FIND, CE_MAPPING, CE_SOCKET, CE_INET };
uint32_t ce_handle_new(uint32_t kind, void *data, void (*close)(void *data));
/* Or that of the kind's with this name (guest address, 0: none), if there is one: *old, and `data` is not needed. */
uint32_t ce_handle_named(uint32_t kind, uint32_t name, void *data, void (*close)(void *data), bool *old);
void *ce_handle_data(uint32_t handle, uint32_t kind);           /* NULL and the error: it is none */
void ce_handles_each(uint32_t kind, void (*fn)(void *data));    /* of the program that runs */
void ce_handles_close(void);

/* ---- file.c, stdio.c, registry.c: on FatFs ---- */

/* One program at a time: another one that it starts runs after it, see launch.c */
enum { CE_ARGS = 260 };
typedef struct { WCHAR path[CE_ARGS], args[CE_ARGS]; } ce_start_t;
const WCHAR *ce_starts(const WCHAR *path, const WCHAR *args);   /* this one; its arguments, which stay */
const ce_start_t *ce_next(void);                /* after its end: the next one, NULL: none */

/* cab.c: installs a program from its CAB, while no other runs and all memory is free; it says what it does */
bool ce_install(const WCHAR *name);
bool ce_is_cab(const WCHAR *name);
void ce_nobody_init(void);                      /* coredll.c: files and the registry with no program */

/* A shortcut as what it is for; false: there is nothing at its end */
bool ce_shortcut(const WCHAR *name, ce_start_t *to);

void ce_files_init(const char *folder);         /* the program's \, with a / at the end: "/PXA/" */
void ce_name_of(WCHAR *to, uint32_t cap, const char *path);     /* what the program calls FatFs's `path` */
enum { CE_PATH_BYTES = 3 * 260 + 40 };
bool ce_file_at(const WCHAR *name, char path[CE_PATH_BYTES]);   /* and the other way round, if there is such a file */
bool ce_find_file(const WCHAR *name, WCHAR where[260], char at[CE_PATH_BYTES]);         /* a program or DLL: beside the EXE, in \\Windows, in \\ */
/* While the program stands still the card goes (another has it, or it is taken out), and is back:
 * its open files are closed, and opened again at the same place. One that is gone gives errors. */
void ce_files_away(void);
void ce_files_back(void);
/* For map.c. Another handle of the same file, 0 and the error: none, or its access is not enough. A read
 * and a write anywhere, which leave the file's position alone; zeros up to a new size. */
uint32_t ce_file_share(uint32_t handle, bool write, uint32_t *size, bool *for_mapping);
bool ce_file_move(uint32_t handle, uint32_t from, void *p, uint32_t n, bool write);
bool ce_file_grow(uint32_t handle, uint32_t size);
void ce_maps_end(void);
void ce_stdio_init(void);
void ce_stdio_end(void);
void ce_registry_init(void);
void ce_registry_end(void);

/* ---- time.c ---- */

void ce_clock_set(const char *date, const char *time);  /* "Dec 29 2026", "01:23:45": __DATE__, __TIME__ */
void ce_clock_utc(uint32_t seconds);            /* since 1970 */
void ce_clock_late(uint32_t ms);                /* plat_ticks() stood still so long */
extern int32_t ce_time_zone;                    /* hours east of Greenwich */
uint32_t ce_to_fat(uint64_t filetime);          /* FAT's date and time, the year 1980 to 2107 */
uint32_t ce_fat_time(void);                     /* now, for FatFs's get_fattime() */
uint64_t ce_from_fat(uint32_t date_time);       /* a FILETIME */

/* ---- wave.c ---- */

enum { CE_WAVE_RATE = 44100 };
/* From an interrupt of the platform's, in the time they take: the next n frames of what the program
 * plays, 16 bits, left in the low half. Silence if it plays nothing. */
void ce_wave_mix(uint32_t *frames, uint32_t n);
extern volatile bool ce_wave_waits;             /* blocks have been played: SysTick has waves_wake() called */
void waves_wake(void);                          /* from PendSV */
void waves_end(void);

/* ---- sock.c ---- */

void ce_net_poll(void);                         /* net_poll(), and tells the program what it waits for; also from plat_paused() */
void ce_sockets_end(void);
bool ce_look_up(const char *name, uint32_t *ip, const bool *stop);      /* waits; stop: may be NULL */

/* ---- inet.c ---- */

void ce_inet_end(void);

/* ---- block.c ---- */

void ce_copy(void *to, const void *from, uint32_t n);   /* memmove and memset, faster with large blocks in PSRAM */
void ce_fill(void *to, uint32_t c, uint32_t n);

/* ---- for data that an interrupt has too ---- */

static inline uint32_t lock(void) { uint32_t p; __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(p) :: "memory"); return p; }
static inline void unlock(uint32_t p) { __asm__ volatile("msr primask, %0" :: "r"(p) : "memory"); }

/* ---- the platform: firmware or test harness ---- */

void *plat_alloc(uint32_t bytes, uint32_t align);       /* PSRAM; NULL when it is full, and ce_memory_short() has no more */
bool ce_memory_short(uint32_t bytes);                   /* there may be some now */
void plat_free(void *p);
bool plat_shrink(void *p, uint32_t bytes);              /* where it is */
uint32_t plat_size(const void *p);                     /* ~0: not one of plat_alloc()'s, or freed */
uint32_t plat_memory(uint32_t *left);                   /* how much plat_alloc() has in all, and still */
bool plat_readable(uint32_t from, uint32_t bytes, bool write);  /* memory that is there; to write: not flash */
void plat_debug(const char *utf8);                      /* the debug port */
uint32_t plat_ticks(void);                              /* milliseconds; not those in plat_paused() */
void plat_paused(void);                                 /* see ce_pause(); it may end the program: xlat_exit() */
uint32_t plat_tick_clocks(void);                        /* the processor's clocks in one */

#endif
