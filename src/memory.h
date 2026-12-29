/*
 * pico-pxa: the memory of the program that runs: PSRAM, and flash for what never changes in its EXE.
 * SPDX-License-Identifier: MIT
 */
#ifndef MEMORY_H
#define MEMORY_H

#include <stdbool.h>
#include <stdint.h>

/* Before a program is loaded and when it has ended: all of it is free, whatever was left behind. */
void memory_reset(void);
/* The loader's (src/ce/pe.h): an image that starts in flash */
uint32_t memory_rom(uint32_t *fixed, uint32_t size);
bool memory_rom_write(uint32_t at, const void *block);
void memory_rom_end(void);                      /* the program is loaded */

#endif
