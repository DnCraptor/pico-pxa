/*
 * pico-pxa: what the test programs share (host.c, start.S).
 * SPDX-License-Identifier: MIT
 */
#ifndef HOST_H
#define HOST_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "xlat.h"

uint32_t semihost(uint32_t op, const void *arg);
extern char __code_start[], __code_end[];

#ifndef ARENA_KB
#define ARENA_KB 160
#endif
#define IMAGE 0x80200000u           /* a fixed EXE goes here */
#define STACK 0x80f00000u

void say(const char *s);
void sayf(const char *f, ...);      /* %s %u %x */
void __attribute__((noreturn)) quit(uint32_t code);
uint32_t ticks(void);               /* 20 MHz */
void stats(void);
bool fault_ends(uint32_t *frame, uint32_t *r4_11, uint32_t exc);
void undefined_ends(const xlat_regs_t *r, uint32_t w);
void host_init(void);               /* the MPU and the timer: once the program is loaded */
const char *host_argument(const char **rest);       /* the program; *rest: what follows, or NULL */

#endif
