/*
 * pico-pxa: a Windows CE console program for the loader's test. Declares by itself the few
 * things it needs of the SDK, with the layouts and macros that programs have compiled in.
 * SPDX-License-Identifier: MIT
 */
#include <stdarg.h>

typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;

void NKDbgPrintfW(const WCHAR *, ...);
int wsprintfW(WCHAR *, const WCHAR *, ...);
int wvsprintfW(WCHAR *, const WCHAR *, va_list);
int swprintf(WCHAR *, const WCHAR *, ...);
int sprintf(char *, const char *, ...);
unsigned wcslen(const WCHAR *);
WCHAR *wcscpy(WCHAR *, const WCHAR *);
WCHAR *wcscat(WCHAR *, const WCHAR *);
WCHAR *wcschr(const WCHAR *, int);
int _wcsicmp(const WCHAR *, const WCHAR *);
HANDLE LocalAlloc(unsigned, unsigned);
HANDLE LocalFree(HANDLE);
void *memset(void *, int, unsigned);
void *memcpy(void *, const void *, unsigned);
void qsort(void *, unsigned, unsigned, int (*)(const void *, const void *));
DWORD GetModuleFileNameW(HANDLE, WCHAR *, DWORD);
DWORD TlsCall(DWORD, DWORD);
int TlsSetValue(DWORD, void *);
void GetSystemInfo(void *);
void ExitThread(DWORD) __attribute__((noreturn));

#define KDATA 0xFFFFC800u                               /* PUserKData of kfuncs.h */
#define GetCurrentThreadId() (((volatile DWORD *)(KDATA + 4))[1])
#define TlsSlots (*(DWORD *volatile *)KDATA)

static const WCHAR *names[] = { L"delta", L"alpha", L"echo", L"bravo", L"charlie" };
static int compares;
static WCHAR buffer[128];                               /* .bss of a fixed EXE: a low address */

static int by_name(const void *a, const void *b) {
    compares++;                                         /* a global, inside a callback from native code */
    const WCHAR *x = *(const WCHAR *const *)a, *y = *(const WCHAR *const *)b;
    while (*x && *x == *y) x++, y++;
    return *x - *y;
}
static void log_line(const WCHAR *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    wvsprintfW(buffer, fmt, a);
    va_end(a);
    NKDbgPrintfW(L"%s\n", buffer);
}
static __attribute__((noinline)) unsigned long long factorial(int n) { return n < 2 ? 1 : n * factorial(n - 1); }
static __attribute__((noinline)) void deep(int n) { if (n) deep(n - 1); if (n == 0) ExitThread(7); }

int WinMain(HANDLE instance, HANDLE previous, WCHAR *cmdline, int show) {
    WCHAR path[64];
    log_line(L"instance %08x, previous %x, command line \"%s\", show %d", instance, previous, cmdline, show);
    GetModuleFileNameW(0, path, 64);
    log_line(L"path %s, %d characters", path, wcslen(path));

    qsort(names, 5, sizeof *names, by_name);
    path[0] = 0;
    for (int i = 0; i < 5; i++) { if (i) wcscat(path, L", "); wcscat(path, names[i]); }
    log_line(L"sorted: %s; compared: %s", path, compares > 5 ? L"yes" : L"no");

    unsigned char *p = LocalAlloc(0x40, 1000);
    unsigned sum = 0;
    for (int i = 0; i < 1000; i++) sum += p[i];
    memset(p, 3, 1000);
    for (int i = 0; i < 1000; i++) sum += p[i];
    LocalFree(p);
    char narrow[40];
    sprintf(narrow, "%5d|%-5d|%05d|%+d", sum, 42, -42, 7);
    log_line(L"narrow: %S, %c%c", narrow, L'o', L'k');

    /* 64-bit and floating point arguments start at any word: Microsoft's convention */
    log_line(L"20! = %I64u", factorial(20));
    WCHAR s[80];
    swprintf(s, L"%d %.4f %d %e", 1, 22.0 / 7.0, 2, 1.5e-3);
    log_line(L"floats: %s", s);

    DWORD slot = TlsCall(0, 0);
    TlsSetValue(slot, (void *)0x1234);
    log_line(L"thread %x, its slot holds %x", GetCurrentThreadId(), TlsSlots[slot]);
    log_line(L"case: %d, found at %d", _wcsicmp(L"Привет", L"ПРИВЕТ"), wcschr(names[1], L'v') - names[1]);

    GetSystemInfo(buffer);                              /* not implemented: says so and returns 0 */
    deep(10);
    return 1;
}

/* The entry point has WinMain's arguments on CE */
void WinMainCRTStartup(HANDLE instance, HANDLE previous, WCHAR *cmdline, int show) {
    ExitThread(WinMain(instance, previous, cmdline, show));
}
