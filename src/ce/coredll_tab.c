/*
 * pico-pxa: from an import of COREDLL.dll to a native function.
 * SPDX-License-Identifier: MIT
 *
 * coredll_ord.h names every known export. One that is implemented is a function ce_<name>
 * somewhere; the others are weak symbols that stay 0. Such an import gets one of the numbered
 * stubs, so that a program starts and says what it would have needed.
 */
#include <stdio.h>
#include <string.h>

#include "ce.h"

#define ORD(n, name) extern void ce_##name(void) __attribute__((weak));
#include "coredll_ord.h"
#undef ORD

static const struct { uint16_t ordinal; void (*fn)(void); const char *name; } exports[] = {
#define ORD(n, name) { n, ce_##name, #name },
#include "coredll_ord.h"
#undef ORD
};
#define N_EXPORTS (sizeof exports / sizeof *exports)

/* Implemented, but the ordinal is not known: found by name only */
#define NAMES(X) X(strtoul) X(abs) X(vswprintf) X(strspn) X(wcsspn) X(wcscspn) X(wcstoul) \
    X(_ltoa) X(_ultoa) X(_ultow) X(setvbuf) X(GetStoreInformation) X(RegFlushKey) \
    X(OpenEventW) X(TryEnterCriticalSection) X(CeSetThreadPriority) X(CeGetThreadPriority) \
    X(CeSetThreadQuantum) X(CeGetThreadQuantum) X(InterlockedIncrement) X(InterlockedDecrement) \
    X(InterlockedExchange) X(InterlockedExchangeAdd) X(InterlockedTestExchange) \
    X(GetProcAddressA) X(LoadLibraryExW) X(keybd_event) X(mouse_event) X(SendInput) X(GetMessageTime) X(InSendMessage) \
    X(InvalidateRgn) X(ValidateRgn) X(MapVirtualKeyW) X(SendMessageTimeout) X(SetBitmapBits) X(SetDIBitsToDevice) X(GetCharWidth32) X(TransparentImage) \
    X(acos) X(asin) X(atan) X(fmod) X(ldexp) X(ceil) X(fabs) X(sinh) X(cosh) X(tanh) X(strtod) X(atof)
#define X(name) extern void ce_##name(void) __attribute__((weak));
NAMES(X)
#undef X
static const struct { void (*fn)(void); const char *name; } by_name[] = {
#define X(name) { ce_##name, #name },
NAMES(X)
#undef X
};

/* ---- what is missing ---- */

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
#define STUBS 512
uint32_t ce_missing_imports;
static struct { const char *name; uint16_t ordinal; char dll[14]; } missing[STUBS] CE_COLD_BSS;     /* the name is in the image */

extern char ce_stubs[];
__asm__(
    ".syntax unified\n"
    ".section .text.ce_stubs, \"ax\", %progbits\n"
    ".balign 4\n .thumb_func\n .type ce_stubs, %function\n ce_stubs:\n"
    ".rept 512\n"
    " push {r3, lr}\n"              /* 6 bytes each: lr then says which one it was */
    " bl ce_missing_common\n"
    ".endr\n"
    ".thumb_func\n .type ce_missing_common, %function\n ce_missing_common:\n"
    " mov r3, lr\n"
    " ldr r2, [sp, #4]\n"
    " bl ce_missing_c\n"
    " pop {r3, pc}\n"
    ".previous\n");

uint32_t __attribute__((used)) ce_missing_c(uint32_t a0, uint32_t a1, uint32_t back, uint32_t lr) {
    uint32_t i = (lr - ((uint32_t)(uintptr_t)ce_stubs & ~1u)) / 6 - 1;
    char s[100];
    (void)back;
    if (missing[i].name) snprintf(s, sizeof s, "[ce] %s!%s(%lx, %lx) is not there\n", missing[i].dll, missing[i].name, (unsigned long)a0, (unsigned long)a1);
    else snprintf(s, sizeof s, "[ce] %s!%u(%lx, %lx) is not there\n", missing[i].dll, missing[i].ordinal, (unsigned long)a0, (unsigned long)a1);
    plat_debug(s);
    return 0;
}

void ce_missing_init(void) { ce_missing_imports = 0; }

static bool same_dll(const char *a, const char *b) {
    for (; *b; a++, b++) if ((*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) != *b) return false;
    return !*a || *a == '.';
}

static uint32_t stub(const char *dll, uint32_t ordinal, const char *name) {
    uint32_t i = ce_missing_imports++;
    if (i >= STUBS) i = STUBS - 1;
    bool core = same_dll(dll, "coredll");
    if (!name && core) for (uint32_t k = 0; k < N_EXPORTS; k++) if (exports[k].ordinal == ordinal) { name = exports[k].name; break; }
    missing[i].name = name;
    missing[i].ordinal = (uint16_t)ordinal;
    memset(missing[i].dll, 0, sizeof missing[i].dll);
    strncpy(missing[i].dll, dll, sizeof missing[i].dll - 1);
    return ((uint32_t)(uintptr_t)ce_stubs & ~1u) + i * 6 + 1;
}

/* 0: we do not have it */
static uint32_t find(const char *dll, uint32_t ordinal, const char *name) {
    void (*fn)(void) = NULL;
    if (name && same_dll(dll, "gx")) return ce_gx_proc(name);
    if (same_dll(dll, "coredll")) {
        for (uint32_t i = 0; i < N_EXPORTS; i++)
            if (name ? !strcmp(name, exports[i].name) : exports[i].ordinal == ordinal) { fn = exports[i].fn; break; }
        if (name && !fn) for (uint32_t i = 0; i < sizeof by_name / sizeof *by_name; i++)
            if (!strcmp(name, by_name[i].name)) fn = by_name[i].fn;
    }
    return (uint32_t)(uintptr_t)fn;
}
uint32_t ce_import(const char *dll, uint32_t ordinal, const char *name) {
    uint32_t fn = find(dll, ordinal, name);
    return fn ? fn : stub(dll, ordinal, name);
}

/* Modules without a file: the handle is the name's address */
static const char *const natives[] = { "coredll", "gx" };
enum { N_NATIVES = sizeof natives / sizeof *natives };
uint32_t ce_native_dll(const WCHAR *path) {
    char name[24];
    for (const WCHAR *p = path; *p; p++) if (*p == '\\' || *p == '/') path = p + 1;
    if (ce_to_utf8(name, sizeof name, path) == ~0u) return 0;
    for (uint32_t i = 0; i < N_NATIVES; i++) if (same_dll(name, natives[i])) return (uint32_t)(uintptr_t)&natives[i];
    return 0;
}
uint32_t ce_native_proc(uint32_t module, uint32_t ordinal, const char *name) {
    for (uint32_t i = 0; i < N_NATIVES; i++) if (module == (uint32_t)(uintptr_t)&natives[i]) return find(natives[i], ordinal, name);
    return 0;
}

/* 0xF0010000 - (object << 8 | method) * 4, kfuncs.h's IMPLICIT_CALL. Object 0 is the kernel, 2 the
 * running process; its method 2 is TerminateProcess(), as which the SDK's headers make ExitProcess().
 * Seen in a program, the rest will come so. */
uint32_t ce_kernel_call(uint32_t guest) {
    uint32_t n = (0xf0010000u - guest) / 4;
    if (n == (2 << 8 | 2)) return (uint32_t)(uintptr_t)ce_TerminateProcess;
    return stub("kernel", n, NULL);
}
