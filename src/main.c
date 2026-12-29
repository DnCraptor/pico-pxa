/*
 * pico-pxa: the firmware. So far a console, on the screen and on USB: "run PATH [arguments]"
 * loads a Windows CE program from the SD card and runs it; the program's debug output is the
 * console's.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "frank/platform.h"
#include "frank/storage.h"
#include "hardware/clocks.h"
#include "hardware/exception.h"
#include "hardware/structs/mpu.h"
#include "hardware/structs/scb.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "card.h"
#include "ce.h"
#include "terminal.h"
#include "ui.h"

/* ---- the translator's memory: docs/ARCHITECTURE.md, section 6 ---- */

#define ARENA_BYTES (128 * 1024)
static uint8_t arena[ARENA_BYTES] __attribute__((aligned(8)));

/* ---- the platform of src/ce ---- */

/* The program's blocks: this, then the data. What it leaves behind is freed when it ends. */
typedef struct block { struct block *next, **link; void *raw; uint32_t bytes; } block_t;
static block_t *blocks;
void *plat_alloc(uint32_t n, uint32_t align) {
    if (align < 8) align = 8;
    if (n > 0x02000000) return NULL;
    uint8_t *raw = frank_psram_malloc(n + align + sizeof(block_t));
    if (!raw) return NULL;
    block_t *b = (block_t *)(((uintptr_t)raw + sizeof(block_t) + align - 1) & ~(uintptr_t)(align - 1)) - 1;
    *b = (block_t){ blocks, &blocks, raw, n };
    if (blocks) blocks->link = &b->next;
    blocks = b;
    return b + 1;
}
void plat_free(void *p) {
    block_t *b = (block_t *)p - 1;
    *b->link = b->next;
    if (b->next) b->next->link = b->link;
    free(b->raw);
}
uint32_t plat_size(const void *p) { return ((const block_t *)p - 1)->bytes; }
void plat_debug(const char *s) { fputs(s, stdout); }
uint32_t plat_ticks(void) { return to_ms_since_boot(get_absolute_time()); }
uint32_t plat_memory(uint32_t *left) { *left = frank_psram_free(); return frank_psram_size(); }
DWORD get_fattime(void) { return ce_fat_time(); }       /* instead of murr's: a fixed one */
uint32_t plat_tick_clocks(void) { return clock_get_hz(clk_sys) / 1000; }

/* ---- memory protection: what no region covers is the program's low window ---- */

/* ARMv8-M has no "no access" for privileged code. So: regions over all that exists, the default
 * map off, and 0x00010000-0x01FFFFFF (and 0xFFFFC800) belong to none. */
static void mpu_on(bool on) {
    static const struct { uint32_t lo, hi, bits; } map[] = {    /* bits: XN 1, attribute index << 1, shareability << 3 */
        { 0x00000000, 0x00007fff, 0 },          /* boot ROM */
        { 0x10000000, 0x1fffffff, 0 },          /* flash, PSRAM, their uncached aliases */
        { 0x20000000, 0x20081fff, 3 << 3 },     /* SRAM: shareable, for the SDK's spin locks */
        { 0x40000000, 0x5fffffff, 1 | 1 << 1 }, /* peripherals */
        { 0xd0000000, 0xdfffffff, 1 | 1 << 1 }, /* SIO */
    };
    mpu_hw->ctrl = 0;
    __dsb();
    if (on) {
        mpu_hw->mair[0] = 0x04ff;               /* 0: normal, write-back; 1: device */
        for (uint32_t i = 0; i < count_of(map); i++) {
            mpu_hw->rnr = i;
            mpu_hw->rbar = map[i].lo | 1 << 1 | (map[i].bits & 0x19);   /* AP: read and write */
            mpu_hw->rlar = (map[i].hi & ~31u) | (map[i].bits & 6) | 1;
        }
        scb_hw->shcsr |= M33_SHCSR_MEMFAULTENA_BITS;
        mpu_hw->ctrl = M33_MPU_CTRL_ENABLE_BITS;
    }
    __dsb();
    __isb();
}

bool __attribute__((used)) low_fault(uint32_t *frame, uint32_t *r4_11, uint32_t exc_return) {
    if (!xlat_low_fault(frame, r4_11, exc_return)) return false;
    scb_hw->cfsr = 0xff;                        /* MemManage's bits: write one to clear */
    return true;
}
/* murr's own handler takes the rest, with the same stacked frame */
static void __attribute__((naked)) isr_low_window(void) {
    __asm__ volatile(
        "tst lr, #4\n\t"
        "ite eq\n\t"
        "mrseq r0, msp\n\t"
        "mrsne r0, psp\n\t"
        "push {r4-r11, lr}\n\t"
        "mov r1, sp\n\t"
        "mov r2, lr\n\t"
        "sub sp, #4\n\t"
        "bl low_fault\n\t"
        "add sp, #4\n\t"
        "pop {r4-r11, lr}\n\t"
        "cbnz r0, 1f\n\t"
        "ldr r3, =isr_hardfault\n\t"
        "bx r3\n"
        "1: bx lr\n\t"
        ".ltorg");
}

void xlat_undefined(const xlat_regs_t *r, uint32_t insn) {
    printf("undefined instruction %08lx at %08lx\n", (unsigned long)insn, (unsigned long)r->r[15]);
    for (int i = 0; i < 15; i++) printf(" r%d=%08lx%s", i, (unsigned long)r->r[i], i % 5 == 4 ? "\n" : "");
    uint32_t control;
    __asm__ volatile("mrs %0, control" : "=r"(control));
    if (control & 2) xlat_exit(0xc000001d);     /* on the program's stack: only the program ends */
    panic("undefined instruction in the program");
}

/* ---- running a program ---- */

static bool file_read(void *file, uint32_t off, void *to, uint32_t n) {
    UINT got = 0;
    return f_lseek(file, off) == FR_OK && f_read(file, to, n, &got) == FR_OK && got == n;
}

/* The program has core 0 to itself: a timer keeps the watchdog quiet and looks at the keyboard. */
static bool alive(repeating_timer_t *t) {
    (void)t;
    frank_watchdog_feed();
    frank_crumb_tick();
    ui_poll_running();
    return true;
}

/* The names in a folder of the card, in columns; exe: the programs only */
static bool list(const char *path, bool exe) {
    FFDIR d;
    FILINFO fi;
    FRESULT r = f_opendir(&d, path);
    if (r != FR_OK) { printf("%s: %s (%d)\n", path, r == FR_NO_PATH ? "no such folder" : "cannot read", r); return false; }
    uint32_t col = 0;
    bool any = false;
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        bool dir = fi.fattrib & AM_DIR;
        uint32_t n = strlen(fi.fname), w = (n + dir + 1 + 19) / 20 * 20;
        if (exe && (dir || n < 4 || strcasecmp(fi.fname + n - 4, ".exe"))) continue;
        if (col && col + w > 80) { printf("\n"); col = 0; }
        printf("%s%-*s", fi.fname, (int)(col + w < 80 ? w - n : dir), dir ? "/" : "");
        col += w;
        any = true;
    }
    if (col) printf("\n");
    f_closedir(&d);
    return any;
}
static bool have_card(void) {
    if (card_state != CARD_HERE) printf(card_state == CARD_OUT ? "no SD card\n" : "the card is at the computer: Win+F10\n");
    return card_state == CARD_HERE;
}
static void cmd_ls(const char *path) { if (have_card()) list(*path ? path : ".", false); }

/* What a program has written: its log, settings, the registry */
static void cmd_type(const char *path) {
    FIL f;
    char line[160];
    if (!have_card()) return;
    FRESULT r = f_open(&f, path, FA_READ);
    if (r != FR_OK) { printf("%s: cannot open (%d)\n", path, r); return; }
    while (f_gets(line, sizeof line, &f)) { printf("%s", line); frank_watchdog_feed(); }
    printf("\n");
    f_close(&f);
}

static void cmd_run(const char *line) {
    char path[128];                             /* maybe in quotes; without a folder: in /PXA */
    WCHAR wpath[sizeof path], args[128];
    bool quoted = *line == '"';
    line += quoted;
    uint32_t n = strcspn(line, quoted ? "\"" : " "), i;
    uint32_t dir = *line == '/' || memchr(line, ':', n) ? 0 : strlen(card_folder);
    if (!n || dir + n >= sizeof path) { printf("run PATH [arguments]\n"); return; }
    if (!have_card()) return;
    memcpy(path, card_folder, dir);
    memcpy(path + dir, line, n);
    path[dir + n] = 0;
    ce_files_init(card_folder);
    ce_name_of(wpath, count_of(wpath), path);
    line += n + (quoted && line[n]);
    line += strspn(line, " ");
    for (i = 0; line[i] && i < count_of(args) - 1; i++) args[i] = (uint8_t)line[i];
    args[i] = 0;

    static FIL f;
    FRESULT r = f_open(&f, path, FA_READ);
    if (r != FR_OK) {
        if (r != FR_NO_FILE) { printf("%s: %s (%d)\n", path, r == FR_NO_PATH ? "no such folder" : "cannot open", r); return; }
        char *name = strrchr(path, '/');        /* there is one: card_folder's or its own */
        if (!name) { printf("no %s\n", path); return; }
        printf("no %s in %.*s; the programs there:\n", name + 1, (int)(name + 1 - path), path);
        name[name == path || name[-1] == ':'] = 0;
        if (!list(path, true)) printf("none\n");
        return;
    }
    xlat_set_low(0, 0, 0);
    xlat_clear_const();
    xlat_flush();
    xlat_stats = (xlat_stats_t){ 0 };
    ce_missing_init();
    ce_loader_t l = { &f, file_read, plat_alloc, plat_free, ce_import };
    ce_module_t m;
    ce_error_t e = ce_load(&l, &m);
    f_close(&f);
    if (e != CE_OK) { printf("%s: cannot load, error %d\n", path, e); return; }
    uint32_t stack_bytes = ce_stack_size(m.stack);
    uint8_t *stack = plat_alloc(stack_bytes, 8);
    if (stack) {
        printf("%s at %08lx (%08lx), %lu bytes, %lu imports missing\n", path, (unsigned long)m.host,
               (unsigned long)m.base, (unsigned long)m.size, (unsigned long)ce_missing_imports);
        ce_process_init(&m, wpath, args);
        repeating_timer_t t;
        add_repeating_timer_ms(20, alive, NULL, &t);
        mpu_on(true);
        uint32_t t0 = time_us_32();
        uint32_t code = ce_process_run((uint32_t)(uintptr_t)stack, (uint32_t)(uintptr_t)stack + stack_bytes, args, 5);
        t0 = time_us_32() - t0;
        mpu_on(false);
        cancel_repeating_timer(&t);
        const xlat_stats_t *s = &xlat_stats;
        printf("exit code %lu, %lu us; %lu misses, %lu traps, %lu low\n", (unsigned long)code, (unsigned long)t0,
               (unsigned long)s->dispatch_miss, (unsigned long)s->traps, (unsigned long)s->low_traps);
        printf("%lu regions, %lu -> %lu instructions, %lu arena bytes, %lu flushes\n", (unsigned long)s->regions,
               (unsigned long)s->guest_insns, (unsigned long)s->host_insns, (unsigned long)s->host_bytes, (unsigned long)s->flushes);
    } else printf("no memory for the stack\n");
    while (blocks) plat_free(blocks + 1);
}

int main(void) {
    terminal_init();
    frank_init("pico-pxa", PXA_VERSION);
    frank_console_add("run", cmd_run, "PATH [arguments]: a Windows CE program, from /PXA if no folder is given");
    frank_console_add("ls", cmd_ls, "[PATH]: a folder of the card; /PXA without one");
    frank_console_add("type", cmd_type, "PATH: shows a text file");
    if (!card_mount()) printf("no SD card\n");
    ui_settings_load();
    terminal_start();

    ce_clock_set(__DATE__, __TIME__);
    xlat_init(arena, sizeof arena);
    xlat_set_native(XIP_BASE, XIP_BASE + PICO_FLASH_SIZE_BYTES);
    exception_set_exclusive_handler(MEMMANAGE_EXCEPTION, isr_low_window);
    exception_set_exclusive_handler(PENDSV_EXCEPTION, ce_isr_pendsv);
    exception_set_exclusive_handler(SYSTICK_EXCEPTION, ce_isr_systick);

    frank_watchdog_start(2000);
    frank_boot_ok();
    for (unsigned n = 0;; n++) {
        frank_crumb(1, n);
        frank_crumb_tick();
        frank_watchdog_feed();
        terminal_poll();
        ui_poll();
        const char *program = ui_program();
        if (program) cmd_run(program);
        frank_console_poll(NULL, NULL);
        if (!card_poll()) sleep_ms(1);
    }
}
