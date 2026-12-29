/*
 * pico-pxa: the memory of the program that runs: PSRAM, and flash for what never changes in its EXE.
 * SPDX-License-Identifier: MIT
 *
 * PSRAM begins where 16 MB of flash end, at 0x11000000. An image can lie across that line: its code
 * and constants at the end of the flash, which is free, the rest at the start of the PSRAM. So the
 * start of PSRAM is the program's pool, and the firmware's own tables come after it.
 *
 * The flash is written only where it differs from the file, so once for a program.
 */
#include <stdio.h>
#include <string.h>

#include "frank/flash.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/flash.h"
#include "hardware/structs/qmi.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "ce.h"
#include "memory.h"
#include "pe.h"

#define PSRAM 0x11000000u
#define POOL_BYTES (7936 * 1024)                /* of 8 MB: the tables take 164 KB, and murr's own heap wants 64 */
static uint8_t pool[POOL_BYTES] __attribute__((section(".psram_bss.pool"), aligned(65536)));   /* the largest alignment is first */

/* Doug Lea's malloc, as murr has it */
typedef void *mspace;
extern mspace create_mspace_with_base(void *base, size_t capacity, int locked);
extern void *mspace_malloc(mspace m, size_t bytes);
extern void *mspace_memalign(mspace m, size_t alignment, size_t bytes);
extern void mspace_free(mspace m, void *p);
extern size_t mspace_usable_size(const void *p);

typedef struct { void *raw; uint32_t bytes; } head_t;           /* before each block; bytes: as asked for */
_Static_assert(sizeof(head_t) == 8, "a block has to be a multiple of 8");
static mspace heap;
static uint32_t image, used, refused;           /* bytes: of the pool for an image, of the heap; how often it was full */

void memory_reset(void) {
    heap = NULL;
    image = used = refused = 0;
}
void *plat_alloc(uint32_t n, uint32_t align) {
    if (!heap) heap = create_mspace_with_base(pool + image, sizeof pool - image, 0);
    if (align < sizeof(head_t)) align = sizeof(head_t);
    uint8_t *raw = n > sizeof pool ? NULL : align == sizeof(head_t) ? mspace_malloc(heap, n + align) : mspace_memalign(heap, align, n + align);
    if (!raw) {
        if (refused++ < 3) printf("no memory for %lu bytes: %lu of %lu KB are in use\n", (unsigned long)n, (unsigned long)(used >> 10),
                                  (unsigned long)((sizeof pool - image) >> 10));
        return NULL;
    }
    used += mspace_usable_size(raw) + 4;
    head_t *h = (head_t *)(raw + align) - 1;
    *h = (head_t){ raw, n };
    return h + 1;
}
void plat_free(void *p) {
    void *raw = ((head_t *)p - 1)->raw;
    used -= mspace_usable_size(raw) + 4;
    mspace_free(heap, raw);
}
uint32_t plat_size(const void *p) { return ((const head_t *)p - 1)->bytes; }
uint32_t plat_memory(uint32_t *left) {
    *left = sizeof pool - image - used;
    return sizeof pool - image;
}

/* ---- an image that starts in flash ---- */

static uint32_t rom_bytes;
static bool rom_written;

uint32_t memory_rom(uint32_t fixed, uint32_t rest) {
    uint32_t host = PSRAM - fixed, first = frank_flash_free_offset();
    memory_reset();
    /* While the flash is being written core 1 goes on with the picture. HDMI's and VGA's are all in
     * SRAM, code and tables (VGA's one in flash is for dimmed lines, of which there are none here);
     * the other kinds of murr's are not looked at. */
    bool core1_can = !strcmp(frank_video_backend(), "hstx") || !strcmp(frank_video_backend(), "vga");
    if (!fixed || rest > sizeof pool / 2 || !core1_can || frank_flash_size() != PSRAM - XIP_BASE || !first ||
        fixed > PSRAM - XIP_BASE - first || (uintptr_t)pool != PSRAM) return 0;
    image = (rest + 15) & ~15u;
    rom_bytes = fixed;
    rom_written = false;
    return host;
}

/* As murr's flash_op(), which knows only sectors: they take five times as long. In SRAM until the
 * clocks of both chips are as they were. */
static void __no_inline_not_in_flash_func(erase)(uint32_t offset) {
    uint32_t irq = save_and_disable_interrupts();
    const uint32_t t0 = qmi_hw->m[0].timing, c0 = qmi_hw->m[0].rcmd, f0 = qmi_hw->m[0].rfmt;
    const uint32_t t1 = qmi_hw->m[1].timing, c1 = qmi_hw->m[1].rcmd, f1 = qmi_hw->m[1].rfmt;
    flash_range_erase(offset, CE_ROM_BLOCK);
    qmi_hw->m[0].timing = t0; qmi_hw->m[0].rcmd = c0; qmi_hw->m[0].rfmt = f0;
    qmi_hw->m[1].timing = t1; qmi_hw->m[1].rcmd = c1; qmi_hw->m[1].rfmt = f1;
    __dsb();
    __isb();
    restore_interrupts(irq);
}
bool memory_rom_write(uint32_t at, const void *block) {
    if (!rom_written) {
        printf("the program's code goes into the flash, this once; about 20 s, do not turn the board off\n");
        frank_watchdog_start(8000);             /* a chip may take 2 s for a block */
    }
    rom_written = true;
    frank_watchdog_feed();
    const uint32_t *old = (const uint32_t *)(uintptr_t)at;
    for (uint32_t i = 0; i < CE_ROM_BLOCK / 4; i++) if (old[i] != ~0u) { erase(at - XIP_BASE); break; }
    frank_flash_result_t r = frank_flash_program(at - XIP_BASE, block, CE_ROM_BLOCK, FRANK_FLASH_CORE1_IDLE);
    if (r < 0) { printf("\nflash: %s; the program goes into PSRAM\n", frank_flash_result_text(r)); return false; }
    printf("\r%lu%%", (unsigned long)((at + CE_ROM_BLOCK - (PSRAM - rom_bytes)) / 1024 * 100 / (rom_bytes / 1024)));
    return true;
}
void memory_rom_end(void) {
    if (!rom_written) return;
    rom_written = false;
    printf("\n");
    frank_watchdog_start(2000);
}
