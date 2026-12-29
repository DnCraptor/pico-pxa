/*
 * pico-pxa: the arrays of common controls' programs - of pointers (DPA) and of structures (DSA) -
 * and what else commctrl.dll has that is no control. The number of elements is an array's first
 * word, and the second word of a DPA is where the pointers are: the SDK's macros look there.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "api.h"
#include "common.h"

typedef uint32_t u32;

enum { DPAS_SORTED = 1, DPAS_INSERTBEFORE = 2, DPAS_INSERTAFTER = 4 };
typedef struct { int32_t n; u32 *p; u32 heap; int32_t room, step; } dpa_t;
typedef struct { int32_t n; uint8_t *p; int32_t room, size, step; } dsa_t;

static bool larger(void **p, int32_t *room, int32_t need, int32_t step, u32 size) {
    if (need <= *room) return true;
    int32_t to = (need + step - 1) / step * step;
    void *q = plat_alloc((u32)to * size, 8);
    if (!q) return false;
    if (*p) { memcpy(q, *p, (u32)*room * size); plat_free(*p); }
    memset((uint8_t *)q + (u32)*room * size, 0, (u32)(to - *room) * size);
    *p = q;
    *room = to;
    return true;
}
/* Merging halves: equal ones keep their order. at[]: places of the elements, or the pointers themselves */
static void sort(u32 *at, u32 *half, int32_t n, u32 compare, u32 param) {
    if (n < 2) return;
    int32_t a = n / 2, i = 0, j = a, k = 0;
    sort(at, half, a, compare, param);
    sort(at + a, half, n - a, compare, param);
    memcpy(half, at, (u32)a * 4);
    while (i < a && j < n) at[k++] = (int32_t)xlat_call(half[i], at[j], param, 0, compare) <= 0 ? half[i++] : at[j++];
    while (i < a) at[k++] = half[i++];
}
/* In a sorted array the place for it is an answer too, if that is asked for */
static int32_t search(u32 what, int32_t n, int32_t from, u32 compare, u32 param, u32 how, u32 (*item)(const void *, int32_t), const void *of) {
    if (!(how & DPAS_SORTED)) {
        for (int32_t i = from < 0 ? 0 : from; i < n; i++) if (!xlat_call(what, item(of, i), param, 0, compare)) return i;
        return -1;
    }
    int32_t low = 0, high = n;
    while (low < high) { int32_t mid = (low + high) / 2; if ((int32_t)xlat_call(what, item(of, mid), param, 0, compare) > 0) low = mid + 1; else high = mid; }          /* the first that is not before it */
    if (low < n && !xlat_call(what, item(of, low), param, 0, compare)) return low;
    return how & (DPAS_INSERTBEFORE | DPAS_INSERTAFTER) ? low : -1;
}

/* ---- of pointers ---- */

u32 ce_DPA_CreateEx(u32 step, u32 heap) {
    dpa_t *a = plat_alloc(sizeof *a, 8);
    if (a) *a = (dpa_t){ .heap = heap, .step = (int32_t)step < 1 ? 8 : (int32_t)step };
    return P(a);
}
u32 ce_DPA_Create(u32 step) { return ce_DPA_CreateEx(step, 0); }
u32 ce_DPA_Destroy(u32 h) { dpa_t *a = G(dpa_t, h); if (a) { if (a->p) plat_free(a->p); plat_free(a); } return 1; }
u32 ce_DPA_GetPtr(u32 h, u32 i) { const dpa_t *a = G(const dpa_t, h); return a && i < (u32)a->n ? a->p[i] : 0; }
u32 ce_DPA_GetPtrIndex(u32 h, u32 p) { const dpa_t *a = G(const dpa_t, h); for (int32_t i = 0; a && i < a->n; i++) if (a->p[i] == p) return (u32)i; return ~0u; }
u32 ce_DPA_Grow(u32 h, u32 n) { dpa_t *a = G(dpa_t, h); return a && larger((void **)&a->p, &a->room, (int32_t)n, a->step, 4); }
u32 ce_DPA_SetPtr(u32 h, u32 i, u32 p) {
    dpa_t *a = G(dpa_t, h);
    if (!a || (int32_t)i < 0 || !larger((void **)&a->p, &a->room, (int32_t)i + 1, a->step, 4)) return 0;
    while (a->n <= (int32_t)i) a->p[a->n++] = 0;
    a->p[i] = p;
    return 1;
}
u32 ce_DPA_InsertPtr(u32 h, u32 i, u32 p) {     /* DPA_APPEND, 0x7fffffff: at the end */
    dpa_t *a = G(dpa_t, h);
    if (!a || !larger((void **)&a->p, &a->room, a->n + 1, a->step, 4)) return ~0u;
    if (i > (u32)a->n) i = (u32)a->n;
    memmove(&a->p[i + 1], &a->p[i], ((u32)a->n++ - i) * 4);
    a->p[i] = p;
    return i;
}
u32 ce_DPA_DeletePtr(u32 h, u32 i) {
    dpa_t *a = G(dpa_t, h);
    if (!a || i >= (u32)a->n) return 0;
    u32 was = a->p[i];
    memmove(&a->p[i], &a->p[i + 1], ((u32)--a->n - i) * 4);
    return was;
}
u32 ce_DPA_DeleteAllPtrs(u32 h) { dpa_t *a = G(dpa_t, h); if (!a) return 0; a->n = 0; return 1; }
u32 ce_DPA_Clone(u32 from, u32 to) {
    const dpa_t *a = G(const dpa_t, from);
    const bool own = !to;
    if (!a || (own && !(to = ce_DPA_CreateEx((u32)a->step, a->heap)))) return 0;
    dpa_t *b = G(dpa_t, to);
    if (!larger((void **)&b->p, &b->room, a->n, b->step, 4)) { if (own) ce_DPA_Destroy(to); return 0; }
    if (a->n) memcpy(b->p, a->p, (u32)a->n * 4);
    b->n = a->n;
    return to;
}
u32 ce_DPA_EnumCallback(u32 h, u32 f, u32 data) { const dpa_t *a = G(const dpa_t, h); for (int32_t i = 0; a && i < a->n; i++) if (!xlat_call(a->p[i], data, 0, 0, f)) break; return 0; }
u32 ce_DPA_DestroyCallback(u32 h, u32 f, u32 data) { ce_DPA_EnumCallback(h, f, data); ce_DPA_Destroy(h); return 0; }
u32 ce_DPA_Sort(u32 h, u32 compare, u32 param) {
    dpa_t *a = G(dpa_t, h);
    if (!a) return 0;
    if (a->n < 2) return 1;
    u32 *half = plat_alloc((u32)a->n * 4, 8);
    if (!half) return 0;
    sort(a->p, half, a->n, compare, param);
    plat_free(half);
    return 1;
}
static u32 pointer(const void *a, int32_t i) { return ((const dpa_t *)a)->p[i]; }
u32 ce_DPA_Search(u32 h, u32 what, int32_t from, u32 compare, u32 param, u32 how) { const dpa_t *a = G(const dpa_t, h); return a ? (u32)search(what, a->n, from, compare, param, how, pointer, a) : ~0u; }

/* ---- of structures ---- */

u32 ce_DSA_Create(u32 size, u32 step) {
    dsa_t *a = size && size < 0x10000 ? plat_alloc(sizeof *a, 8) : NULL;
    if (a) *a = (dsa_t){ .size = (int32_t)size, .step = (int32_t)step < 1 ? 1 : (int32_t)step };
    return P(a);
}
u32 ce_DSA_Destroy(u32 h) { dsa_t *a = G(dsa_t, h); if (a) { if (a->p) plat_free(a->p); plat_free(a); } return 1; }
static u32 structure(const void *of, int32_t i) { const dsa_t *a = of; return P(a->p + i * a->size); }
u32 ce_DSA_GetItemPtr(u32 h, u32 i) { const dsa_t *a = G(const dsa_t, h); return a && i < (u32)a->n ? structure(a, (int32_t)i) : 0; }
u32 ce_DSA_GetItem(u32 h, u32 i, u32 to) { u32 p = ce_DSA_GetItemPtr(h, i); if (p) memcpy(G(void, to), G(const void, p), (u32)G(const dsa_t, h)->size); return p != 0; }
u32 ce_DSA_Grow(u32 h, u32 n) { dsa_t *a = G(dsa_t, h); return a && larger((void **)&a->p, &a->room, (int32_t)n, a->step, (u32)a->size); }
u32 ce_DSA_SetItem(u32 h, u32 i, u32 from) {
    dsa_t *a = G(dsa_t, h);
    if (!a || (int32_t)i < 0 || !ce_DSA_Grow(h, i + 1)) return 0;
    if ((int32_t)i >= a->n) { memset(a->p + a->n * a->size, 0, (i - (u32)a->n) * (u32)a->size); a->n = (int32_t)i + 1; }
    memcpy(a->p + i * (u32)a->size, G(const void, from), (u32)a->size);
    return 1;
}
u32 ce_DSA_InsertItem(u32 h, u32 i, u32 from) {
    dsa_t *a = G(dsa_t, h);
    if (!a || !ce_DSA_Grow(h, (u32)a->n + 1)) return ~0u;
    if (i > (u32)a->n) i = (u32)a->n;
    uint8_t *p = a->p + i * (u32)a->size;
    memmove(p + a->size, p, ((u32)a->n++ - i) * (u32)a->size);
    memcpy(p, G(const void, from), (u32)a->size);
    return i;
}
u32 ce_DSA_DeleteItem(u32 h, u32 i) {
    dsa_t *a = G(dsa_t, h);
    if (!a || i >= (u32)a->n) return 0;
    uint8_t *p = a->p + i * (u32)a->size;
    memmove(p, p + a->size, ((u32)--a->n - i) * (u32)a->size);
    return 1;
}
u32 ce_DSA_DeleteAllItems(u32 h) { dsa_t *a = G(dsa_t, h); if (!a) return 0; a->n = 0; return 1; }
u32 ce_DSA_Clone(u32 h) {
    const dsa_t *a = G(const dsa_t, h);
    u32 to = a ? ce_DSA_Create((u32)a->size, (u32)a->step) : 0;
    if (!to || !a->n) return to;
    if (!ce_DSA_Grow(to, (u32)a->n)) { ce_DSA_Destroy(to); return 0; }
    memcpy(G(dsa_t, to)->p, a->p, (u32)(a->n * a->size));
    G(dsa_t, to)->n = a->n;
    return to;
}
u32 ce_DSA_EnumCallback(u32 h, u32 f, u32 data) { const dsa_t *a = G(const dsa_t, h); for (int32_t i = 0; a && i < a->n; i++) if (!xlat_call(structure(a, i), data, 0, 0, f)) break; return 0; }
u32 ce_DSA_DestroyCallback(u32 h, u32 f, u32 data) { ce_DSA_EnumCallback(h, f, data); ce_DSA_Destroy(h); return 0; }
u32 ce_DSA_Sort(u32 h, u32 compare, u32 param) {                /* by their addresses first, then all are moved */
    dsa_t *a = G(dsa_t, h);
    if (!a) return 0;
    if (a->n < 2) return 1;
    const u32 n = (u32)a->n, size = (u32)a->size;
    u32 *at = plat_alloc(n * 8, 8);
    uint8_t *p = at ? plat_alloc((u32)a->room * size, 8) : NULL;
    if (!p) { if (at) plat_free(at); return 0; }
    for (u32 i = 0; i < n; i++) at[i] = structure(a, (int32_t)i);
    sort(at, at + n, a->n, compare, param);
    memset(p, 0, (u32)a->room * size);
    for (u32 i = 0; i < n; i++) memcpy(p + i * size, G(const void, at[i]), size);
    plat_free(a->p);
    plat_free(at);
    a->p = p;
    return 1;
}
u32 ce_DSA_Search(u32 h, u32 what, int32_t from, u32 compare, u32 param, u32 how) { const dsa_t *a = G(const dsa_t, h); return a ? (u32)search(what, a->n, from, compare, param, how, structure, a) : ~0u; }

/* ---- the rest ---- */

u32 ce_Str_SetPtrW(u32 where, u32 text) {       /* what was there is given back with LocalFree */
    u32 *to = G(u32, where), copy = 0;
    if (text) {
        u32 n = (ce_wide_length(G(const WCHAR, text)) + 1) * 2;
        if (!(copy = ce_LocalAlloc(0, n))) return 0;
        memcpy(G(void, copy), G(const void, text), n);
    }
    if (*to) ce_LocalFree(*to);
    *to = copy;
    return 1;
}
u32 ce_StrToIntW(u32 text) {
    const WCHAR *s = G(const WCHAR, text);
    u32 v = 0;
    if (!s) return 0;
    const bool minus = *s == '-';
    for (s += minus; *s >= '0' && *s <= '9'; s++) v = v * 10 + (*s - '0');
    return minus ? 0 - v : v;
}
u32 ce_CenterWindow(u32 h) {                    /* over its owner, or on the screen */
    window_t *w = window_of(h);
    if (!w) return 0;
    rect_t a = w->style & WS_CHILD ? w->parent->client : w->owner ? w->owner->rc : (rect_t){ 0, shell_top(), gdi_screen_rect.r, gdi_screen_rect.b };
    int32_t x = (a.l + a.r - (w->rc.r - w->rc.l)) / 2, y = (a.t + a.b - (w->rc.b - w->rc.t)) / 2;
    if (w->style & WS_CHILD) { x -= a.l; y -= a.t; } else { if (x < 0) x = 0; if (y < shell_top()) y = shell_top(); }
    return ce_SetWindowPos(h, 0, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}
u32 ce_IsCapEditAvailable(void) { return 1; }
