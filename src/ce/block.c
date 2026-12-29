/*
 * pico-pxa: copying and filling large blocks of PSRAM past the XIP cache.
 * SPDX-License-Identifier: MIT
 *
 * A store that misses the cache reads its line (8 bytes) first and mostly pushes out one that has
 * to be written, so copying 32 KB through the cache went at 10 MB/s on the board. Here the block's
 * lines are dropped from the cache and written at the uncached address. The way is murm386's
 * (src/xrip386/past_cache.h), as are the prices, in clocks at 504 MHz: a line written in order
 * through the cache 207, past it 62, dropped 5.
 */
#include <string.h>

#include "ce.h"

#ifndef BLOCK_TEST
#define IN_PSRAM(p) ((uintptr_t)(p) >> 24 == 0x11)
#define PAST(p) ((uintptr_t)(p) + 0x04000000u)                              /* XIP_NOCACHE_NOALLOC */
#define DROP(p) (*(volatile uint8_t *)((uintptr_t)(p) + 0x08000002u) = 0)   /* XIP_MAINTENANCE; 2: invalidate by address */
#define IN_SRAM __attribute__((noinline, section(".time_critical.block")))  /* code in flash would share the cache and the bus */
#else                                           /* under qemu: a dropped line is lost */
#define IN_PSRAM(p) ((uintptr_t)(p) >> 31)
#define PAST(p) ((uintptr_t)(p))
#define DROP(p) (((volatile uint32_t *)((uintptr_t)(p) & ~7u))[0] = ((volatile uint32_t *)((uintptr_t)(p) & ~7u))[1] = 0xdeadbeef)
#define IN_SRAM __attribute__((noinline))
#endif

typedef uint32_t __attribute__((aligned(1))) word_t;    /* LDR takes any address */
enum { LARGE = 2048 };                          /* less stays in the cache, where the program may want it next */

/* Whole lines only: the cache may hold the bytes next to the block. */
static __attribute__((always_inline)) inline void drop(uintptr_t d, uint32_t n) {
    for (uintptr_t end = d + n; d != end; d += 8) DROP(d);
    __asm__ volatile("dmb" ::: "memory");
}

/* The two may overlap. */
void IN_SRAM ce_copy(void *to, const void *from, uint32_t n) {
    static uint32_t part[64];                   /* in SRAM: long runs of reads, then of writes */
    static bool taken;                          /* by a thread that was preempted here */
    uint8_t *d = to;
    const uint8_t *s = from;
    if (n < LARGE || !IN_PSRAM(d) || (uintptr_t)s - (uintptr_t)d < n + 8 || (uintptr_t)d - (uintptr_t)s < n + 8 ||
        __atomic_exchange_n(&taken, true, __ATOMIC_ACQUIRE)) {
        memmove(d, s, n);
        return;
    }
    uint32_t head = -(uintptr_t)d & 7, lines = (n - head) & ~7u, tail = n - head - lines;
    memmove(d, s, head);
    memmove(d + head + lines, s + head + lines, tail);
    s += head;
    drop((uintptr_t)d + head, lines);
    for (volatile uint32_t *out = (volatile uint32_t *)PAST(d + head); lines;) {
        uint32_t k = lines < sizeof part ? lines : sizeof part;
        const volatile word_t *in = (const volatile word_t *)s;
        for (uint32_t i = 0; i < k / 4; i += 2) { part[i] = in[i]; part[i + 1] = in[i + 1]; }
        for (uint32_t i = 0; i < k / 4; i += 2) { out[i] = part[i]; out[i + 1] = part[i + 1]; }
        out += k / 4;
        s += k;
        lines -= k;
    }
    __asm__ volatile("dmb" ::: "memory");
    __atomic_store_n(&taken, false, __ATOMIC_RELEASE);
}

void IN_SRAM ce_fill(void *to, uint32_t c, uint32_t n) {
    uint8_t *d = to;
    if (n < LARGE || !IN_PSRAM(d)) { memset(d, (int)c, n); return; }
    uint32_t head = -(uintptr_t)d & 7, lines = (n - head) & ~7u, word = (c & 0xff) * 0x01010101u;
    memset(d, (int)c, head);
    memset(d + head + lines, (int)c, n - head - lines);
    drop((uintptr_t)d + head, lines);
    for (volatile uint32_t *out = (volatile uint32_t *)PAST(d + head), *end = out + lines / 4; out != end; out += 2) { out[0] = word; out[1] = word; }
    __asm__ volatile("dmb" ::: "memory");
}
