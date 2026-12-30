/*
 * pico-pxa: an ordinary C program for the translator: calls through pointers, switches,
 * recursion, 64-bit and floating-point library code, printf, setjmp, big frames.
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct node { struct node *next; int v; };
static struct node head = { &head, 0 };         /* data that points into the image itself */
static const char *const names[] = { "zero", "one", "two", "three", "four", "five" };

static uint32_t crc(const void *p, size_t n) {
    const uint8_t *b = p;
    uint32_t c = ~0u;
    while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0); }
    return ~c;
}
static int by_value(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static int calc(int op, int a, int b) {
    switch (op) {
    case 0: return a + b;
    case 1: return a - b;
    case 2: return a * b;
    case 3: return b ? a / b : 0;
    case 4: return b ? a % b : 0;
    case 5: return a << (b & 31);
    case 6: return a >> (b & 31);
    case 7: return (int)((uint32_t)a >> (b & 31));
    case 8: return a ^ b;
    case 9: return (int)strlen(names[(uint32_t)(a ^ b) % 6]);
    default: return -op;
    }
}
static jmp_buf jb;
static int deep(int n) {
    volatile int pad[8];
    pad[n & 7] = n;
    if (n == 0) longjmp(jb, 42);
    return n < 0 ? 0 : deep(n - 1) + pad[n & 7];
}

static void matrix(void) {
    static double m[12][12], r[12][12];
    for (int i = 0; i < 12; i++) for (int j = 0; j < 12; j++) m[i][j] = sin(i * 12 + j) + (i == j);
    memcpy(r, m, sizeof r);
    for (int k = 0; k < 4; k++) {
        static double t[12][12];
        for (int i = 0; i < 12; i++) for (int j = 0; j < 12; j++) {
            double s = 0;
            for (int l = 0; l < 12; l++) s += r[i][l] * m[l][j];
            t[i][j] = s;
        }
        memcpy(r, t, sizeof r);
    }
    printf("matrix %.12g %.12g %.12g\n", r[0][0], r[3][7], r[11][11]);
}

/* A loop further from the region's beginning than its instructions are long. Until v0.90 it was no entry: the second
 * round had the constants of the first. In ARM and in Thumb code: 1 + 10 + 100 + 1000. */
int far_arm(void), far_thumb(void);
#define FAR(name, mode, skip, nops) __asm__(".syntax unified\n .text\n .balign 4\n " mode "\n .type " name ", %function\n .global " name "\n" name ":\n" \
    " b 1f\n .space " skip "\n1: .rept " nops "\n mov r8, r8\n .endr\n ldr r1, 5f\n movs r0, #0\n movs r2, #4\n2: ldr r3, [r1]\n adds r1, r1, #4\n" \
    " adds r0, r0, r3\n subs r2, r2, #1\n bne 2b\n bx lr\n .balign 4\n5: .word 6f\n6: .word 1, 10, 100, 1000\n");
FAR("far_arm", ".arm", "200", "14")
FAR("far_thumb", ".thumb\n .thumb_func", "100", "14")
#ifdef __thumb__
__asm__(".thumb");
#else
__asm__(".arm");
#endif

int main(void) {
    static int a[2000];
    uint32_t x = 1;
    for (int i = 0; i < 2000; i++) { x = x * 1103515245u + 12345u; a[i] = (int)(x >> 8) - 0x800000; }
    printf("crc %08x\n", (unsigned)crc(a, sizeof a));
    qsort(a, 2000, sizeof a[0], by_value);
    printf("sorted %08x %d %d\n", (unsigned)crc(a, sizeof a), a[0], a[1999]);
    printf("fib %d\n", fib(20));

    unsigned h = 0;
    for (int op = 0; op < 12; op++) for (int i = 0; i < 200; i++) h = h * 31 + (unsigned)calc(op, a[i * 7], a[i * 5 + 3] >> 12);
    printf("calc %08x\n", h);

    for (int i = 1; i <= 50; i++) { struct node *n = malloc(sizeof *n); n->v = i * i; n->next = head.next; head.next = n; }
    int sum = 0;
    for (struct node *n = head.next; n != &head; n = n->next) sum += n->v;
    printf("list %d\n", sum);

    int64_t q = 1;
    for (int i = 1; i < 21; i++) q *= i;
    printf("20! = %lld, / 1e9+7 = %lld, %% = %lld\n", (long long)q, (long long)(q / 1000000007), (long long)(q % 1000000007));
    matrix();
    printf("%s %5d|%-8s|%08lx|%c|%e\n", names[3], -42, "ab", 0xbeefUL, 'z', 1.0 / 3);

    int j = setjmp(jb);
    if (!j) j = deep(30);
    printf("longjmp %d\n", j);

    char s[64];
    strcpy(s, "translate me");
    for (char *p = s; *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
    memmove(s + 3, s, strlen(s) + 1);
    printf("%s %d %d\n", s, atoi("-1234"), memcmp(s, "TRA", 3));
    printf("loops %d %d\n", far_arm(), far_thumb());
    return 0;
}
