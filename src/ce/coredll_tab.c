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
#include "commctrl_ord.h"
#include "aygshell_ord.h"
#include "ws2_ord.h"
#include "ole32_ord.h"
#include "oleaut32_ord.h"
#include "wininet_ord.h"
#undef ORD

typedef struct { uint16_t ordinal; void (*fn)(void); const char *name; } export_t;
#define ORD(n, name) { n, ce_##name, #name },
static const export_t coredll[] = {
#include "coredll_ord.h"
}, commctrl[] = {
#include "commctrl_ord.h"
}, aygshell[] = {
#include "aygshell_ord.h"
}, ws2[] = {                                    /* ordinal 0: not known */
#include "ws2_ord.h"
}, ole32[] = {
#include "ole32_ord.h"
}, oleaut32[] = {
#include "oleaut32_ord.h"
}, wininet[] = {
#include "wininet_ord.h"
};
#undef ORD
/* The DLLs that are native code. GX.dll's few functions are in gx.c */
static const struct { const char *name; const export_t *list; uint32_t n; } natives[] = {
    { "coredll", coredll, sizeof coredll / sizeof *coredll }, { "commctrl", commctrl, sizeof commctrl / sizeof *commctrl },
    { "aygshell", aygshell, sizeof aygshell / sizeof *aygshell }, { "gx", NULL, 0 }, { "ws2", ws2, sizeof ws2 / sizeof *ws2 }, { "winsock", ws2, sizeof ws2 / sizeof *ws2 },
    { "ole32", ole32, sizeof ole32 / sizeof *ole32 }, { "oleaut32", oleaut32, sizeof oleaut32 / sizeof *oleaut32 }, { "wininet", wininet, sizeof wininet / sizeof *wininet } };
enum { N_NATIVES = sizeof natives / sizeof *natives, COREDLL = 0, AYGSHELL = 2, GX };
void shell_wanted(void);                        /* common.h; the types of the functions there are not those here */
void shell_end(void);

/* Implemented, but the ordinal is not known: found by name only */
#define NAMES(X) X(GetMessageTime) X(TransparentImage) X(SetPowerRequirement) X(ReleasePowerRequirement) X(_fpreset)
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
/* of: the module that has the import, 0: GetProcAddress asked; the name is in its image. No dll: the stub is free */
static struct { const char *name; uint32_t of; uint16_t ordinal; char dll[14]; } missing[STUBS] CE_COLD_BSS;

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

static void say_missing(const char *dll, uint32_t ordinal, const char *name, const char *how) {
    char s[120];
    if (name) snprintf(s, sizeof s, "[ce] %s!%s%s is not there\n", dll, name, how);
    else snprintf(s, sizeof s, "[ce] %s!%lu%s is not there\n", dll, (unsigned long)ordinal, how);
    plat_debug(s);
}
uint32_t __attribute__((used)) ce_missing_c(uint32_t a0, uint32_t a1, uint32_t back, uint32_t lr) {
    uint32_t i = (lr - ((uint32_t)(uintptr_t)ce_stubs & ~1u)) / 6 - 1;
    char s[24];
    (void)back;
    snprintf(s, sizeof s, "(%lx, %lx)", (unsigned long)a0, (unsigned long)a1);
    say_missing(missing[i].dll, missing[i].ordinal, missing[i].name, s);
    return 0;
}

void ce_missing_init(void) { ce_missing_imports = 0; memset(missing, 0, sizeof missing); shell_end(); }          /* a new program */
void ce_missing_forget(uint32_t of) { for (uint32_t i = 0; i < STUBS; i++) if (missing[i].of == of) missing[i].dll[0] = 0; }

static bool same_dll(const char *a, const char *b) {
    for (; *b; a++, b++) if ((*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) != *b) return false;
    return !*a || *a == '.';
}

/* The compiler's helpers for division and floating point */
bool ce_plain(uint32_t fn) {
    for (uint32_t k = 0; k < natives[COREDLL].n; k++)
        if (coredll[k].ordinal >= 2005 && coredll[k].ordinal <= 2053 && !(((uint32_t)(uintptr_t)coredll[k].fn ^ fn) & ~1u)) return true;
    return false;
}

static uint32_t native(const char *dll) { uint32_t i = 0; while (i < N_NATIVES && !same_dll(dll, natives[i].name)) i++; return i; }
static const char *name_of(uint32_t d, uint32_t ordinal) {       /* NULL: we do not know */
    for (uint32_t k = 0; d < N_NATIVES && k < natives[d].n; k++) if (natives[d].list[k].ordinal == ordinal) return natives[d].list[k].name;
    return NULL;
}
static uint32_t stub(uint32_t of, const char *dll, uint32_t ordinal, const char *name) {
    uint32_t i = 0;
    ce_missing_imports++;
    while (i < STUBS - 1 && missing[i].dll[0]) i++;             /* the last one is for all that are too many */
    missing[i].of = of;
    missing[i].name = name ? name : name_of(native(dll), ordinal);
    missing[i].ordinal = (uint16_t)ordinal;
    memset(missing[i].dll, 0, sizeof missing[i].dll);
    strncpy(missing[i].dll, dll, sizeof missing[i].dll - 1);
    return ((uint32_t)(uintptr_t)ce_stubs & ~1u) + i * 6 + 1;
}

/* 0: we do not have it */
static uint32_t find(uint32_t d, uint32_t ordinal, const char *name) {
    void (*fn)(void) = NULL;
    if (d >= N_NATIVES) return 0;
    if (d == GX) return name ? ce_gx_proc(name) : 0;
    if (d == AYGSHELL) shell_wanted();
    const export_t *e = natives[d].list;
    for (uint32_t i = 0; i < natives[d].n; i++) if (name ? !strcmp(name, e[i].name) : e[i].ordinal == ordinal) { fn = e[i].fn; break; }
    if (d == COREDLL && name && !fn) for (uint32_t i = 0; i < sizeof by_name / sizeof *by_name; i++) if (!strcmp(name, by_name[i].name)) fn = by_name[i].fn;
    return (uint32_t)(uintptr_t)fn;
}
uint32_t ce_proc(const char *dll, uint32_t ordinal, const char *name) {
    uint32_t d = native(dll);
    return d < N_NATIVES ? find(d, ordinal, name) : ce_own_proc(dll, ordinal, name);
}
uint32_t ce_import(const ce_module_t *m, const char *dll, uint32_t ordinal, const char *name) {
    uint32_t fn = ce_proc(dll, ordinal, name);
    return fn ? fn : stub(m->host, dll, ordinal, name);
}

/* Modules without a file: the handle is the name's address */
uint32_t ce_native_dll(const WCHAR *path) {
    char name[24];
    for (const WCHAR *p = path; *p; p++) if (*p == '\\' || *p == '/') path = p + 1;
    if (ce_to_utf8(name, sizeof name, path) == ~0u) return 0;
    uint32_t i = native(name);
    if (i == AYGSHELL) shell_wanted();
    return i < N_NATIVES ? (uint32_t)(uintptr_t)&natives[i] : 0;
}
const char *ce_native_name(uint32_t module) {
    for (uint32_t i = 0; i < N_NATIVES; i++) if (module == (uint32_t)(uintptr_t)&natives[i]) return natives[i].name;
    return NULL;
}
uint32_t ce_native_proc(uint32_t module, uint32_t ordinal, const char *name) {
    for (uint32_t i = 0; i < N_NATIVES; i++) if (module == (uint32_t)(uintptr_t)&natives[i]) {
        uint32_t fn = find(i, ordinal, name);
        return fn || name ? fn : stub(0, natives[i].name, ordinal, NULL);          /* a packed EXE gets its imports by number, and does not look */
    }
    return 0;
}

/* 0xF0010000 - (object << 8 | method) * 4, kfuncs.h's IMPLICIT_CALL. Object 0 is the kernel, 2 the
 * running process; its method 2 is TerminateProcess(), as which the SDK's headers make ExitProcess().
 * Seen in a program, the rest will come so. */
uint32_t ce_kernel_call(uint32_t guest) {
    uint32_t n = (0xf0010000u - guest) / 4;
    if (n == (2 << 8 | 2)) return (uint32_t)(uintptr_t)ce_TerminateProcess;
    return stub(0, "kernel", n, NULL);
}
