/*
 * pico-pxa: what the test programs share: qemu's semihosting, the MPU map, faults, the timer.
 * Runs on a Cortex-M33 with an MPU: qemu-system-arm -M mps2-an505.
 * SPDX-License-Identifier: MIT
 */
#include "host.h"

#include <stdarg.h>

void say(const char *s) { semihost(4, s); }
void sayf(const char *f, ...) {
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
void quit(uint32_t code) {
    uint32_t a[2] = { 0x20026, code };
    semihost(0x20, a);
    for (;;) { }
}

/* ce.c ends the program, elf.c the test */
bool __attribute__((weak)) fault_ends(uint32_t *frame, uint32_t *r4_11, uint32_t exc) { (void)frame; (void)r4_11; (void)exc; return false; }
void __attribute__((weak)) undefined_ends(const xlat_regs_t *r, uint32_t w) { (void)r; (void)w; }

void xlat_undefined(const xlat_regs_t *r, uint32_t w) {
    if (!r) { sayf("\nno room for the function at %x\n", w); quit(3); }
    undefined_ends(r, w);
    sayf("\nundefined %x at %x\n", w, r->r[15]);
    for (int i = 0; i < 16; i++) sayf(" r%u=%x", (uint32_t)i, r->r[i]);
    say("\n");
    quit(3);
}

void fault_c(uint32_t *frame, uint32_t *r4_11, uint32_t exc) {
    volatile uint32_t *cfsr = (volatile uint32_t *)0xe000ed28;
    if ((*cfsr & 2 && xlat_low_fault(frame, r4_11, exc)) || fault_ends(frame, r4_11, exc)) { *cfsr = *cfsr; return; }
    sayf("\nfault: pc %x lr %x cfsr %x mmfar %x guest %x\n", frame[6], frame[5], *cfsr,
         *(volatile uint32_t *)0xe000ed34, xlat_guest_pc(frame[6]));
    sayf("r0 %x r1 %x r2 %x r3 %x r12 %x\n", frame[0], frame[1], frame[2], frame[3], frame[4]);
    quit(4);
}

#ifdef TRAP_HIST
static struct { uint32_t w, n, pc; } hist[64];
void trap_hist(uint32_t w, uint32_t pc) {
    for (int i = 0; i < 64; i++) if (hist[i].w == w || !hist[i].n) { hist[i].w = w; hist[i].pc = pc; hist[i].n++; return; }
}
#endif

uint32_t ticks(void) { return 0xffffffffu - *(volatile uint32_t *)0x50000004; }    /* CMSDK timer 0, 20 MHz */
static uint32_t t0;

void stats(void) {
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

void host_init(void) {
    /* MPU: ARMv8-M has no "no access" for privileged code, so the hole is what no region
     * covers, with the default map off. The firmware does the same (docs, 3.4). */
    static const uint32_t map[][2] = { { 0x10000000, 0x13ffffff }, { 0x38000000, 0x383fffff }, { 0x40000000, 0x5fffffff }, { 0x80000000, 0x80ffffff } };
    volatile uint32_t *mpu = (volatile uint32_t *)0xe000ed90;
    *(volatile uint32_t *)0xe000edc0 = 0x44;            /* MAIR0: normal memory, not cached */
    for (uint32_t i = 0; i < 4; i++) {
        mpu[2] = i;                                     /* RNR */
        mpu[3] = map[i][0];                             /* RBAR: read and write, executable */
        mpu[4] = (map[i][1] & ~31u) | 1;                /* RLAR */
    }
    mpu[1] = 1;                                         /* CTRL: on, without the default map */
    __asm__ volatile("dsb\n\tisb");
    *(volatile uint32_t *)0xe000ed24 |= 7 << 16;        /* MemManage, BusFault, UsageFault on */
    *(volatile uint32_t *)0x50000008 = 0xffffffff;      /* the timer: reload, value, on */
    *(volatile uint32_t *)0x50000004 = 0xffffffff;
    *(volatile uint32_t *)0x50000000 = 1;
    t0 = ticks();
}

const char *host_argument(const char **rest) {
    static char cmd[512];
    uint32_t cl[2] = { (uint32_t)(uintptr_t)cmd, sizeof cmd };
    semihost(0x15, cl);
    char *name = strchr(cmd, ' ') + 1, *end = strchr(name, ' ');     /* "x NAME ..." */
    if (end) *end++ = 0;
    if (rest) *rest = end;
    return name;
}

/* What newlib's snprintf pulls in; a heap for doubles is all that it uses */
int _close(int f), _fstat(int f, void *st), _isatty(int f), _lseek(int f, int at, int how), _read(int f, void *p, int n);
int _write(int f, const void *p, int n), _getpid(void), _kill(int pid, int sig);
int _close(int f) { (void)f; return -1; }
int _fstat(int f, void *st) { (void)f; (void)st; return -1; }
int _isatty(int f) { (void)f; return 0; }
int _lseek(int f, int at, int how) { (void)f; (void)at; (void)how; return -1; }
int _read(int f, void *p, int n) { (void)f; (void)p; (void)n; return -1; }
int _write(int f, const void *p, int n) { (void)f; (void)p; return n; }
void __attribute__((noreturn)) _exit(int code);
void _exit(int code) { quit((uint32_t)code); }
int _getpid(void) { return 1; }
int _kill(int pid, int sig) { (void)pid; (void)sig; return -1; }
void *_sbrk(ptrdiff_t n);
void *_sbrk(ptrdiff_t n) {
    static char heap[16384], *at = heap;
    if (n > heap + sizeof heap - at) return (void *)-1;
    at += n;
    return at - n;
}
