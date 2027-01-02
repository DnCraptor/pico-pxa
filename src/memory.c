/*
 * pico-pxa: the memory of the program that runs: PSRAM, and flash for what never changes in its EXE.
 * SPDX-License-Identifier: MIT
 *
 * PSRAM begins where the flash's 16 MB of addresses end, at 0x11000000. An image can lie across that
 * line: its code and constants before it, in flash, the rest at the start of the PSRAM. So the start
 * of PSRAM is the program's pool, and the firmware's own tables come after it.
 *
 * The end of the chip itself is not free: a launcher lives there (pico-launcher, murmulator-os2,
 * frank-kickstart: 260 KB, frank-os: 1 MB), and the board starts through it. The code lies below, and
 * the QMI's address translation shows it right before the PSRAM while the program is there.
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
#include "hardware/xip_cache.h"
#include "pico/stdlib.h"

#include "ce.h"
#include "memory.h"
#include "pe.h"

#define PSRAM 0x11000000u
#define POOL_BYTES (7872 * 1024)                /* of 8 MB: the tables take 230 KB, and murr's own heap wants 64 */
extern const uint8_t __flash_binary_start[];
static uint8_t pool[POOL_BYTES] __attribute__((section(".psram_bss.pool"), aligned(65536)));   /* the largest alignment is first */

/* Doug Lea's malloc, as murr has it */
typedef void *mspace;
extern mspace create_mspace_with_base(void *base, size_t capacity, int locked);
extern void *mspace_malloc(mspace m, size_t bytes);
extern void *mspace_memalign(mspace m, size_t alignment, size_t bytes);
extern void *mspace_realloc_in_place(mspace m, void *p, size_t bytes);
extern void mspace_free(mspace m, void *p);
extern size_t mspace_usable_size(const void *p);

typedef struct { void *raw; uint32_t bytes; } head_t;           /* before each block; bytes: as asked for */
_Static_assert(sizeof(head_t) == 8, "a block has to be a multiple of 8");
static mspace heap;
static uint32_t image, used, refused;           /* bytes: of the pool for an image, of the heap; how often it was full */

/* The QMI translates the flash's addresses in four windows of 4 MB. From this one on they show what is
 * `lower` bytes lower in the chip; 4: none, as after a reset. The boot ROM starts with none, too. */
enum { WINDOWS = 4, WINDOW_SHIFT = 22 };
static uint32_t window = WINDOWS, lower;

static void __no_inline_not_in_flash_func(translate)(bool on) {
    uint32_t irq = save_and_disable_interrupts();
    xip_cache_clean_all();                      /* PSRAM's; the cache is before the translation */
    for (uint32_t i = window; i < WINDOWS; i++)
        qmi_hw->atrans[i] = QMI_ATRANS0_SIZE_RESET << QMI_ATRANS0_SIZE_LSB |
                            (((i << WINDOW_SHIFT) - (on ? lower : 0)) >> 12 & QMI_ATRANS0_BASE_BITS);
    __dsb();
    xip_cache_invalidate_all();
    restore_interrupts(irq);
}

void memory_reset(void) {
    translate(false);
    window = WINDOWS;
    heap = NULL;
    image = used = refused = 0;
}
void *plat_alloc(uint32_t n, uint32_t align) {
    if (!heap) heap = create_mspace_with_base(pool + image, sizeof pool - image, 0);
    if (align < sizeof(head_t)) align = sizeof(head_t);
    uint8_t *raw;
    do raw = n > sizeof pool ? NULL : align == sizeof(head_t) ? mspace_malloc(heap, n + align) : mspace_memalign(heap, align, n + align);
    while (!raw && n <= sizeof pool && ce_memory_short(n + align));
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
    ((head_t *)p - 1)->raw = NULL;              /* a second time it is no block */
    used -= mspace_usable_size(raw) + 4;
    mspace_free(heap, raw);
}
bool plat_shrink(void *p, uint32_t n) {
    head_t *h = (head_t *)p - 1;
    const uint32_t had = mspace_usable_size(h->raw);
    if (n > h->bytes || !mspace_realloc_in_place(heap, h->raw, (uint32_t)((uint8_t *)p - (uint8_t *)h->raw) + n)) return false;
    used -= had - mspace_usable_size(h->raw);
    h->bytes = n;
    return true;
}
uint32_t plat_size(const void *p) {             /* any address: what a program frees need not be a block */
    const uint32_t at = (uintptr_t)p, lo = (uintptr_t)pool + image;
    const uint32_t end = (uintptr_t)pool + sizeof pool;
    if (!heap || at & 7 || at < lo + sizeof(head_t) || at >= end) return ~0u;
    const head_t *h = (const head_t *)p - 1;
    const uint32_t raw = (uintptr_t)h->raw, align = at - raw;
    if (raw & 7 || raw < lo || raw >= at || align & (align - 1)) return ~0u;
    const uint32_t room = mspace_usable_size(h->raw);           /* 0: free */
    return room >= align && room <= end - raw && h->bytes <= room - align ? h->bytes : ~0u;
}
uint32_t plat_memory(uint32_t *left) {
    *left = sizeof pool - image - used;
    return sizeof pool - image;
}
bool plat_readable(uint32_t from, uint32_t n, bool write) {
    const uint32_t lo = write ? PSRAM : XIP_BASE, hi = PSRAM + (8u << 20);              /* the PSRAM follows the flash */
    return (from >= lo && from < hi && n <= hi - from) || (from >= SRAM_BASE && from < SRAM_END && n <= SRAM_END - from);
}

/* ---- an image that starts in flash ---- */

/* Behind a chip of 4 or 8 MB the addresses start again: a launcher linked to 0x10fc0000 is at its real
 * end, too. A chip that did not tell its size (murr takes the board's then) shows it by that. The SDK
 * writes no further than the board's size. */
static uint32_t chip_size(void) {
    uint32_t size = frank_flash_size();
    if (size > PICO_FLASH_SIZE_BYTES) size = PICO_FLASH_SIZE_BYTES;
    while (size > 1u << 20 && !memcmp(__flash_binary_start, __flash_binary_start + size / 2, FLASH_SECTOR_SIZE)) size /= 2;
    return size;
}
/* Kept free, whether there is a launcher or not: its 256 KB and before them 4 KB, its copy of our first
 * sector. A larger launcher shows by that copy: all of them mark it with the same word. */
#define LAUNCHER_BYTES (260 * 1024)
static uint32_t free_end(uint32_t first) {
    uint32_t end = chip_size() - LAUNCHER_BYTES;
    for (uint32_t at = first; at < end; at += FLASH_SECTOR_SIZE)
        if (((const uint32_t *)(uintptr_t)(XIP_BASE + at))[FLASH_SECTOR_SIZE / 4 - 1] == 0x3836d91au) end = at;
    return end & ~(CE_ROM_BLOCK - 1u);
}

/* HDMI by the PIO: to encode a line of the picture it looks into a table in the flash. It has none of these lines while
 * the picture's place on the screen is empty, and the monitor goes on. */
static bool lut(void) { return !strcmp(frank_video_backend(), "lut"); }
static void picture(bool on) {
    frank_video_set_window(&(frank_window_t){ .w = 640, .h = on ? 480 : 0, .yscale = 1 });
    sleep_ms(40);                               /* it is so from the next frame on */
}

static uint32_t rom_bytes;
static bool rom_written;

uint32_t memory_rom(uint32_t *fixed, uint32_t size) {
    memory_reset();
    const uint32_t xip = PSRAM - XIP_BASE, first = frank_flash_free_offset(), end = free_end(first);    /* in the chip */
    if (!first || first >= end) return 0;
    const uint32_t firmware = ((first - 1) >> WINDOW_SHIFT) + 1, room = end - first, seen = xip - (firmware << WINDOW_SHIFT);
    if (*fixed > room) *fixed = room;           /* the rest goes into PSRAM */
    if (*fixed > seen) *fixed = seen;           /* the firmware's own windows stay as they are */
    *fixed &= ~(CE_ROM_BLOCK - 1u);
    /* While the flash is being written core 1 goes on with the picture. HDMI's and VGA's are all in
     * SRAM, code and tables (VGA's one in flash is for dimmed lines, of which there are none here), and so is
     * the PIO's HDMI without the picture: memory_rom_write(). The other kinds of murr's are not looked at. */
    bool core1_can = !strcmp(frank_video_backend(), "hstx") || !strcmp(frank_video_backend(), "vga") || lut();
    if (!*fixed || size - *fixed > sizeof pool / 2 || !core1_can || (uintptr_t)pool != PSRAM) return 0;
    image = (size - *fixed + 15) & ~15u;
    rom_bytes = *fixed;
    rom_written = false;
    window = (xip - *fixed) >> WINDOW_SHIFT;
    lower = xip - end;
    translate(true);
    return PSRAM - *fixed;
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
        printf("the program's code goes into the flash, this once; about 20 s%s, do not turn the board off\n", lut() ? " without a picture" : "");
        if (lut()) { sleep_ms(1500); picture(false); }          /* (so long to read it) */
        frank_watchdog_start(8000);             /* a chip may take 2 s for a block */
    }
    rom_written = true;
    frank_watchdog_feed();
    translate(false);                           /* writing is by the chip's addresses, and murr reads it back */
    const uint32_t offset = at - XIP_BASE - lower, *old = (const uint32_t *)(uintptr_t)(XIP_BASE + offset);
    for (uint32_t i = 0; i < CE_ROM_BLOCK / 4; i++) if (old[i] != ~0u) { erase(offset); break; }
    frank_flash_result_t r = frank_flash_program(offset, block, CE_ROM_BLOCK, FRANK_FLASH_CORE1_IDLE);
    translate(true);
    if (r < 0) { printf("\nflash: %s; the program goes into PSRAM\n", frank_flash_result_text(r)); return false; }
    printf("\r%lu%%", (unsigned long)((at + CE_ROM_BLOCK - (PSRAM - rom_bytes)) / 1024 * 100 / (rom_bytes / 1024)));
    return true;
}
void memory_rom_end(void) {
    if (!rom_written) return;
    rom_written = false;
    printf("\n");
    if (lut()) picture(true);
    frank_watchdog_start(2000);
}
