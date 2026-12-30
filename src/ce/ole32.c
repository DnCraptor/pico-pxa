/*
 * pico-pxa: what of ole32.dll needs no objects: its memory is the program's heap, and no class is there.
 * Of OLEAUT32.dll the strings that know their length, and the variants that hold them.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "ce.h"

typedef uint32_t u32;
u32 ce_malloc(u32 n);
u32 ce_realloc(u32 p, u32 n);
void ce_free(u32 p);
enum { REGDB_E_CLASSNOTREG = (int)0x80040154, E_OUTOFMEMORY = (int)0x8007000e };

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
u32 ce_ProgIDFromCLSID(u32 id, u32 to) { (void)id; if (to) *G(u32, to) = 0; return (u32)REGDB_E_CLASSNOTREG; }

/* A BSTR: its length in bytes, the characters, a zero */
u32 ce_SysAllocStringByteLen(u32 from, u32 bytes) {
    u32 p = bytes < 0x7ffffff0 ? ce_malloc(bytes + 6) : 0;
    if (!p) return 0;
    uint8_t *to = G(uint8_t, p + 4);
    *G(u32, p) = bytes;
    if (from) memcpy(to, G(void, from), bytes);
    to[bytes] = to[bytes + 1] = 0;
    return p + 4;
}
u32 ce_SysAllocStringLen(u32 from, u32 n) { return n < 0x3ffffff0 ? ce_SysAllocStringByteLen(from, n * 2) : 0; }
u32 ce_SysAllocString(u32 from) { return from ? ce_SysAllocStringLen(from, ce_wide_length(G(WCHAR, from))) : 0; }
void ce_SysFreeString(u32 s) { if (s) ce_free(s - 4); }
u32 ce_SysStringByteLen(u32 s) { return s ? *G(u32, s - 4) : 0; }
u32 ce_SysStringLen(u32 s) { return ce_SysStringByteLen(s) / 2; }
u32 ce_SysReAllocStringLen(u32 to, u32 from, u32 n) {
    u32 s = ce_SysAllocStringLen(from, n);
    if (!s) return 0;
    ce_SysFreeString(*G(u32, to));              /* `from` may be a part of it */
    *G(u32, to) = s;
    return 1;
}
u32 ce_SysReAllocString(u32 to, u32 from) { return ce_SysReAllocStringLen(to, from, from ? ce_wide_length(G(WCHAR, from)) : 0); }

typedef struct { uint16_t type, reserved[3]; u32 value[2]; } variant_t;
enum { VT_BSTR = 8, VT_DISPATCH = 9, VT_UNKNOWN = 13, ADD_REF = 1, RELEASE = 2 };
static bool object(const variant_t *v) { return (v->type == VT_DISPATCH || v->type == VT_UNKNOWN) && v->value[0]; }
static void method(const variant_t *v, u32 n) { u32 table = *G(u32, v->value[0]); xlat_call(v->value[0], 0, 0, 0, G(u32, table)[n]); }
void ce_VariantInit(u32 to) { G(variant_t, to)->type = 0; }
u32 ce_VariantClear(u32 of) {
    variant_t *v = G(variant_t, of);
    if (v->type == VT_BSTR) ce_SysFreeString(v->value[0]);
    if (object(v)) method(v, RELEASE);
    v->type = 0;
    return 0;
}
u32 ce_VariantCopy(u32 to, u32 from) {
    const variant_t v = *G(variant_t, from);
    if (to == from) return 0;
    if (object(&v)) method(&v, ADD_REF);
    ce_VariantClear(to);
    variant_t *t = G(variant_t, to);
    *t = v;
    if (v.type == VT_BSTR && v.value[0] && !(t->value[0] = ce_SysAllocStringByteLen(v.value[0], ce_SysStringByteLen(v.value[0])))) { t->type = 0; return (u32)E_OUTOFMEMORY; }
    return 0;
}
u32 ce_GetErrorInfo(u32 reserved, u32 to) { (void)reserved; if (to) *G(u32, to) = 0; return 1; }     /* S_FALSE: there is none */
