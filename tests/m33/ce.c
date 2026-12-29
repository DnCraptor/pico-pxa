/*
 * pico-pxa: runs a Windows CE program (an ARM PE file) with the native API of src/ce, on a
 * Cortex-M33. The debug port is the console.
 * SPDX-License-Identifier: MIT
 */
#include "host.h"
#include "ce.h"
#include "ff.h"
#include "diskio.h"

static uint8_t arena[ARENA_KB * 1024] __attribute__((aligned(8)));

/* ---- the platform ---- */

/* First fit over the "PSRAM"; a block: its size with the header, bit 0: taken, and its user's */
#define HEAP_LO 0x80100000u
#define HEAP_HI (HEAP_LO + 8092 * 1024u)    /* as much as on the board */
#define DISK 0x80d00000u
#define DISK_BYTES 0x200000u
typedef struct { uint32_t size, want; } block_t;

static void heap_init(void) { *(block_t *)HEAP_LO = (block_t){ HEAP_HI - HEAP_LO, 0 }; }
void *plat_alloc(uint32_t n, uint32_t align) {
    uint32_t need = ((n + 7) & ~7u) + sizeof(block_t);
    if (n > HEAP_HI - HEAP_LO) return NULL;
    if (align < 8) align = 8;
    for (uint32_t p = HEAP_LO; p < HEAP_HI;) {
        block_t *b = (block_t *)(uintptr_t)p;
        uint32_t size = b->size & ~1u;
        if (!(b->size & 1)) {
            for (block_t *k; p + size < HEAP_HI && !((k = (block_t *)(uintptr_t)(p + size))->size & 1);) size += k->size;
            b->size = size;
            uint32_t at = ((p + sizeof *b + align - 1) & ~(align - 1)) - sizeof *b;
            if (at - p + need <= size) {
                if (at != p) { b->size = at - p; b = (block_t *)(uintptr_t)at; size -= at - p; }
                if (size - need >= 16) { ((block_t *)(uintptr_t)(at + need))->size = size - need; size = need; }
                *b = (block_t){ size | 1, n };
                return b + 1;
            }
        }
        p += size;
    }
    return NULL;
}
static block_t *block(const void *p) {
    block_t *b = (block_t *)(uintptr_t)p - 1;
    if ((uintptr_t)p < HEAP_LO || (uintptr_t)p >= HEAP_HI || !(b->size & 1)) { sayf("heap: %x is not a block\n", (uint32_t)(uintptr_t)p); quit(5); }
    return b;
}
void plat_free(void *p) { block(p)->size &= ~1u; }
uint32_t plat_size(const void *p) { return block(p)->want; }
uint32_t plat_memory(uint32_t *left) {
    *left = 0;
    for (uint32_t p = HEAP_LO, n; p < HEAP_HI; p += n & ~1u) { n = ((block_t *)(uintptr_t)p)->size; if (!(n & 1)) *left += n; }
    return HEAP_HI - HEAP_LO;
}
void plat_debug(const char *s) { say(s); }
#ifndef MS                                              /* clocks (50 instructions each) in a "millisecond" */
#define MS 20000
#endif
uint32_t plat_ticks(void) { return ticks() / MS; }
uint32_t plat_tick_clocks(void) { return MS; }

/* ---- the card: 2 MB of memory. A file PROGRAM.img on the PC, if it is there, is its contents. ---- */

static uint32_t image;                                  /* that file */
DSTATUS disk_initialize(BYTE d) { return d ? STA_NOINIT : 0; }
DSTATUS disk_status(BYTE d) { return d ? STA_NOINIT : 0; }
DRESULT disk_read(BYTE d, BYTE *to, LBA_t at, UINT n) { (void)d; memcpy(to, (void *)(uintptr_t)(DISK + (uint32_t)at * 512), n * 512); return RES_OK; }
DRESULT disk_write(BYTE d, const BYTE *from, LBA_t at, UINT n) { (void)d; memcpy((void *)(uintptr_t)(DISK + (uint32_t)at * 512), from, n * 512); return RES_OK; }
DRESULT disk_ioctl(BYTE d, BYTE what, void *to) {
    (void)d;
    if (what == GET_SECTOR_COUNT) *(LBA_t *)to = DISK_BYTES / 512;
    if (what == GET_BLOCK_SIZE) *(DWORD *)to = 1;
    return RES_OK;
}
DWORD get_fattime(void) { return ce_fat_time(); }
void sdcard_led_tag(const void *f, const char *path) { (void)f; (void)path; }   /* murr's FatFs shows which card works */
void sdcard_led_untag(const void *f) { (void)f; }
void sdcard_led_set_active(const void *f) { (void)f; }
static void card_open(const char *program) {
    static FATFS fs;
    char name[200];
    memset((void *)(uintptr_t)DISK, 0, DISK_BYTES);
    strncpy(name, program, sizeof name - 5);
    strcat(name, ".img");
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 3, strlen(name) };     /* "r+b" */
    image = semihost(1, a);
    if (image != ~0u) { uint32_t r[3] = { image, DISK, DISK_BYTES }; semihost(6, r); }
    if (f_mount(&fs, "", 1) != FR_OK) {
        MKFS_PARM how = { FM_ANY, 0, 0, 0, 0 };
        if (f_mkfs("", &how, (void *)(uintptr_t)(HEAP_LO), 65536) != FR_OK || f_mount(&fs, "", 1) != FR_OK) { sayf("no card\n"); quit(2); }
    }
    f_mkdir("/PXA");
}
static void card_close(void) {
    f_mount(NULL, "", 0);
    if (image == ~0u) return;
    uint32_t seek[2] = { image, 0 }, w[3] = { image, DISK, DISK_BYTES };
    semihost(0x0a, seek);
    semihost(5, w);
    semihost(2, &image);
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
    uint32_t fns = 0, words = 0, literals = 0, t = ticks();
    for (uint32_t f = 0; f + 8 <= m->pdata_size; f += 8) {
        const uint32_t *p = (const uint32_t *)(uintptr_t)(m->host + m->pdata + f);
        uint32_t start = p[0], n = p[1] >> 8 & 0x3fffff;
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
    for (int i = 0; i < 64; i++) if (left[i].n) sayf("  %x %u\n", left[i].w, left[i].n);
}
#endif

static ce_fault_t fault;
static bool faults;
bool fault_ends(uint32_t *frame, uint32_t *r4_11, uint32_t exc) { return faults = ce_fault(frame, r4_11, exc, &fault); }
void undefined_ends(void) { xlat_exit((uint32_t)CE_ILLEGAL_INSTRUCTION); }

int main(void) {
    const char *rest, *name = host_argument(&rest);
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) }, f = semihost(1, a);
    if (f == ~0u) { sayf("no %s\n", name); quit(2); }

    card_open(name);                                    /* it borrows the heap */
    heap_init();
    xlat_init(arena, sizeof arena);
    xlat_set_native((uint32_t)(uintptr_t)__code_start, (uint32_t)(uintptr_t)__code_end);
    ce_missing_init();
    ce_loader_t l = { (void *)(uintptr_t)f, file_read, plat_alloc, plat_free, ce_import };
    ce_module_t m;
    ce_error_t e = ce_load(&l, &m);
    if (e != CE_OK) { sayf("cannot load: %u\n", e); quit(2); }
    sayf("[ce] at %x, for the program %x, %x bytes, entry %x, %u imports missing\n", m.host, m.base, m.size, m.entry, ce_missing_imports);

    static WCHAR args[200];
    ce_to_utf16(args, 200, rest ? rest : "one two");
    WCHAR path[40];
    ce_files_init("/PXA/");
    ce_name_of(path, 40, "/PXA/test.exe");
    ce_clock_set("Dec 29 2026", "12:34:56");
    ce_process_init(&m, path, args);
    host_init();
#ifdef XLAT_SWEEP
    sweep(&m);
    stats();
    quit(0);
#endif
    xlat_set_code(HEAP_LO, HEAP_HI);
    uint32_t stack_bytes = ce_stack_size(m.stack), stack = (uint32_t)(uintptr_t)plat_alloc(stack_bytes, 8);
    if (!stack) { say("no memory for the stack\n"); quit(2); }
    uint32_t code = ce_process_run(stack, stack + stack_bytes, args, 5);
    if (faults) sayf("fault: address %x, cfsr %x, program at %x, r0 %x, sp %x\n", fault.address, fault.cfsr, fault.guest, fault.r[0], fault.r[13]);
    card_close();
    sayf("exit code %u\n", code);
    extern uint32_t block_passed;
    if (block_passed) sayf("[xlat] %u copies went past the cache\n", block_passed);
    stats();
    quit(0);
}
