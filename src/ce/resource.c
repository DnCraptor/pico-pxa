/*
 * pico-pxa: a program's resources: strings, bitmaps, icons, accelerators; cursors.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "ff.h"
#include "gwe_api.h"

typedef uint32_t u32;

enum { ERROR_INVALID_HANDLE = 6, ERROR_RESOURCE_DATA_NOT_FOUND = 1812, ERROR_RESOURCE_TYPE_NOT_FOUND = 1813, ERROR_RESOURCE_NAME_NOT_FOUND = 1814 };
enum { RT_BITMAP = 2, RT_ICON = 3, RT_STRING = 6, RT_ACCELERATOR = 9, RT_GROUP_ICON = 14 };
static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* ---- the directory: three levels: type, name, language ---- */

typedef struct { u32 rva, size, codepage, reserved; } entry_t;                  /* an HRSRC */
/* name: a number, a string "#12", another string; 0: the first one */
static const uint8_t *below(const uint8_t *top, u32 size, const uint8_t *dir, u32 name, bool any) {
    const WCHAR *s = NULL;
    if (name >> 16) {
        s = G(const WCHAR, name);
        if (*s == '#') { for (name = 0, s++; (u32)*s - '0' < 10; s++) name = name * 10 + *s - '0'; s = NULL; }
    }
    u32 names = *(const uint16_t *)(dir + 12), n = names + *(const uint16_t *)(dir + 14);
    const u32 *e = (const u32 *)(dir + 16);
    if ((u32)((const uint8_t *)(e + n * 2) - top) > size) return NULL;
    for (u32 i = 0; i < n; i++, e += 2) {
        bool same = any;
        if (e[0] >> 31 && s && !any) {
            const uint16_t *k = (const uint16_t *)(top + (e[0] & 0x7fffffff));
            same = (u32)((const uint8_t *)(k + 1 + k[0]) - top) <= size && k[0] == ce_wide_length(s) && !ce_wide_compare((const WCHAR *)k + 1, s, k[0]);
        } else if (!(e[0] >> 31) && !s && !any) same = e[0] == name;
        if (same && (e[1] & 0x7fffffff) < size) return top + (e[1] & 0x7fffffff);
    }
    return NULL;
}
static const entry_t *find(u32 module, u32 name, u32 type) {
    const ce_module_t *m = ce_module_of(module);
    if (!m || !m->rsrc) { fail(ERROR_RESOURCE_DATA_NOT_FOUND); return NULL; }
    const uint8_t *top = (const uint8_t *)(uintptr_t)(m->host + m->rsrc), *d = below(top, m->rsrc_size, top, type, false);
    if (!d) { fail(ERROR_RESOURCE_TYPE_NOT_FOUND); return NULL; }
    if (!(d = below(top, m->rsrc_size, d, name, false)) || !(d = below(top, m->rsrc_size, d, 0, true))) { fail(ERROR_RESOURCE_NAME_NOT_FOUND); return NULL; }
    return (const entry_t *)d;
}
static const void *data_of(u32 module, const entry_t *e) {
    const ce_module_t *m = ce_module_of(module);
    return m && e && e->rva + e->size <= m->size ? (const void *)(uintptr_t)(m->host + e->rva) : NULL;
}
const void *resource_load(u32 module, u32 name, u32 type, u32 *size) {
    const entry_t *e = find(module, name, type);
    if (e) *size = e->size;
    return data_of(module, e);
}

u32 ce_FindResourceW(u32 module, u32 name, u32 type) { return (u32)(uintptr_t)find(module, name, type); }
u32 ce_LoadResource(u32 module, u32 e) { return e ? (u32)(uintptr_t)data_of(module, G(const entry_t, e)) : fail(ERROR_INVALID_HANDLE); }
u32 ce_SizeofResource(u32 module, u32 e) { (void)module; return e ? G(const entry_t, e)->size : fail(ERROR_INVALID_HANDLE); }

u32 ce_LoadStringW(u32 module, u32 id, u32 to, u32 cap) {
    u32 size = 0;
    const WCHAR *s = resource_load(module, (id >> 4 & 0xfff) + 1, RT_STRING, &size);
    if (!s) return 0;
    for (u32 i = id & 15; i; i--) s += 1 + *s;
    if (!to || !cap) return (u32)(uintptr_t)(s + 1);            /* CE: the string itself, with no 0 at its end */
    u32 n = *s < cap ? *s : cap - 1;
    memcpy(G(WCHAR, to), s + 1, n * 2);
    G(WCHAR, to)[n] = 0;
    return n;
}

u32 ce_LoadBitmapW(u32 module, u32 name) {
    u32 size = 0;
    const void *p = resource_load(module, name, RT_BITMAP, &size);
    return p ? gdi_bitmap_from_dib(p, size) : 0;
}

/* ---- icons and cursors: one kind of object ---- */

typedef struct { u32 h, shape; int32_t w, hh; bitmap_t *color, *mask; } icon_t;  /* shape: gwe_cursor's; a mask's 1 is not drawn */
static u32 new_icon(icon_t i) {
    icon_t *p = gwe_start() ? plat_alloc(sizeof *p, 8) : NULL;
    if (!p) return 0;
    *p = i;
    p->h = gwe_new(OBJ_CURSOR, p);
    if (!p->h) { plat_free(p); return 0; }
    return p->h;
}
static u32 standard[2];                         /* the arrow, the wait sign */
static u32 icons[5];                            /* own_icon()'s */
static u32 cursor_now;
void resources_end(void) { standard[0] = standard[1] = cursor_now = 0; memset(icons, 0, sizeof icons); }
static u32 icon_from(const void *data, u32 size) {              /* a DIB with twice the height: the colours, then the mask */
    u32 head[10], bytes = size;
    if (size < 40) return 0;
    memcpy(head, data, 40);
    if (head[0] != 40 || (int32_t)head[1] <= 0 || (int32_t)head[1] > 256 || (int32_t)head[2] <= 0 || (int32_t)head[2] > 512) return 0;       /* a PNG, or worse */
    uint8_t *dib = plat_alloc(bytes, 8);
    if (!dib) return 0;
    memcpy(dib, data, bytes);
    int32_t w = (int32_t)head[1], h = (int32_t)head[2] / 2;
    u32 bpp = head[3] >> 16, n = bpp <= 8 ? head[8] ? head[8] : 1u << bpp : 0;
    u32 row = ((u32)w * bpp + 31) / 32 * 4, mask_row = ((u32)w + 31) / 32 * 4, at = head[0] + n * 4 + row * (u32)h;
    ((int32_t *)dib)[2] = h;
    bitmap_t *color = gwe_get(gdi_bitmap_from_dib(dib, at < bytes ? at : bytes), OBJ_BITMAP), *mask = gwe_get(ce_CreateBitmap(w, h, 1, 1, 0), OBJ_BITMAP);
    if (color && mask && at + mask_row * (u32)h <= bytes)
        for (int32_t y = 0; y < h; y++) memcpy(mask->s.bits + y * mask->s.stride, dib + at + (u32)(h - 1 - y) * mask_row, mask_row);
    plat_free(dib);
    return color && mask ? new_icon((icon_t){ .shape = 1, .w = w, .hh = h, .color = color, .mask = mask }) : 0;
}
static u32 best_of(const uint8_t *g, u32 size, int32_t want) {  /* of a group the one that fits best: its number */
    u32 id = 0, best = ~0u;
    for (u32 i = 0; i < *(const uint16_t *)(g + 4) && 6 + (i + 1) * 14 <= size; i++) {
        const uint8_t *e = g + 6 + i * 14;
        int32_t w = e[0] ? e[0] : 256, off = w - want;
        u32 bad = (u32)(off < 0 ? -off * 2 : off) * 64 + (32 - e[6]);
        if (bad < best) { best = bad; id = e[12] | (u32)e[13] << 8; }
    }
    return id;
}
static u32 load_icon(u32 module, u32 name, int32_t want) {
    u32 size = 0;
    const uint8_t *g = resource_load(module, name, RT_GROUP_ICON, &size);
    const void *p = g ? resource_load(module, best_of(g, size, want), RT_ICON, &size) : NULL;
    return p ? icon_from(p, size) : 0;
}

/* The same from a file. Its directory of resources is read at once, an icon then from where it is */
typedef struct { FIL f; u32 rva, bytes, n; struct { u32 size, rva, raw_size, raw; } part[32]; uint8_t top[32768]; } file_t;
static bool read_at(file_t *k, u32 at, void *to, u32 n) { UINT got = 0; return f_lseek(&k->f, at) == FR_OK && f_read(&k->f, to, n, &got) == FR_OK && got == n; }
static u32 raw_of(const file_t *k, u32 rva, u32 n) {
    for (u32 i = 0; i < k->n; i++) if (rva - k->part[i].rva < k->part[i].raw_size && n <= k->part[i].raw_size - (rva - k->part[i].rva)) return k->part[i].raw + rva - k->part[i].rva;
    return 0;
}
static bool open_directory(file_t *k) {
    uint8_t h[248];                             /* "PE", the header, the optional header of 32 bits */
    u32 pe = 0;
    if (!read_at(k, 0, h, 64) || h[0] != 'M' || h[1] != 'Z') return false;
    memcpy(&pe, h + 60, 4);
    if (!read_at(k, pe, h, sizeof h) || memcmp(h, "PE\0", 4) || h[24] != 0x0b || h[25] != 1) return false;
    memcpy(&k->rva, h + 24 + 96 + 16, 4);       /* the third directory */
    memcpy(&k->bytes, h + 24 + 96 + 20, 4);
    const u32 n = h[6] | (u32)h[7] << 8, first = pe + 24 + (h[20] | (u32)h[21] << 8);
    for (k->n = 0; k->n < n && k->n < 32; k->n++) { uint8_t s[40]; if (!read_at(k, first + k->n * 40, s, 40)) return false; memcpy(&k->part[k->n], s + 8, 16); }
    if (k->bytes > sizeof k->top) k->bytes = sizeof k->top;
    const u32 at = k->rva && k->bytes >= 16 ? raw_of(k, k->rva, k->bytes) : 0;
    return at && read_at(k, at, k->top, k->bytes);
}
static void *read_resource(file_t *k, const uint8_t *d, u32 *size) {            /* d: its name's place in the directory */
    entry_t e;
    if (!d || !(d = below(k->top, k->bytes, d, 0, true)) || (u32)(d - k->top) + sizeof e > k->bytes) return NULL;
    memcpy(&e, d, sizeof e);
    const u32 at = e.size && e.size <= 0x50000 ? raw_of(k, e.rva, e.size) : 0;
    void *p = at ? plat_alloc(e.size, 8) : NULL;
    if (p && !read_at(k, at, p, e.size)) { plat_free(p); p = NULL; }
    *size = e.size;
    return p;
}
u32 resource_file_icon(const char *path, int32_t index, int32_t want, u32 *count) {
    file_t *k = plat_alloc(sizeof *k, 8);
    u32 h = 0, size = 0;
    if (!k) return 0;
    if (f_open(&k->f, path, FA_READ) == FR_OK) {
        const uint8_t *groups = open_directory(k) ? below(k->top, k->bytes, k->top, RT_GROUP_ICON, false) : NULL;
        if (groups && (u32)(groups - k->top) + 16 <= k->bytes) {
            u32 n = *(const uint16_t *)(groups + 12) + *(const uint16_t *)(groups + 14), to = 0;
            if (count) *count = n;
            if (index >= 0 && (u32)index < n && (u32)(groups - k->top) + 24 + (u32)index * 8 <= k->bytes) to = ((const u32 *)(groups + 16))[index * 2 + 1] & 0x7fffffff;
            const uint8_t *d = index < 0 ? below(k->top, k->bytes, groups, (u32)-index, false) : to && to < k->bytes ? k->top + to : NULL;
            uint8_t *g = want ? read_resource(k, d, &size) : NULL;
            const u32 id = g && size >= 6 ? best_of(g, size, want) : 0;
            const uint8_t *all = id ? below(k->top, k->bytes, k->top, RT_ICON, false) : NULL;
            void *p = all ? read_resource(k, below(k->top, k->bytes, all, id, false), &size) : NULL;
            if (p) { h = icon_from(p, size); plat_free(p); }
            if (g) plat_free(g);
        }
        f_close(&k->f);
    }
    plat_free(k);
    return h;
}
/* The system's own ones, IDI_APPLICATION on: a window; a cross, a question mark, an exclamation mark, an i */
static u32 own_icon(u32 which) {
    enum { COLORS = 40, BITS = COLORS + 64, MASK = BITS + 512, ALL = MASK + 128 };
    static const u32 fill[5] = { 0xffffff, 0xd00000, 0x2050d0, 0xffd000, 0x2050d0 };
    uint8_t *p = plat_alloc(ALL, 8);
    if (!p) return 0;
    memset(p, 0, BITS + 512);
    memset(p + MASK, 0xff, 128);
    memcpy(p, (const u32[10]){ 40, 32, 64, 1 | 4u << 16, 0, 0, 0, 0, 0, 0 }, 40);
    memcpy(p + COLORS, (const u32[4]){ 0, fill[which], 0xffffff, 0x000080 }, 16);
    const uint8_t *mark = ce_font_8x16 + 16 * " x?!i"[which];
    for (int32_t y = 0; y < 32; y++) for (int32_t x = 0; x < 32; x++) {
        int32_t dx = 2 * x - 31, dy = 2 * y - 31, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, r = dx * dx + dy * dy, color = -1;
        if (!which) { if (ay < 24) color = ax > 28 || ay > 21 ? 0 : y < 9 ? 3 : 1; }
        else if (which == 3) { if (ax <= y) color = ax > y - 3 || y > 29 ? 0 : 1; }             /* a triangle */
        else if (r < 960) color = r > 830 ? 0 : 1;
        if (color == 1 && which == 1 && ax < 18 && ay < 18 && ax - ay < 6 && ay - ax < 6) color = 2;
        int32_t gx = (x - 8) / 2, gy = (y - (which == 3 ? 5 : 3)) / 2;
        if (color == 1 && which > 1 && x >= 8 && x < 24 && gy >= 0 && gy < 13 && mark[gy + 1] >> gx & 1) color = which == 3 ? 0 : 2;
        if (color < 0) continue;
        p[BITS + (31 - y) * 16 + x / 2] |= (uint8_t)(color << (x & 1 ? 0 : 4));
        p[MASK + (31 - y) * 4 + x / 8] &= (uint8_t)~(0x80 >> (x & 7));
    }
    u32 h = icon_from(p, ALL);
    plat_free(p);
    return h;
}
u32 ce_LoadIconW(u32 module, u32 name) {
    if (name - 32512 > 4) return load_icon(module, name, 32);
    if (!gwe_start()) return 0;
    if (!icons[name - 32512]) icons[name - 32512] = own_icon(name - 32512);
    return icons[name - 32512];
}
u32 ce_LoadCursorW(u32 module, u32 name) {
    bool wait = !module && (name == 32514 || name == 32516 || name == 32650);
    if (!standard[wait]) standard[wait] = new_icon((icon_t){ .shape = wait ? 2 : 1, .w = 16, .hh = 16 });
    return standard[wait];                      /* one from the program looks like the arrow, for now */
}
u32 ce_LoadImageW(u32 module, u32 name, u32 type, int32_t cx, int32_t cy, u32 flags) {
    enum { IMAGE_BITMAP, IMAGE_ICON, IMAGE_CURSOR };
    (void)cy; (void)flags;
    return type == IMAGE_BITMAP ? ce_LoadBitmapW(module, name) : type == IMAGE_ICON ? load_icon(module, name, cx ? cx : 32) : type == IMAGE_CURSOR ? ce_LoadCursorW(module, name) : 0;
}
u32 ce_DestroyIcon(u32 h) {
    icon_t *i = gwe_get(h, OBJ_CURSOR);
    if (!i) return fail(ERROR_INVALID_HANDLE);
    if (h == standard[0] || h == standard[1]) return 1;
    for (u32 k = 0; k < 5; k++) if (h == icons[k]) return 1;
    if (i->color) ce_DeleteObject(i->color->h);
    if (i->mask) ce_DeleteObject(i->mask->h);
    if (cursor_now == h) cursor_now = 0;
    gwe_drop(h);
    plat_free(i);
    return 1;
}
u32 ce_DestroyCursor(u32 h) { return ce_DestroyIcon(h); }
u32 ce_CreateCursor(u32 instance, u32 x, u32 y, int32_t w, int32_t h, u32 and, u32 xor) {
    (void)instance; (void)x; (void)y;
    const uint8_t *a = G(const uint8_t, and), *b = G(const uint8_t, xor);
    bool empty = true;                          /* a program's way to hide it */
    for (int32_t i = 0; i < (w + 15) / 16 * 2 * h; i++) empty &= a[i] == 0xff && !b[i];
    return new_icon((icon_t){ .shape = empty ? 0 : 1, .w = w, .hh = h });
}
u32 ce_CreateIconIndirect(u32 info) {           /* { icon, x, y, mask, color }: it keeps copies */
    const u32 *p = G(const u32, info);
    bitmap_t *m = gwe_get(p[3], OBJ_BITMAP), *c = gwe_get(p[4], OBJ_BITMAP);
    if (!m) return fail(ERROR_INVALID_HANDLE);
    return new_icon((icon_t){ .shape = 1, .w = m->s.w, .hh = c ? m->s.h : m->s.h / 2, .color = c ? gdi_bitmap_copy(c) : NULL, .mask = gdi_bitmap_copy(m) });
}
u32 ce_GetIconInfo(u32 h, u32 info) {
    icon_t *i = gwe_get(h, OBJ_CURSOR);
    bitmap_t *c = i && i->color ? gdi_bitmap_copy(i->color) : NULL, *m = i && i->mask ? gdi_bitmap_copy(i->mask) : NULL;
    if (!i) return fail(ERROR_INVALID_HANDLE);
    u32 *p = G(u32, info);
    p[0] = 1; p[1] = (u32)i->w / 2; p[2] = (u32)i->hh / 2; p[3] = m ? m->h : 0; p[4] = c ? c->h : 0;
    return 1;
}
u32 ce_SetCursor(u32 h) {
    icon_t *i = h ? gwe_get(h, OBJ_CURSOR) : NULL;
    u32 was = cursor_now;
    if (!gwe_start()) return 0;
    cursor_now = i ? h : 0;
    gwe_cursor(i ? i->shape : 0);
    return was;
}
u32 ce_GetCursor(void) { return cursor_now; }
u32 ce_DrawIconEx(u32 hdc, int32_t x, int32_t y, u32 h, int32_t w, int32_t hh, u32 step, u32 brush, u32 flags) {
    dc_t *d = gdi_dc(hdc);
    icon_t *i = gwe_get(h, OBJ_CURSOR);
    (void)step; (void)flags;
    if (!d || !i) return 0;
    if (!w) w = i->w;
    if (!hh) hh = i->hh;
    if (brush && gdi_brush(brush)) gdi_fill_brush(d, &(rect_t){ x, y, x + w, y + hh }, gdi_brush(brush), 0xf0);
    if (i->color) gdi_draw_masked(d, x, y, w, hh, &i->color->s, i->mask ? &i->mask->s : NULL);
    return 1;
}

/* ---- accelerators ---- */

typedef struct { u32 h, n; struct { uint16_t flags, key, command; } a[]; } keys_t;
static u32 new_keys(const uint8_t *p, u32 n, u32 each) {
    keys_t *k = gwe_start() ? plat_alloc(sizeof *k + n * sizeof *k->a, 8) : NULL;
    if (!k) return 0;
    k->n = n;
    for (u32 i = 0; i < n; i++, p += each) { const uint16_t *a = (const uint16_t *)p; k->a[i].flags = (uint16_t)(a[0] & 0x1d); k->a[i].key = a[1]; k->a[i].command = a[2]; }
    k->h = gwe_new(OBJ_ACCEL, k);
    return k->h;
}
u32 ce_LoadAcceleratorsW(u32 module, u32 name) { u32 size = 0; const void *p = resource_load(module, name, RT_ACCELERATOR, &size); return p ? new_keys(p, size / 8, 8) : 0; }
u32 ce_CreateAcceleratorTableW(u32 table, u32 n) { return new_keys(G(const uint8_t, table), n, 6); }
u32 ce_DestroyAcceleratorTable(u32 h) { keys_t *k = gwe_get(h, OBJ_ACCEL); if (k) { gwe_drop(h); plat_free(k); } return k != NULL; }
u32 ce_TranslateAcceleratorW(u32 h, u32 table, u32 msg) {
    enum { FVIRTKEY = 1, FSHIFT = 4, FCONTROL = 8, FALT = 16 };
    const msg_t *m = G(const msg_t, msg);
    const keys_t *k = gwe_get(table, OBJ_ACCEL);
    if (!k || (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN && m->message != WM_CHAR && m->message != WM_SYSCHAR)) return 0;
    bool character = m->message == WM_CHAR || m->message == WM_SYSCHAR;
    u32 held = (gwe_key_down(0x10) ? FSHIFT : 0) | (gwe_key_down(0x11) ? FCONTROL : 0) | (gwe_key_down(0x12) ? FALT : 0);
    for (u32 i = 0; i < k->n; i++) {
        u32 f = k->a[i].flags;
        if (k->a[i].key != m->wparam || character != !(f & FVIRTKEY)) continue;
        if (character ? (f & FALT) != (held & FALT) : (f & (FSHIFT | FCONTROL | FALT)) != held) continue;
        gwe_send(h, WM_COMMAND, k->a[i].command | 1u << 16, 0);
        return 1;
    }
    return 0;
}

/* ---- the version ---- */

/* Whatever file is asked about, it is the program's own that is told: there is no other one here */
u32 ce_GetFileVersionInfoSizeW(u32 name, u32 none) {
    u32 n = 0;
    (void)name;
    if (none) *G(u32, none) = 0;
    return resource_load(0, 1, 16, &n) ? n : 0;                 /* RT_VERSION */
}
u32 ce_GetFileVersionInfoW(u32 name, u32 none, u32 cap, u32 to) {
    u32 n = 0;
    const void *p = resource_load(0, 1, 16, &n);
    (void)name; (void)none;
    if (p) ce_copy(G(void, to), p, n < cap ? n : cap);
    return p != NULL;
}
/* A block: its bytes, its value's length, text or not, a name; the value; the blocks in it. Each on a word's place */
u32 ce_VerQueryValueW(u32 from, u32 path, u32 to, u32 length) {
    const uint16_t *b = G(const uint16_t, from), *start = b;
    const WCHAR *s = G(const WCHAR, path);
#define WORDS(p) ((const uint16_t *)(((u32)(uintptr_t)(p) + 3) & ~3u))
    for (;;) {
        const uint16_t *value = WORDS(b + 3 + ce_wide_length(b + 3) + 1), *end = b + b[0] / 2, *k = WORDS(value + (b[2] ? b[1] : b[1] / 2));
        while (*s == '\\') s++;
        if (!*s) {
            *G(u32, to) = (u32)(uintptr_t)value;
            if (length) *G(u32, length) = b[1];
            return b[1] || b == start;
        }
        u32 n = 0;
        while (s[n] && s[n] != '\\') n++;
        while (k < end && k[0] && (ce_wide_length(k + 3) != n || ce_wide_compare(k + 3, s, n))) k = WORDS(k + k[0] / 2);
        if (k >= end || !k[0]) return fail(1813);               /* ERROR_RESOURCE_TYPE_NOT_FOUND */
        b = k;
        s += n;
    }
}
