/* pico-pxa: tests/run.sh bench. N rounds of calls, loops, bytes, soft floating point.
 * SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>

static unsigned char bytes[4096];
static int numbers[2000];

static unsigned crc(const unsigned char *p, int n) {
    unsigned c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xedb88320 : c >> 1; }
    return ~c;
}
static int by_value(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

int main(void) {
    unsigned s = 1, t = 0;
    for (int i = 0; i < 4096; i++) bytes[i] = (s = s * 69069 + 1) >> 24;
    for (int i = 0; i < N; i++) {
        t += crc(bytes, 4096);
        for (int k = 0; k < 2000; k++) numbers[k] = (s = s * 69069 + 1) >> 8;
        qsort(numbers, 2000, sizeof *numbers, by_value);
        t += numbers[5] + fib(18);
        for (int k = 0; k < 4096; k++) bytes[k] = (bytes[k] * 77 + bytes[(k * 7) & 4095]) >> 1;
        double d = t;
        t ^= (unsigned)((d * 1.5 + 3) / 7);
    }
    printf("%08x\n", t);
    return 0;
}
