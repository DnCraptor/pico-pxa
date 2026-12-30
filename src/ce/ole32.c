/*
 * pico-pxa: what of ole32.dll needs no objects: its memory is the program's heap, and no class is there.
 * SPDX-License-Identifier: MIT
 */
#include "ce.h"

typedef uint32_t u32;
u32 ce_malloc(u32 n);
u32 ce_realloc(u32 p, u32 n);
void ce_free(u32 p);
enum { REGDB_E_CLASSNOTREG = (int)0x80040154 };

u32 ce_CoInitializeEx(u32 reserved, u32 how) { (void)reserved; (void)how; return 0; }
void ce_CoUninitialize(void) { }
u32 ce_CoTaskMemAlloc(u32 n) { return ce_malloc(n); }
u32 ce_CoTaskMemRealloc(u32 p, u32 n) { return ce_realloc(p, n); }
void ce_CoTaskMemFree(u32 p) { ce_free(p); }
u32 ce_CoCreateInstance(u32 id, u32 outer, u32 where, u32 interface, u32 to) {
    (void)id; (void)outer; (void)where; (void)interface;
    if (to) *G(u32, to) = 0;
    return (u32)REGDB_E_CLASSNOTREG;
}
