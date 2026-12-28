/*
 * pico-pxa: speed of a CE program on the board, milliseconds for each kind of code.
 * In qemu (tests/run.sh exe bench.exe) a "millisecond" is a million host instructions.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;

void NKDbgPrintfW(const WCHAR *, ...);
DWORD GetTickCount(void);
void qsort(void *, unsigned, unsigned, int (*)(const void *, const void *));
void *memcpy(void *, const void *, unsigned);
double __muld(double, double);
int __dtoi(double);

static unsigned char bytes[65536];
static int numbers[2000];
static unsigned seed = 1;

static unsigned next(void) { return seed = seed * 69069 + 1; }

static unsigned __attribute__((noinline)) crc(const unsigned char *p, int n) {
    unsigned c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xedb88320 : c >> 1; }
    return ~c;
}
static int __attribute__((noinline)) fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int by_value(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static unsigned loops(void) { unsigned t = 0; for (int i = 0; i < 300; i++) { bytes[i]++; t += crc(bytes, 4096); } return t; }
static unsigned calls(void) { return fib(30); }
static unsigned scattered(void) {               /* reads and writes all over 64 KB of PSRAM */
    unsigned t = 0, s = 1;
    for (int i = 0; i < 1000000; i++) { s = s * 69069 + 1; t += bytes[s >> 16]++; }
    return t;
}
static unsigned sorting(void) {                 /* the API calls the program back */
    unsigned t = 0;
    for (int i = 0; i < 30; i++) {
        for (int k = 0; k < 2000; k++) numbers[k] = next() >> 8;
        qsort(numbers, 2000, sizeof *numbers, by_value);
        t += numbers[1000];
    }
    return t;
}
static unsigned floating(void) {                /* doubles: calls of COREDLL, as Microsoft's compiler makes them */
    double d = 1;
    for (int i = 0; i < 1000000; i++) d = __muld(d, 1.00001);
    return __dtoi(d);
}
static unsigned copying(void) {                 /* the API alone */
    for (int i = 0; i < 1000; i++) memcpy(bytes + 32768, bytes, 32768);
    return bytes[40000];
}

int WinMainCRTStartup(void) {
    static const struct { const WCHAR *name; unsigned (*run)(void); } tests[] = {
        { L"loops    ", loops }, { L"calls    ", calls }, { L"scattered", scattered },
        { L"sorting  ", sorting }, { L"doubles  ", floating }, { L"memcpy   ", copying },
    };
    for (unsigned i = 0; i < sizeof bytes; i++) bytes[i] = next() >> 24;
    for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
        DWORD t = GetTickCount();
        unsigned r = tests[i].run();
        t = GetTickCount() - t;
        NKDbgPrintfW(L"%s %5u ms, result %08x\r\n", tests[i].name, t, r);
    }
    return 0;
}
