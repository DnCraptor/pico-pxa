/*
 * pico-pxa: the firmware. A console, on the screen and for a computer on USB: "run PATH [arguments]"
 * loads a Windows CE program from the SD card and runs it; the program's debug output is the
 * console's; if it has windows, the screen is the program's until it ends.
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
#include "memory.h"
#include "network.h"
#include "sound.h"
#include "terminal.h"
#include "ui.h"
#include "usb.h"

/* ---- the translator's memory: docs/ARCHITECTURE.md, section 7 ---- */

extern char __flash_binary_end[];               /* the linker's: programs' code is behind it */
#define ARENA_BYTES (128 * 1024)
#define PSRAM 0x11000000u
static uint8_t arena[ARENA_BYTES] __attribute__((aligned(8)));

/* ---- the platform of src/ce: this, memory.c, screen.c, input.c ---- */

void plat_debug(const char *s) { fputs(s, stdout); }
static volatile bool paused;                    /* the program's time stands still too */
static uint32_t paused_at, pauses;
uint32_t plat_ticks(void) { return paused ? paused_at : to_ms_since_boot(get_absolute_time()) - pauses; }
DWORD get_fattime(void) { return ce_fat_time(); }       /* instead of murr's: a fixed one */
uint32_t plat_tick_clocks(void) { return clock_get_hz(clk_sys) / 1000; }

/* ---- memory protection: what no region covers is the program's low window ---- */

/* ARMv8-M has no "no access" for privileged code. So: regions over all that exists, the default
 * map off, and 0x00010000-0x01FFFFFF (and 0xFFFFC800) belong to none. */
static void mpu_on(bool on) {
    static const struct { uint32_t lo, hi, bits; } map[] = {    /* bits: XN 1, attribute index << 1, shareability << 3 */
        { 0x00000000, 0x00007fff, 0 },          /* boot ROM: off, NULL is the program's mistake; see rom_wanted() */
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
            mpu_hw->rlar = (map[i].hi & ~31u) | (map[i].bits & 6) | (i != 0);
        }
        mpu_hw->ctrl = M33_MPU_CTRL_ENABLE_BITS;
    }
    __dsb();
    __isb();
}

/* Native code that calls the boot ROM, once: from then on it is there for the program too. */
static bool rom_wanted(uint32_t pc) {
    enum { FETCH = 1, DATA = 2, ADDRESS_VALID = 0x80 };
    uint32_t cfsr = scb_hw->cfsr, at = cfsr & FETCH ? pc : cfsr & ADDRESS_VALID ? scb_hw->mmfar : ~0u;
    if (at > 0x7fff || (cfsr & DATA && xlat_ours(pc))) return false;
    mpu_hw->rnr = 0;
    if (mpu_hw->rlar & 1) return false;
    mpu_hw->rlar |= 1;
    __dsb();
    __isb();
    return true;
}

/* The program stands still for a moment for the USB port and the network; after a Win key for the windows, over what it shows */
void plat_paused(void) {
    mpu_on(false);
    usb_poll();
    if (network_due()) { ce_net_poll(); network_tell(); }
    if (!ui_waits()) { mpu_on(true); return; }
    paused_at = plat_ticks();
    paused = true;
    sound_run(false);
    bool ends = ui_over_program();
    const uint32_t was = pauses;
    pauses = to_ms_since_boot(get_absolute_time()) - paused_at;
    ce_clock_late(pauses - was);
    paused = false;
    mpu_on(true);
    sound_run(true);
    if (ends) xlat_exit(0);
}

/* What the board was doing, over a restart: main() says it. */
enum { LAST = 0x50584131, NOTHING = 0, LOADING, RUNNING };
static struct { uint32_t magic, stage, faults; char program[64]; ce_fault_t fault; } last __attribute__((section(".uninitialized_data.last")));
static void last_is(uint32_t stage, const char *program) {
    last.magic = LAST;
    last.faults = 0;
    if (program) { strncpy(last.program, program, sizeof last.program - 1); last.program[sizeof last.program - 1] = 0; }
    last.stage = stage;
}
static void show_fault(const ce_fault_t *f) {
    bool api = f->guest - XIP_BASE < (uint32_t)(uintptr_t)__flash_binary_end - XIP_BASE, thumb = f->r[15] & 1, half = f->insn >> 16 == 0xffff && thumb;
    if (!f->undefined)
        printf("%s near %08lx: address %08lx, cfsr %08lx\n", f->cfsr & CE_STACK_FULL ? "the program's stack is full" :
               api ? "wrong address given to an API function" : "wrong address, the program's code",
               (unsigned long)f->guest, (unsigned long)f->address, (unsigned long)f->cfsr);
    else if (f->insn) printf("undefined instruction %0*lx at %08lx%s\n", half ? 4 : 8, (unsigned long)(half ? f->insn & 0xffff : f->insn), (unsigned long)f->guest, thumb ? " (Thumb)" : "");
    else printf("the program went to %08lx, where there is no %s code, from near %08lx\n", (unsigned long)f->address, thumb ? "Thumb" : "ARM", (unsigned long)f->guest);
    for (int i = 0; i < 16; i++) printf(" r%d=%08lx%s", i, (unsigned long)f->r[i], i % 5 == 4 || i == 15 ? "\n" : "");
}

bool __attribute__((used)) low_fault(uint32_t *frame, uint32_t *r4_11, uint32_t exc_return) {
    if ((scb_hw->cfsr & 2 && xlat_low_fault(frame, r4_11, exc_return)) || rom_wanted(frame[6])) {
        scb_hw->cfsr = 0xff;                    /* MemManage's bits: write one to clear */
        return true;
    }
    bool ends = !paused && ce_fault(frame, r4_11, exc_return, &last.fault);
    last.faults = last.stage == RUNNING;
    if (!ends) mpu_hw->ctrl = 0;                /* the restart needs the boot ROM */
    return ends;
}
bool frank_crash_screen(const frank_crash_t *c, int seconds_left) { (void)c; (void)seconds_left; mpu_hw->ctrl = 0; return false; }   /* so does a panic's */
/* murr's own handler takes the rest, with the same stacked frame, and restarts the board */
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
    if (last.stage != RUNNING) panic("undefined instruction, no program");
    if (!r) printf("the translator has no room for a function, %08lx\n", (unsigned long)insn);
    last.faults = true;
    ce_undefined(r, insn, &last.fault);
}

/* ---- running a program ---- */

static bool file_read(void *file, uint32_t off, void *to, uint32_t n) {
    UINT got = 0;
    return f_lseek(file, off) == FR_OK && f_read(file, to, n, &got) == FR_OK && got == n;
}

/* The program has core 0 to itself, and its loading may take seconds: a timer keeps the watchdog
 * quiet and looks at the keyboard and the mouse, except that murr's USB host is not for interrupts:
 * see plat_paused(). Ctrl+Alt+Del needs the boot ROM. */
static bool alive(repeating_timer_t *t) {
    (void)t;
    frank_watchdog_feed();
    frank_crumb_tick();
    if (!usb_busy()) {
        uint32_t mpu = mpu_hw->ctrl;
        mpu_hw->ctrl = 0;
        __dsb();
        __isb();
        ui_poll_running();
        mpu_hw->ctrl = mpu;
        __dsb();
        __isb();
        if (usb_poll_due() || network_due()) ce_pause();
    }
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

static void run(const char *path, const WCHAR *args);
static void cmd_run(const char *line) {
    char path[CE_PATH_BYTES];                   /* maybe in quotes; without a folder: in /PXA */
    WCHAR args[128];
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
    if (*line == '\\') {             /* a program's own way to say it: \Program Files\a.exe */
        WCHAR name[CE_ARGS];
        if (ce_to_utf16(name, count_of(name), path + dir) == ~0u || !ce_file_at(name, path)) { printf("no %.*s\n", (int)n, line); return; }
    }
    line += n + (quoted && line[n]);
    line += strspn(line, " ");
    for (i = 0; line[i] && i < count_of(args) - 1; i++) args[i] = (uint8_t)line[i];
    args[i] = 0;
    const char *ext = strrchr(path, '.');
    if (ext && !strcasecmp(ext, ".lnk")) {
        static ce_start_t to __attribute__((section(".psram_bss")));
        WCHAR name[CE_ARGS];
        ce_name_of(name, count_of(name), path);
        memory_reset();
        const bool there = ce_shortcut(name, &to) && ce_file_at(to.path, path);
        memory_reset();
        if (!there) { printf("%s: what this shortcut is for is not there\n", path); return; }
        run(path, to.args[0] ? to.args : args);
    } else run(path, args);
    for (const ce_start_t *s; (s = ce_next()); ) if (card_state == CARD_HERE && ce_file_at(s->path, path)) run(path, s->args);        /* what it has started, and back */
}
static void install(const WCHAR *path) {
    repeating_timer_t t;
    memory_reset();
    add_repeating_timer_ms(8, alive, NULL, &t);
    ce_install(path);
    cancel_repeating_timer(&t);
    memory_reset();
}
static void run(const char *path, const WCHAR *args) {
    static FIL f;
    WCHAR wpath[CE_ARGS];
    ce_name_of(wpath, count_of(wpath), path);
    FRESULT r = f_open(&f, path, FA_READ);
    if (r != FR_OK) {
        if (r != FR_NO_FILE) { printf("%s: %s (%d)\n", path, r == FR_NO_PATH ? "no such folder" : "cannot open", r); return; }
        const char *name = strrchr(path, '/');  /* there is one: card_folder's or its own */
        if (!name) { printf("no %s\n", path); return; }
        const int n = (int)(name - path);
        char folder[128];
        printf("no %s in %.*s; the programs there:\n", name + 1, n + 1, path);
        snprintf(folder, sizeof folder, "%.*s", n + (!n || path[n - 1] == ':'), path);
        if (!list(folder, true)) printf("none\n");
        return;
    }
    if (ce_is_cab(wpath)) { f_close(&f); install(wpath); return; }
    memory_reset();
    xlat_set_low(0, 0, 0);
    xlat_clear_const();
    xlat_flush();
    xlat_stats = (xlat_stats_t){ 0 };
    ce_missing_init();
    ce_loader_t l = { CE_PROGRAM, &f, file_read, plat_alloc, plat_free, memory_rom, memory_rom_write, frank_sram_malloc(CE_ROM_BLOCK) };
    ce_module_t m;
    repeating_timer_t t;
    add_repeating_timer_ms(8, alive, NULL, &t);
    last_is(LOADING, path);
    ce_error_t e = ce_load(&l, &m);
    f_close(&f);
    memory_rom_end();
    free(l.block);
    if (e == CE_OK) e = ce_process_init(&m, wpath, args);      /* its own DLLs come with it */
    uint32_t stack_bytes = e == CE_OK ? ce_stack_size(m.stack) : 0;
    uint8_t *stack = e == CE_OK ? plat_alloc(stack_bytes, 8) : NULL;
    if (stack) {
        printf("%s at %08lx (%08lx), %lu bytes, %lu of them in flash; %lu imports missing\n", path, (unsigned long)m.host,
               (unsigned long)m.base, (unsigned long)m.size, (unsigned long)m.rom, (unsigned long)ce_missing_imports);
        xlat_set_code(m.rom ? m.host : PSRAM, PSRAM + frank_psram_size());
        last.stage = RUNNING;
        mpu_on(true);
        sound_run(true);
        uint32_t t0 = time_us_32();
        uint32_t code = ce_process_run((uint32_t)(uintptr_t)stack, (uint32_t)(uintptr_t)stack + stack_bytes, 5);
        t0 = time_us_32() - t0;
        sound_run(false);
        mpu_on(false);
        if (last.faults && !last.fault.caught) {
            char where[80];
            show_fault(&last.fault);
            if (ce_where(last.fault.guest, where, sizeof where)) printf("that is %s\n", where);
            card_mount();                       /* it may have been in the middle of reading it */
        }
        const xlat_stats_t *s = &xlat_stats;
        printf("exit code %ld, %lu us; %lu misses, %lu traps, %lu low\n", (long)code, (unsigned long)t0,
               (unsigned long)s->dispatch_miss, (unsigned long)s->traps, (unsigned long)s->low_traps);
        printf("%lu regions, %lu -> %lu instructions, %lu arena bytes, %lu flushes\n", (unsigned long)s->regions,
               (unsigned long)s->guest_insns, (unsigned long)s->host_insns, (unsigned long)s->host_bytes, (unsigned long)s->flushes);
    } else if (e != CE_OK) printf("%s: cannot load, error %d\n", path, e);
    else printf("no memory for the stack\n");
    memory_reset();
    last_is(NOTHING, NULL);
    cancel_repeating_timer(&t);
}

int main(void) {
    terminal_init();
    frank_init("pico-pxa", PXA_VERSION);
    if (last.magic == LAST && last.stage) {
        printf("boot: the restart came while %.63s was %s\n", last.program, last.stage == LOADING ? "being loaded" : "running");
        if (last.faults && !last.fault.caught) show_fault(&last.fault);
    }
    last_is(NOTHING, NULL);
    frank_console_add("run", cmd_run, "PATH [arguments]: a Windows CE program, a shortcut to one, or a .cab, which is installed; from /PXA if no folder is given");
    frank_console_add("ls", cmd_ls, "[PATH]: a folder of the card; /PXA without one");
    frank_console_add("type", cmd_type, "PATH: shows a text file");
    network_start();
    if (!card_mount()) printf("no SD card\n");
    ui_settings_load();
    terminal_start();
    sound_start();

    ce_clock_set(__DATE__, __TIME__);
    xlat_init(arena, sizeof arena);
    xlat_set_native(XIP_BASE, (uint32_t)(uintptr_t)__flash_binary_end);
    exception_set_exclusive_handler(MEMMANAGE_EXCEPTION, isr_low_window);
    exception_set_exclusive_handler(BUSFAULT_EXCEPTION, isr_low_window);
    exception_set_exclusive_handler(USAGEFAULT_EXCEPTION, isr_low_window);
    scb_hw->shcsr |= M33_SHCSR_MEMFAULTENA_BITS | M33_SHCSR_BUSFAULTENA_BITS | M33_SHCSR_USGFAULTENA_BITS;
    exception_set_exclusive_handler(PENDSV_EXCEPTION, ce_isr_pendsv);
    exception_set_exclusive_handler(SYSTICK_EXCEPTION, ce_isr_systick);

    frank_watchdog_start(2000);
    frank_boot_ok();
    for (;;) {                                  /* no frank_crumb(): after a hang murr would go to BOOTSEL, with no picture */
        frank_crumb_tick();
        frank_watchdog_feed();
        terminal_poll();
        ui_poll();
        network_poll();
        const char *program = ui_program();
        if (program) cmd_run(program);
        frank_console_poll(NULL, NULL);
        if (!card_poll()) sleep_ms(1);
    }
}
