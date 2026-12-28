/*
 * pico-pxa: runs an A32 program (an ELF for qemu's semihosting) through the translator, on
 * a Cortex-M33 with an MPU: qemu-system-arm -M mps2-an505. The same ELF runs on qemu's own
 * PXA255 for the expected output (tests/run.sh).
 * SPDX-License-Identifier: MIT
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "xlat.h"

extern uint32_t semihost(uint32_t op, const void *arg);
extern char __code_start[], __code_end[];

#ifndef ARENA_KB
#define ARENA_KB 160
#endif
static uint8_t arena[ARENA_KB * 1024] __attribute__((aligned(8)));

#define IMAGE 0x80200000u           /* a fixed EXE goes here */
#define STACK 0x80f00000u

void *memcpy(void *d, const void *s, size_t n) { char *p = d; const char *q = s; while (n--) *p++ = *q++; return d; }
void *memset(void *d, int c, size_t n) { char *p = d; while (n--) *p++ = (char)c; return d; }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

static void say(const char *s) { semihost(4, s); }
static void sayf(const char *f, ...) {
    char b[200], *p = b;
    va_list a;
    va_start(a, f);
    for (; *f && p < b + 180; f++) {
        if (*f != '%') { *p++ = *f; continue; }
        f++;
        if (*f == 's') { const char *s = va_arg(a, const char *); while (*s && p < b + 180) *p++ = *s++; continue; }
        uint32_t v = va_arg(a, uint32_t), base = *f == 'x' ? 16 : 10;
        char d[12]; int n = 0;
        do { d[n++] = "0123456789abcdef"[v % base]; v /= base; } while (v || (base == 16 && n < 8));
        while (n) *p++ = d[--n];
    }
    va_end(a);
    *p = 0;
    say(b);
}
static void quit(uint32_t code) {
    uint32_t a[2] = { 0x20026, code };
    semihost(0x20, a);
    for (;;) { }
}

void xlat_undefined(const xlat_regs_t *r, uint32_t w) {
    sayf("\nundefined %x at %x\n", w, r->r[15]);
    for (int i = 0; i < 16; i++) sayf(" r%u=%x", (uint32_t)i, r->r[i]);
    say("\n");
    quit(3);
}

void fault_c(uint32_t *frame, uint32_t *r4_11, uint32_t exc) {
    volatile uint32_t *cfsr = (volatile uint32_t *)0xe000ed28;
    if (xlat_low_fault(frame, r4_11, exc)) { *cfsr = *cfsr; return; }
    sayf("\nfault: pc %x lr %x cfsr %x mmfar %x guest %x\n", frame[6], frame[5], *cfsr,
         *(volatile uint32_t *)0xe000ed34, xlat_guest_pc(frame[6]));
    sayf("r0 %x r1 %x r2 %x r3 %x r12 %x\n", frame[0], frame[1], frame[2], frame[3], frame[4]);
    quit(4);
}

/* ---- the program's semihosting calls ---- */

static uint32_t heap_base;
static void stats(void);

#ifdef TRAP_HIST
static struct { uint32_t w, n, pc; } hist[64];
void trap_hist(uint32_t w, uint32_t pc) {
    for (int i = 0; i < 64; i++) if (hist[i].w == w || !hist[i].n) { hist[i].w = w; hist[i].pc = pc; hist[i].n++; return; }
}
#endif

static bool swi(xlat_regs_t *r, uint32_t w) {
    if ((w & 0x0fffffff) != 0x0f123456) return false;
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

static uint32_t ticks(void) { return 0xffffffffu - *(volatile uint32_t *)0x50000004; }    /* CMSDK timer 0, 20 MHz */
static uint32_t t0;

static void stats(void) {
    xlat_stats_t *s = &xlat_stats;
    uint32_t t = ticks() - t0;
    sayf("\n[xlat] regions %u, guest %u insns -> host %u (1:1 %u), ", s->regions, s->guest_insns, s->host_insns, s->one_to_one);
    sayf("arena %u bytes (exits %u), flushes %u, links %u, ", s->host_bytes, s->exit_bytes, s->flushes, s->links);
    sayf("misses %u, traps %u, low traps %u, promoted %u, ", s->dispatch_miss, s->traps, s->low_traps, s->low_promoted);
    sayf("timer %u\n", t);
#ifdef TRAP_HIST
    for (int i = 0; i < 64; i++) if (hist[i].n > 20) sayf("[xlat] trap %x at %x: %u\n", hist[i].w, hist[i].pc, hist[i].n);
#endif
}

/* ---- ELF ---- */

int main(void) {
    static char cmd[256];
    uint32_t cl[2] = { (uint32_t)(uintptr_t)cmd, sizeof cmd };
    semihost(0x15, cl);
    const char *name = cmd;
    for (const char *p = cmd; *p; p++) if (*p == ' ') name = p + 1;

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

    /* MPU: ARMv8-M has no "no access" for privileged code, so the hole is what no region
     * covers, with the default map off. The firmware does the same (docs, 3.4). */
    static const uint32_t map[][2] = { { 0x10000000, 0x13ffffff }, { 0x40000000, 0x5fffffff }, { 0x80000000, 0x80ffffff } };
    volatile uint32_t *mpu = (volatile uint32_t *)0xe000ed90;
    *(volatile uint32_t *)0xe000edc0 = 0x44;            /* MAIR0: normal memory, not cached */
    for (uint32_t i = 0; i < 3; i++) {
        mpu[2] = i;                                     /* RNR */
        mpu[3] = map[i][0];                             /* RBAR: read and write, executable */
        mpu[4] = (map[i][1] & ~31u) | 1;                /* RLAR */
    }
    mpu[1] = 1;                                         /* CTRL: on, without the default map */
    __asm__ volatile("dsb\n\tisb");
    *(volatile uint32_t *)0xe000ed24 |= 7 << 16;        /* MemManage, BusFault, UsageFault on */
    xlat_trap_hook = swi;

    *(volatile uint32_t *)0x50000008 = 0xffffffff;      /* the timer: reload, value, on */
    *(volatile uint32_t *)0x50000004 = 0xffffffff;
    *(volatile uint32_t *)0x50000000 = 1;
    t0 = ticks();
    uint32_t args[4] = { 0, 0, 0, 0 };
    xlat_run(entry, STACK, args);
    stats();
    quit(0);
}
