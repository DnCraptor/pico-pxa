/*
 * pico-pxa: runs an ARM or Thumb program (an ELF for qemu's semihosting) through the translator, on
 * a Cortex-M33. The same ELF runs on qemu's own
 * PXA255 for the expected output (tests/run.sh).
 * SPDX-License-Identifier: MIT
 */
#include "host.h"

static uint8_t arena[ARENA_KB * 1024] __attribute__((aligned(8)));

/* ---- the program's semihosting calls ---- */

static uint32_t heap_base;

static bool swi(xlat_regs_t *r, uint32_t w) {
    if ((w & 0x0fffffff) != 0x0f123456 && !(w == 0xef0000ab && r->r[15] & 1)) return false;      /* SWI 0xab in Thumb code */
    uint32_t op = r->r[0], *p = XLAT_PTR(uint32_t, r->r[1]), a[4];
    switch (op) {
    case 0x01: case 0x05: case 0x06:                    /* OPEN, WRITE, READ: a pointer in the block */
        a[0] = op == 1 ? xlat_map(p[0]) : p[0]; a[1] = op == 1 ? p[1] : xlat_map(p[1]); a[2] = p[2];
        r->r[0] = semihost(op, a);
        return true;
    case 0x04: r->r[0] = semihost(op, p); return true;
    case 0x16: {                                        /* HEAPINFO */
        uint32_t *b = XLAT_PTR(uint32_t, p[0]);
        b[0] = heap_base; b[1] = STACK - 0x100000; b[2] = STACK; b[3] = STACK - 0x100000;
        return true;
    }
    case 0x18: case 0x20: stats(); quit(op == 0x18 && r->r[1] == 0x20026 ? 0 : op == 0x20 && !p[1] ? 0 : 1); return true;
    case 0x11: case 0x10: r->r[0] = 0; return true;     /* TIME, CLOCK: the same everywhere */
    default: r->r[0] = semihost(op, p); return true;
    }
}

/* ---- ELF ---- */

int main(void) {
    const char *name = host_argument(NULL);
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) }, f = semihost(1, a);
    if (f == ~0u) { sayf("no %s\n", name); quit(2); }
    uint8_t *file = (uint8_t *)0x80800000u;
    a[0] = f; a[1] = (uint32_t)(uintptr_t)file; a[2] = 0x400000;
    semihost(6, a);
    uint32_t *eh = (uint32_t *)(void *)file, entry = eh[6], phoff = eh[7], phn = ((uint16_t *)(void *)file)[22];
    if (eh[0] != 0x464c457f) { say("not an ELF\n"); quit(2); }

    xlat_init(arena, sizeof arena);
    xlat_set_native((uint32_t)(uintptr_t)__code_start, (uint32_t)(uintptr_t)__code_end);
    uint32_t lo = 0xffffffff, hi = 0;
    for (uint32_t i = 0; i < phn; i++) {
        uint32_t *ph = (uint32_t *)(void *)(file + phoff + i * 32);
        if (ph[0] != 1) continue;
        if (ph[2] < lo) lo = ph[2];
        if (ph[2] + ph[5] > hi) hi = ph[2] + ph[5];
    }
    lo &= ~0xffffu;
    if (lo < 0x02000000) {
        hi += 0x40000;                                  /* newlib's sbrk() starts at the end of .bss */
        xlat_set_low(lo, (hi + 0xfff) & ~0xfffu, IMAGE);
        heap_base = IMAGE + ((hi - lo + 0xffff) & ~0xffffu);
    } else heap_base = (hi + 0xffff) & ~0xffffu;
    for (uint32_t i = 0; i < phn; i++) {
        uint32_t *ph = (uint32_t *)(void *)(file + phoff + i * 32);
        if (ph[0] != 1) continue;
        memcpy(XLAT_PTR(void, ph[2]), file + ph[1], ph[4]);
        memset(XLAT_PTR(char, ph[2] + ph[4]), 0, ph[5] - ph[4]);
        if (!(ph[6] & 2)) xlat_add_const(xlat_map(ph[2]), xlat_map(ph[2]) + ph[4]);
    }

    xlat_trap_hook = swi;
    host_init();
    uint32_t args[4] = { 0, 0, 0, 0 };
    xlat_run(entry, STACK, args);
    stats();
    quit(0);
}
