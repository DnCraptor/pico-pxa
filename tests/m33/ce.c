/*
 * pico-pxa: runs a Windows CE program (an ARM PE file) with the native API of src/ce, on a
 * Cortex-M33. The debug port is the console. FILE.input is what the keyboard and the mouse do, and
 * when to take a picture of the screen: see plat_input_poll(). FILE.wav, if it is there, gets the sound.
 * FILE.net: a network, see wire.c.
 * FILE.card names files that go onto the card first: a line for each, "FILE [WHERE]", else into \PXA.
 * SPDX-License-Identifier: MIT
 */
#include <stdlib.h>

#include "host.h"
#include "gwe.h"
#include "ff.h"
#include "diskio.h"
#include "../../src/net/net.h"

void net_open_file(const char *program);        /* wire.c */

static uint8_t arena[ARENA_KB * 1024] __attribute__((aligned(8)));

/* ---- the platform ---- */

/* First fit over the "PSRAM"; a block: its size with the header, bit 0: taken, and its user's.
 * As on the board (src/memory.c), a large EXE starts in "flash", right before the "PSRAM". */
#define FLASH_LO 0x80100000u
#define FLASH_HI 0x80800000u
#define POOL_LO FLASH_HI
#define HEAP_HI (POOL_LO + 7872 * 1024u)
#define SCREEN 0x38000000u
#define DISK 0x38200000u
#define DISK_BYTES 0x200000u
typedef struct { uint32_t size, want; } block_t;

static uint32_t HEAP_LO = POOL_LO, rom_blocks, used, most;      /* bytes in blocks: now, at most */
static uint32_t low;                            /* no block before it is free */
static void heap_init(void) { *(block_t *)HEAP_LO = (block_t){ HEAP_HI - HEAP_LO, 0 }; used = most = 0; low = HEAP_LO; }
#ifndef ROM_MOST
#define ROM_MOST (FLASH_HI - FLASH_LO)          /* less: a smaller chip, only a part of the code fits */
#endif
static uint32_t rom(uint32_t *fixed, uint32_t size) {
    if (*fixed > ROM_MOST) *fixed = ROM_MOST;
    HEAP_LO = *fixed ? POOL_LO + ((size - *fixed + 15) & ~15u) : POOL_LO;
    heap_init();
    return *fixed ? FLASH_HI - *fixed : 0;
}
static bool rom_write(uint32_t at, const void *block) {
    if (at & 0xffff || at < FLASH_LO || at >= FLASH_HI) { sayf("flash: %x is no block\n", at); quit(5); }
    memcpy((void *)(uintptr_t)at, block, CE_ROM_BLOCK);
    rom_blocks++;
    return true;
}
static uint32_t sum(uint32_t from, uint32_t to) {
    uint32_t s = 0;
    for (; from < to; from += 4) s = (s << 1 | s >> 31) ^ *(uint32_t *)(uintptr_t)from;
    return s;
}
void *plat_alloc(uint32_t n, uint32_t align) {
    uint32_t need = ((n + 7) & ~7u) + sizeof(block_t);
    if (n > HEAP_HI - HEAP_LO) return NULL;
    if (align < 8) align = 8;
again:
    for (uint32_t p = low, first = 1; p < HEAP_HI;) {
        block_t *b = (block_t *)(uintptr_t)p;
        uint32_t size = b->size & ~1u;
        if (!(b->size & 1)) {
            if (first) { low = p; first = 0; }
            for (block_t *k; p + size < HEAP_HI && !((k = (block_t *)(uintptr_t)(p + size))->size & 1);) size += k->size;
            b->size = size;
            uint32_t at = ((p + sizeof *b + align - 1) & ~(align - 1)) - sizeof *b;
            if (at - p + need <= size) {
                if (at != p) { b->size = at - p; b = (block_t *)(uintptr_t)at; size -= at - p; }
                if (size - need >= 16) { ((block_t *)(uintptr_t)(at + need))->size = size - need; size = need; }
                *b = (block_t){ size | 1, n };
                used += size;
                if (used > most) most = used;
                return b + 1;
            }
        }
        p += size;
    }
    if (ce_memory_short(n + align)) goto again;
    sayf("no memory for %u bytes\n", n);
    return NULL;
}
static block_t *block(const void *p) {
    block_t *b = (block_t *)(uintptr_t)p - 1;
    if ((uintptr_t)p < HEAP_LO || (uintptr_t)p >= HEAP_HI || !(b->size & 1)) { sayf("heap: %x is not a block\n", (uint32_t)(uintptr_t)p); quit(5); }
    return b;
}
void plat_free(void *p) {
#ifdef POISON                                           /* whoever still reads it falls */
    memset(p, 0xdd, block(p)->want);
#endif
    used -= block(p)->size &= ~1u;
    if ((uint32_t)(uintptr_t)((block_t *)p - 1) < low) low = (uint32_t)(uintptr_t)((block_t *)p - 1);
}
bool plat_shrink(void *p, uint32_t n) {
    block_t *b = block(p);
    uint32_t size = b->size & ~1u, need = ((n + 7) & ~7u) + sizeof *b;
    if (n > b->want || size - need < 16) return false;
    ((block_t *)(uintptr_t)((uint32_t)(uintptr_t)b + need))->size = size - need;
    *b = (block_t){ need | 1, n };
    used -= size - need;
    if ((uint32_t)(uintptr_t)b + need < low) low = (uint32_t)(uintptr_t)b + need;
    return true;
}
uint32_t plat_size(const void *p) {
    const uint32_t at = (uint32_t)(uintptr_t)p, size = at & 7 || at < HEAP_LO + 8 || at >= HEAP_HI ? 0 : ((const block_t *)p)[-1].size;
    return (size & 7) == 1 && size - 1 <= HEAP_HI - at + 8 && size - 9 - ((const block_t *)p)[-1].want < 32 ? ((const block_t *)p)[-1].want : ~0u;
}
uint32_t plat_memory(uint32_t *left) {
    *left = 0;
    for (uint32_t p = HEAP_LO, n; p < HEAP_HI; p += n & ~1u) { n = ((block_t *)(uintptr_t)p)->size; if (!(n & 1)) *left += n; }
    return HEAP_HI - HEAP_LO;
}
bool plat_readable(uint32_t from, uint32_t n, bool write) {     /* code and SRAM, "flash" and "PSRAM" */
    const uint32_t lo = write ? 0x10100000 : 0x10000000, hi = 0x10400000, far = write ? POOL_LO : FLASH_LO;
    return (from >= lo && from < hi && n <= hi - from) || (from >= far && from < HEAP_HI && n <= HEAP_HI - from);
}
void plat_debug(const char *s) { say(s); }
#ifndef MS                                              /* clocks (50 instructions each) in a "millisecond" */
#define MS 20000
#endif
static bool paused, away;                       /* away: the next pause is one without the card */
static uint32_t paused_at, pauses;
uint32_t plat_ticks(void) {
#ifdef PAUSE_EVERY
    static uint32_t n;                          /* the scheduler's tick asks each time */
    if (++n % PAUSE_EVERY == 0) { away = true; ce_pause(); }
#endif
    return paused ? paused_at : ticks() / MS - pauses;
}
uint32_t plat_tick_clocks(void) { return MS; }

/* ---- the screen, the keyboard, the mouse ---- */

#ifdef TALL                                     /* else as with the setting AUTO: src/screen.h */
#define SCREEN_W 240
#else
#define SCREEN_W (ce_stylus ? 240 : 320)
#endif
#define SCREEN_H (560 - SCREEN_W)
static uint32_t scratch[PLAT_SCRATCH / 4];
static bool screen;
static uint32_t cursor[3];
bool plat_screen(plat_screen_t *s) {
    *s = (plat_screen_t){ (uint16_t *)(uintptr_t)SCREEN, SCREEN_W, SCREEN_H, SCREEN_W * 2, scratch };
    memset(s->pixels, 0, SCREEN_W * SCREEN_H * 2);
    return screen = true;
}
void plat_screen_end(void) { screen = false; }
void plat_screen_size(int32_t *w, int32_t *h) { *w = SCREEN_W; *h = SCREEN_H; }
void plat_cursor(uint32_t shape, int32_t x, int32_t y) { if (shape != cursor[0]) sayf("[pointer] %u\n", shape); cursor[0] = shape; cursor[1] = (uint32_t)x; cursor[2] = (uint32_t)y; }
const uint32_t plat_input_wait = 5;

static char script[8192], *line = script;       /* FILE.input */
static void picture(const char *name, uint32_t n) {             /* the pixels, 5-6-5: tests/shot.py makes a PNG of them */
    char path[200];
    if (n >= sizeof path) return;
    memcpy(path, name, n);
    path[n] = 0;
    uint32_t a[3] = { (uint32_t)(uintptr_t)path, 5, n }, f = semihost(1, a), size[2] = { SCREEN_W, SCREEN_H };
    if (f == ~0u) return;
    uint32_t h[3] = { f, (uint32_t)(uintptr_t)size, 8 }, w[3] = { f, SCREEN, SCREEN_W * SCREEN_H * 2 };
    semihost(5, h);
    semihost(5, w);
    semihost(2, &f);
    sayf("[screen] %s at %u ms, %s, pointer %u at %u, %u\n", path, plat_ticks(), screen ? "in use" : "not in use", cursor[0], cursor[1], cursor[2]);
}
/* A line: the time in ms, then: mouse X Y BUTTONS; key VK (pressed and released); down VK; up VK;
 * shot FILE; pause; end CODE. VK in hexadecimal. A line whose time is +N comes N ms after the one before. */
void plat_input_poll(void) {
    static bool inside;
    static uint32_t last;
    if (inside) return;
    inside = true;
    for (;;) {
        char *p = line, *what;
        bool after = *p == '+';
        if (after) p++;
        uint32_t ms = strtoul(p, &what, 10) + (after ? last : 0);
        if (what == p || (int32_t)(plat_ticks() - ms) < 0) break;
        last = ms;
        line = strchr(what, '\n');
        line = line ? line + 1 : script + sizeof script - 1;
        while (*what == ' ') what++;
        char *arg = what;
        while (*arg > ' ') arg++;
        while (*arg == ' ') arg++;
        uint32_t vk = strtoul(arg, NULL, 16);
        if (!strncmp(what, "mouse", 5)) { char *q = arg; int32_t x = strtol(q, &q, 10), y = strtol(q, &q, 10); ce_input_mouse_at(x, y, strtoul(q, NULL, 10)); }
        else if (!strncmp(what, "key", 3)) { ce_input_key(vk, true); ce_input_key(vk, false); }
        else if (!strncmp(what, "down", 4)) ce_input_key(vk, true);
        else if (!strncmp(what, "up", 2)) ce_input_key(vk, false);
        else if (!strncmp(what, "shot", 4)) picture(arg, strcspn(arg, "\r\n"));
        else if (!strncmp(what, "pause", 5)) { away = true; ce_pause(); }
        else if (!strncmp(what, "end", 3)) { inside = false; xlat_exit(vk); }
    }
    inside = false;
}
static void script_open(const char *program) {
    char name[200];
    strncpy(name, program, sizeof name - 8);
    strcat(name, ".input");
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) }, f = semihost(1, a), r[3] = { f, (uint32_t)(uintptr_t)script, sizeof script - 1 };
    if (f == ~0u) return;
    semihost(6, r);
    semihost(2, &f);
}

/* ---- the sound: every 4 ms, from an interrupt that comes in the middle of anything, as on the board ---- */

static uint32_t wav = ~0u, wav_bytes, heard;    /* frames, since the start */
static void wav_out(const void *p, uint32_t n) { uint32_t a[3] = { wav, (uint32_t)(uintptr_t)p, n }; if (wav != ~0u) semihost(5, a); }
void isr_sound(void) {
    static uint32_t frames[1024], due;
    *(volatile uint32_t *)0x5000100c = 1;       /* CMSDK timer 1: seen */
    if (paused) return;
    if (net_state() != NET_OFF) ce_pause();
    due = (uint32_t)((uint64_t)(ticks() - pauses * MS) * (CE_WAVE_RATE / 100) / (MS * 10)) - heard;
    if (due > 1024) { heard += due - 1024; due = 1024; }        /* as an output that ran dry */
    ce_wave_mix(frames, due);
    wav_out(frames, due * 4);
    wav_bytes += due * 4;
    heard += due;
}
static void sound_start(const char *program) {
    char name[200];
    strncpy(name, program, sizeof name - 5);
    strcat(name, ".wav");
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) };
    if (semihost(1, a) != ~0u) { a[1] = 5; wav = semihost(1, a); }
    wav_out((const uint32_t[11]){ 0 }, 44);      /* the header: at the end */
    *(volatile uint32_t *)0x50001008 = 4 * MS;  /* reload; on, with its interrupt */
    *(volatile uint32_t *)0x50001000 = 9;
    *(volatile uint8_t *)0xe000e404 = 0x80;     /* its priority: before the scheduler's, after faults */
    *(volatile uint32_t *)0xe000e100 = 1 << 4;
}
static void sound_end(void) {
    *(volatile uint32_t *)0x50001000 = 0;
    uint32_t h[11] = { 0x46464952, wav_bytes + 36, 0x45564157, 0x20746d66, 16, 2 << 16 | 1, CE_WAVE_RATE, CE_WAVE_RATE * 4, 16 << 16 | 4, 0x61746164, wav_bytes };
    uint32_t seek[2] = { wav, 0 };
    if (wav != ~0u) { semihost(0x0a, seek); wav_out(h, 44); semihost(2, &wav); }
}

/* ---- the card: 2 MB of memory. A file PROGRAM.img on the PC, if it is there, is its contents;
 * a larger one is the card itself. ---- */

static FATFS fs;
static uint32_t image, disk_bytes = DISK_BYTES;         /* that file */
static DRESULT direct(uint32_t op, const void *p, LBA_t at, UINT n) {
    uint32_t seek[2] = { image, (uint32_t)at * 512 }, a[3] = { image, (uint32_t)(uintptr_t)p, n * 512 };
    return semihost(0x0a, seek) == 0 && semihost(op, a) == 0 ? RES_OK : RES_ERROR;
}
DSTATUS disk_initialize(BYTE d) { return d ? STA_NOINIT : 0; }
DSTATUS disk_status(BYTE d) { return d ? STA_NOINIT : 0; }
DRESULT disk_read(BYTE d, BYTE *to, LBA_t at, UINT n) {
    (void)d;
    if (disk_bytes > DISK_BYTES) return direct(6, to, at, n);
    memcpy(to, (void *)(uintptr_t)(DISK + (uint32_t)at * 512), n * 512);
    return RES_OK;
}
DRESULT disk_write(BYTE d, const BYTE *from, LBA_t at, UINT n) {
    (void)d;
    if (disk_bytes > DISK_BYTES) return direct(5, from, at, n);
    memcpy((void *)(uintptr_t)(DISK + (uint32_t)at * 512), from, n * 512);
    return RES_OK;
}
DRESULT disk_ioctl(BYTE d, BYTE what, void *to) {
    (void)d;
    if (what == GET_SECTOR_COUNT) *(LBA_t *)to = disk_bytes / 512;
    if (what == GET_BLOCK_SIZE) *(DWORD *)to = 1;
    return RES_OK;
}
DWORD get_fattime(void) { return ce_fat_time(); }
void sdcard_led_tag(const void *f, const char *path) { (void)f; (void)path; }   /* murr's FatFs shows which card works */
void sdcard_led_untag(const void *f) { (void)f; }
void sdcard_led_set_active(const void *f) { (void)f; }
static void card_fill(const char *program) {
    static char list[64000], name[200], buf[4096];
    strncpy(name, program, sizeof name - 6);
    strcat(name, ".card");
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) }, f = semihost(1, a), r[3] = { f, (uint32_t)(uintptr_t)list, sizeof list - 1 }, n;
    if (f == ~0u) return;
    semihost(6, r);
    semihost(2, &f);
    f_mkdir("/PXA/Windows");
    for (char *s = strtok(list, "\n"); s; s = strtok(NULL, "\n")) {
        char *to = strchr(s, ' '), *last = strrchr(s, '/');
        FIL out;
        UINT put;
        if (to) *to++ = 0;
        else strcat(strcpy(to = name, "/PXA/"), last ? last + 1 : s);
        for (char *p = strchr(to + 1, '/'); p; p = strchr(p + 1, '/')) { *p = 0; f_mkdir(to); *p = '/'; }     /* its folders */
        a[0] = (uint32_t)(uintptr_t)s; a[2] = strlen(s);
        if ((f = semihost(1, a)) == ~0u || f_open(&out, to, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) { sayf("card: %s, %s\n", s, to); quit(2); }
        r[0] = f; r[1] = (uint32_t)(uintptr_t)buf; r[2] = sizeof buf;
        while ((n = sizeof buf - semihost(6, r))) f_write(&out, buf, n, &put);
        f_close(&out);
        semihost(2, &f);
    }
}
static void card_open(const char *program) {
    char name[200];
    memset((void *)(uintptr_t)DISK, 0, DISK_BYTES);
    strncpy(name, program, sizeof name - 5);
    strcat(name, ".img");
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 3, strlen(name) };     /* "r+b" */
    image = semihost(1, a);
    if (image != ~0u) {
        uint32_t r[3] = { image, DISK, DISK_BYTES }, bytes = semihost(0x0c, &image);
        if (bytes > DISK_BYTES) disk_bytes = bytes;
        else semihost(6, r);
    }
    if (f_mount(&fs, "", 1) != FR_OK) {
        MKFS_PARM how = { FM_ANY, 0, 0, 0, 0 };
        if (f_mkfs("", &how, (void *)(uintptr_t)(HEAP_LO), 65536) != FR_OK || f_mount(&fs, "", 1) != FR_OK) { sayf("no card\n"); quit(2); }
    }
    f_mkdir("/PXA");
    card_fill(program);
}
static void card_close(void) {
    f_mount(NULL, "", 0);
    if (image == ~0u) return;
    if (disk_bytes == DISK_BYTES) direct(5, (void *)(uintptr_t)DISK, 0, DISK_BYTES / 512);
    semihost(2, &image);
}

/* The program stands still for 5 ms, and the card is away: "pause" in FILE.input, or again and
 * again with PAUSE_EVERY */
static uint32_t n_paused;
void plat_paused(void) {
    uint32_t sp;
    __asm__ volatile("mrs %0, control" : "=r"(sp));
    if (sp & 2 || paused) { sayf("[pause] not on the main stack\n"); quit(5); }
    if (!away) { ce_net_poll(); return; }
    paused_at = plat_ticks();
    paused = true;
    away = false;
    ce_files_away();
    f_mount(NULL, "", 0);
    while (ticks() / MS - pauses - paused_at < 5) { }
    if (f_mount(&fs, "", 1) != FR_OK) { sayf("no card any more\n"); quit(2); }
    ce_files_back();
    pauses = ticks() / MS - paused_at;
    paused = false;
    n_paused++;
}

/* ---- the program's file ---- */

static bool file_read(void *f, uint32_t off, void *to, uint32_t n) {
    uint32_t h = (uint32_t)(uintptr_t)f, seek[2] = { h, off }, a[3] = { h, (uint32_t)(uintptr_t)to, n };
    return semihost(0x0a, seek) == 0 && semihost(6, a) == 0;
}

#ifdef XLAT_SWEEP
/* Translates every function that the program's .pdata lists and says what was left to the
 * interpreter: tests/run.sh sweep FILE */
static struct { uint32_t w, n; } left[64];
static uint32_t n_left;
void xlat_sweep_trap(uint32_t w) {
    n_left++;
    for (int i = 0; i < 64; i++) if (left[i].w == w || !left[i].n) { left[i].w = w; left[i].n++; return; }
}
static void sweep(const ce_module_t *m) {
    static uint8_t seen[1 << 16];               /* a function's words: 1 translated, 2 a literal */
    uint32_t fns = 0, thumb = 0, words = 0, literals = 0, t = ticks();
    for (uint32_t f = 0; f + 8 <= m->pdata_size; f += 8) {
        const uint32_t *p = (const uint32_t *)(uintptr_t)(m->host + m->pdata + f);
        uint32_t start = p[0], n = p[1] >> 8 & 0x3fffff;
        if (start && !(p[1] >> 30 & 1)) { thumb++; continue; }
        if (!start || n > sizeof seen) continue;
        const uint32_t *code = XLAT_PTR(const uint32_t, start), *gpc;
        memset(seen, 0, n);
        for (uint32_t i = 0; i < n; i++) if ((code[i] & 0x0f7f0000) == 0x051f0000) {
            uint32_t k = i + 2 + (code[i] >> 23 & 1 ? (code[i] & 0xfff) / 4 : -(code[i] & 0xfff) / 4);
            if (k < n && !seen[k]) { seen[k] = 2; literals++; }
        }
        for (uint32_t i = 0; i < n; i++) if (!seen[i]) {
            uint32_t k = xlat_sweep(start + i * 4, &gpc);
            seen[i] = 1;
            while (k--) if ((gpc[k] - start) / 4 < n && !seen[(gpc[k] - start) / 4]) seen[(gpc[k] - start) / 4] = 1;
        }
        fns++;
        words += n;
    }
    sayf("[sweep] %u functions, %u words, %u of them literals; %u instructions left to the interpreter; timer %u\n", fns, words, literals, n_left, ticks() - t);
    if (thumb) sayf("[sweep] %u functions of Thumb code left out\n", thumb);
    for (int i = 0; i < 64; i++) if (left[i].n) sayf("  %x %u\n", left[i].w, left[i].n);
}
#endif

static ce_fault_t fault;
static bool faults;
bool fault_ends(uint32_t *frame, uint32_t *r4_11, uint32_t exc) { return faults = ce_fault(frame, r4_11, exc, &fault); }
void undefined_ends(const xlat_regs_t *r, uint32_t w) { faults = true; ce_undefined(r, w, &fault); }

static WCHAR own[40];                           /* the file from the command line */
static bool card_read(void *f, uint32_t off, void *to, uint32_t n) { UINT got = 0; return f_lseek(f, off) == FR_OK && f_read(f, to, n, &got) == FR_OK && got == n; }
static void run(void *file, bool (*read)(void *, uint32_t, void *, uint32_t), const WCHAR *path, const WCHAR *args) {
    static uint32_t rom_block[CE_ROM_BLOCK / 4];
    ce_missing_init();
    ce_loader_t l = { CE_PROGRAM, file, read, plat_alloc, plat_free, rom, rom_write, rom_block };
    ce_module_t m;
    faults = false;
    memset((void *)(uintptr_t)FLASH_LO, 0xff, FLASH_HI - FLASH_LO);
    ce_error_t e = ce_load(&l, &m);
    if (e == CE_OK && m.rom) {                          /* the second time nothing is written */
        uint32_t n = rom_blocks;
        e = ce_load(&l, &m);
        sayf("[ce] %x bytes in flash, %u blocks written, then %u\n", m.rom, n, rom_blocks - n);
        if (rom_blocks != n || n != m.rom >> 16) quit(5);
    }
    rom_blocks = 0;
    if (read == card_read) f_close(file);
    uint32_t rom_sum = sum(m.host, m.host + m.rom);
    if (e == CE_OK) e = ce_process_init(&m, path, args);
    if (e != CE_OK) { sayf("cannot load: %u\n", e); quit(2); }
    sayf("[ce] at %x, for the program %x, %x bytes, entry %x, %u imports missing\n", m.host, m.base, m.size, m.entry, ce_missing_imports);
#ifdef XLAT_SWEEP
    sweep(&m);
    stats();
    quit(0);
#endif
    xlat_set_code(FLASH_LO, HEAP_HI);
    uint32_t stack_bytes = ce_stack_size(m.stack), stack = (uint32_t)(uintptr_t)plat_alloc(stack_bytes, 8);
    if (!stack) { say("no memory for the stack\n"); quit(2); }
    uint32_t code = ce_process_run(stack, stack + stack_bytes, 5);
    if (fault.caught) faults = false;
    if (faults) sayf("fault: address %x, cfsr %x, program at %x, r0 %x, sp %x\n", fault.address, fault.cfsr, fault.guest, fault.r[0], fault.r[13]);
    if (faults && fault.undefined) sayf("undefined instruction %x\n", fault.insn);
    char where[80];
    if (faults && ce_where(fault.guest, where, sizeof where)) sayf("that is %s\n", where);
    if (sum(m.host, m.host + m.rom) != rom_sum) { sayf("the flash was written to\n"); quit(5); }
    sayf("[ce] at most %u of %u KB in use\n", most >> 10, (HEAP_HI - HEAP_LO) >> 10);
    sayf("exit code %u\n", code);
}

int main(void) {
    const char *rest, *name = host_argument(&rest);
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) }, f = semihost(1, a);
    if (f == ~0u) { sayf("no %s\n", name); quit(2); }

    script_open(name);
    card_open(name);                                    /* it borrows the heap */
    heap_init();
    xlat_init(arena, sizeof arena);
    xlat_set_native((uint32_t)(uintptr_t)__code_start, (uint32_t)(uintptr_t)__code_end);
    static WCHAR args[200];
    ce_to_utf16(args, 200, rest ? rest : "one two");
    ce_files_init("/PXA/");
    ce_name_of(own, 40, "/PXA/test.exe");
    host_init();
    ce_clock_set("Dec 29 2026", "12:34:56");            /* host_init() has set the timer to 0 */
    sound_start(name);
    net_open_file(name);
    run((void *)(uintptr_t)f, file_read, own, args);
    for (const ce_start_t *s; (s = ce_next()); ) {      /* what it has started, and back */
        static FIL file;
        static char path[CE_PATH_BYTES];
        const bool back = !ce_wide_compare(s->path, own, ~0u), there = !back && ce_file_at(s->path, path) && f_open(&file, path, FA_READ) == FR_OK;
        char what[100], with[100];
        ce_to_utf8(what, sizeof what, s->path);
        ce_to_utf8(with, sizeof with, s->args);
        sayf("\n[next] %s %s\n", what, with);
        if (!back && !there) { say("it is not there\n"); continue; }
        heap_init();
        if (there && ce_is_cab(s->path)) { f_close(&file); sayf("installed: %u\n", ce_install(s->path)); continue; }
        xlat_set_low(0, 0, 0);
        xlat_clear_const();
        xlat_flush();
        run(back ? (void *)(uintptr_t)f : (void *)&file, back ? file_read : card_read, s->path, s->args);
    }
    sound_end();
    card_close();
    if (n_paused) sayf("[xlat] %u pauses\n", n_paused);
    extern uint32_t block_passed;
    if (block_passed) sayf("[xlat] %u copies went past the cache\n", block_passed);
    stats();
    quit(0);
}
