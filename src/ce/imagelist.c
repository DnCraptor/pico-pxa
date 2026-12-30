/*
 * pico-pxa: image lists: pictures of one size, one below the other in a bitmap, with a mask where 1
 * is nothing. CE has these functions in COREDLL.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { OBJ_IMAGES = 36, ILD_MASK = 0x10, ILD_IMAGE = 0x20, SRCCOPY = 0xcc0020 };
typedef struct { u32 h; int32_t cx, cy; u32 n, room, grow, back, image, mask; uint8_t over[4]; bool kept; } images_t;

static u32 fail(u32 error) { ce_last_error = error; return 0; }
u32 ce_GetPixel(u32 hdc, int32_t x, int32_t y);
u32 ce_GetWindowDC(u32 h);
static images_t *list_of(u32 h) { images_t *m = gwe_get(h, OBJ_IMAGES); if (!m) fail(6); return m; }
static u32 dc_on(u32 bitmap) { u32 m = ce_CreateCompatibleDC(0); if (m) ce_SelectObject(m, bitmap); return m; }
static void copy(u32 to, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy) {
    u32 a = dc_on(to), b = dc_on(from);
    if (a && b) ce_BitBlt(a, x, y, w, h, b, sx, sy, SRCCOPY);
    ce_DeleteDC(a);
    ce_DeleteDC(b);
}
static void clear(u32 bitmap, int32_t y, int32_t h) {
    bitmap_t *b = gwe_get(bitmap, OBJ_BITMAP);
    if (b) for (int32_t i = y; i < y + h && i < b->s.h; i++) memset(b->s.bits + i * b->s.stride, 0, (size_t)(b->s.stride < 0 ? -b->s.stride : b->s.stride));
}
static bool resize(images_t *m, u32 room) {
    u32 hdc = ce_GetDC(0), image = ce_CreateCompatibleBitmap(hdc, m->cx, m->cy * (int32_t)room), mask = ce_CreateBitmap(m->cx, m->cy * (int32_t)room, 1, 1, 0);
    ce_ReleaseDC(0, hdc);
    if (!image || !mask) { if (image) ce_DeleteObject(image); if (mask) ce_DeleteObject(mask); return fail(8); }
    clear(image, 0, m->cy * (int32_t)room);
    clear(mask, 0, m->cy * (int32_t)room);
    if (m->n) { copy(image, 0, 0, m->cx, m->cy * (int32_t)m->n, m->image, 0, 0); copy(mask, 0, 0, m->cx, m->cy * (int32_t)m->n, m->mask, 0, 0); }
    if (m->image) { ce_DeleteObject(m->image); ce_DeleteObject(m->mask); }
    m->image = image;
    m->mask = mask;
    m->room = room;
    return true;
}
u32 ce_ImageList_Create(int32_t cx, int32_t cy, u32 flags, int32_t first, int32_t grow) {
    (void)flags;
    if (!gwe_start() || cx <= 0 || cy <= 0) return 0;
    images_t *m = plat_alloc(sizeof *m, 8);
    if (!m) return fail(8);
    *m = (images_t){ .cx = cx, .cy = cy, .grow = grow < 1 ? 4 : grow > 256 ? 256 : (u32)grow, .back = CLR_NONE };
    if (!resize(m, first < 1 ? 4 : first > 1024 ? 1024 : (u32)first) || !(m->h = gwe_new(OBJ_IMAGES, m))) { if (m->image) { ce_DeleteObject(m->image); ce_DeleteObject(m->mask); } plat_free(m); return 0; }
    return m->h;
}
u32 ce_ImageList_Destroy(u32 h) {
    images_t *m = list_of(h);
    if (!m || m->kept) return m != NULL;
    gwe_drop(h);
    ce_DeleteObject(m->image);
    ce_DeleteObject(m->mask);
    plat_free(m);
    return 1;
}
void images_keep(u32 h) { images_t *m = list_of(h); if (m) m->kept = true; }
u32 ce_ImageList_GetImageCount(u32 h) { images_t *m = list_of(h); return m ? m->n : 0; }
u32 ce_ImageList_SetImageCount(u32 h, u32 n) {
    images_t *m = list_of(h);
    if (!m || (n > m->room && !resize(m, n))) return 0;
    if (n > m->n) { clear(m->image, (int32_t)m->n * m->cy, (int32_t)(n - m->n) * m->cy); clear(m->mask, (int32_t)m->n * m->cy, (int32_t)(n - m->n) * m->cy); }
    m->n = n;
    return 1;
}
/* n more; the first one's number, or -1 */
static int32_t more(images_t *m, u32 n) {
    if (m->n + n > m->room && !resize(m, m->n + n + m->grow)) return -1;
    m->n += n;
    return (int32_t)(m->n - n);
}
static void put(images_t *m, u32 i, u32 n, u32 bitmap, u32 mask) {              /* side by side in the bitmaps */
    for (u32 k = 0; k < n; k++) {
        copy(m->image, 0, (int32_t)(i + k) * m->cy, m->cx, m->cy, bitmap, (int32_t)k * m->cx, 0);
        if (mask) copy(m->mask, 0, (int32_t)(i + k) * m->cy, m->cx, m->cy, mask, (int32_t)k * m->cx, 0);
        else clear(m->mask, (int32_t)(i + k) * m->cy, m->cy);
    }
}
static u32 images_in(const images_t *m, u32 bitmap) { const bitmap_t *b = gwe_get(bitmap, OBJ_BITMAP); return !b ? 0 : b->s.w < m->cx ? 1 : (u32)(b->s.w / m->cx); }
u32 ce_ImageList_Add(u32 h, u32 bitmap, u32 mask) {
    images_t *m = list_of(h);
    u32 n = m ? images_in(m, bitmap) : 0;
    int32_t i = n ? more(m, n) : -1;
    if (i >= 0) put(m, (u32)i, n, bitmap, gwe_get(mask, OBJ_BITMAP) ? mask : 0);
    return (u32)i;
}
/* 1 where the bitmap has that colour */
static u32 mask_of(u32 bitmap, u32 color) {
    const bitmap_t *b = gwe_get(bitmap, OBJ_BITMAP);
    u32 mask = b ? ce_CreateBitmap(b->s.w, b->s.h, 1, 1, 0) : 0, to = mask ? dc_on(mask) : 0, from = mask ? dc_on(bitmap) : 0;
    if (to && from) {
        ce_SetBkColor(from, color == CLR_DEFAULT ? ce_GetPixel(from, 0, 0) : color);
        ce_BitBlt(to, 0, 0, b->s.w, b->s.h, from, 0, 0, SRCCOPY);
    }
    if (mask) { ce_DeleteDC(to); ce_DeleteDC(from); }
    return mask;
}
u32 ce_ImageList_AddMasked(u32 h, u32 bitmap, u32 color) {
    u32 mask = color == CLR_NONE ? 0 : mask_of(bitmap, color), i = ce_ImageList_Add(h, bitmap, mask);
    if (mask) ce_DeleteObject(mask);
    return i;
}
u32 ce_ImageList_Replace(u32 h, u32 i, u32 bitmap, u32 mask) {
    images_t *m = list_of(h);
    if (!m || i >= m->n || !gwe_get(bitmap, OBJ_BITMAP)) return 0;
    put(m, i, 1, bitmap, gwe_get(mask, OBJ_BITMAP) ? mask : 0);
    return 1;
}
u32 ce_ImageList_ReplaceIcon(u32 h, u32 i, u32 icon) {
    images_t *m = list_of(h);
    u32 info[5] = { 0 };                        /* kind, x, y, mask, colours */
    if (!m || (i != ~0u && i >= m->n) || !ce_GetIconInfo(icon, P(info))) return ~0u;
    const bitmap_t *mask = gwe_get(info[3], OBJ_BITMAP);
    if (i == ~0u) i = (u32)more(m, 1);
    if (i != ~0u && mask) {
        int32_t w = mask->s.w, hh = info[4] ? mask->s.h : mask->s.h / 2, y = (int32_t)i * m->cy;
        u32 a = dc_on(m->image), b = dc_on(m->mask), and = dc_on(info[3]), xor = dc_on(info[4] ? info[4] : info[3]);
        ce_StretchBlt(a, 0, y, m->cx, m->cy, xor, 0, info[4] ? 0 : hh, w, hh, SRCCOPY);
        ce_StretchBlt(b, 0, y, m->cx, m->cy, and, 0, 0, w, hh, SRCCOPY);
        ce_DeleteDC(a); ce_DeleteDC(b); ce_DeleteDC(and); ce_DeleteDC(xor);
    }
    ce_DeleteObject(info[3]);
    if (info[4]) ce_DeleteObject(info[4]);
    return i;
}
u32 ce_ImageList_Remove(u32 h, u32 i) {
    images_t *m = list_of(h);
    if (!m || (i != ~0u && i >= m->n)) return 0;
    if (i == ~0u) { m->n = 0; return 1; }
    for (u32 k = i; k + 1 < m->n; k++) {        /* one by one: they may overlap */
        copy(m->image, 0, (int32_t)k * m->cy, m->cx, m->cy, m->image, 0, (int32_t)(k + 1) * m->cy);
        copy(m->mask, 0, (int32_t)k * m->cy, m->cx, m->cy, m->mask, 0, (int32_t)(k + 1) * m->cy);
    }
    m->n--;
    return 1;
}
u32 ce_ImageList_SetBkColor(u32 h, u32 color) { images_t *m = list_of(h); u32 was = m ? m->back : CLR_NONE; if (m) m->back = color; return was; }
u32 ce_ImageList_GetBkColor(u32 h) { images_t *m = list_of(h); return m ? m->back : CLR_NONE; }
u32 ce_ImageList_SetOverlayImage(u32 h, u32 i, u32 which) { images_t *m = list_of(h); if (!m || i >= m->n || which - 1 > 3) return 0; m->over[which - 1] = (uint8_t)(i + 1); return 1; }
u32 ce_ImageList_GetIconSize(u32 h, u32 cx, u32 cy) { images_t *m = list_of(h); if (!m) return 0; if (cx) *G(int32_t, cx) = m->cx; if (cy) *G(int32_t, cy) = m->cy; return 1; }
u32 ce_ImageList_SetIconSize(u32 h, int32_t cx, int32_t cy) {
    images_t *m = list_of(h);
    if (!m || cx <= 0 || cy <= 0) return 0;
    if (cx == m->cx && cy == m->cy) return 1;
    m->n = 0;
    m->cx = cx;
    m->cy = cy;
    return resize(m, m->room);
}
u32 ce_ImageList_GetImageInfo(u32 h, u32 i, u32 to) {
    struct { u32 image, mask, none[2]; rect_t r; } *o = G(void, to);
    images_t *m = list_of(h);
    if (!m || i >= m->n) return 0;
    o->image = m->image;
    o->mask = m->mask;
    o->r = (rect_t){ 0, (int32_t)i * m->cy, m->cx, (int32_t)(i + 1) * m->cy };
    return 1;
}

/* ---- to draw them ---- */

static surface_t part_of(u32 bitmap, const images_t *m, u32 i, int32_t sx, int32_t sy, int32_t w, int32_t h) {         /* sx: whole bytes only, else none */
    surface_t s = ((const bitmap_t *)gwe_get(bitmap, OBJ_BITMAP))->s;
    s.bits += ((int32_t)i * m->cy + sy) * s.stride + sx * s.bpp / 8;
    s.w = w;
    s.h = h;
    return s;
}
/* The dark dots grey, with a light edge below */
static void draw_gray(const images_t *m, int32_t i, u32 hdc, int32_t x, int32_t y) {
    uint8_t rows[64][8] = { { 0 } };
    u32 image = dc_on(m->image), mask = dc_on(m->mask), w = m->cx > 64 ? 64 : (u32)m->cx, h = m->cy > 64 ? 64 : (u32)m->cy;
    for (u32 r = 0; r < h; r++) for (u32 k = 0; k < w; k++) {
        u32 c = ce_GetPixel(mask, (int32_t)k, i * m->cy + (int32_t)r) & 0xff ? 0xffffff : ce_GetPixel(image, (int32_t)k, i * m->cy + (int32_t)r);
        if ((c & 0xff) * 3 + (c >> 8 & 0xff) * 6 + (c >> 16 & 0xff) < 1500) rows[r][k >> 3] |= (uint8_t)(1 << (k & 7));
    }
    ce_DeleteDC(image);
    ce_DeleteDC(mask);
    dc_t *d = gdi_dc(hdc);
    if (!d) return;
    gdi_glyph(d, x + 1, y + 1, w, h, rows[0], 8, 0xffffff);
    gdi_glyph(d, x, y, w, h, rows[0], 8, 0x808080);
}
static void draw(images_t *m, int32_t i, u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sx, int32_t sy, u32 back, u32 front, u32 style) {
    dc_t *d = gdi_dc(hdc);
    if (!d || i < 0 || (u32)i >= m->n) return;
    if (w <= 0 || w > m->cx - sx) w = m->cx - sx;
    if (h <= 0 || h > m->cy - sy) h = m->cy - sy;
    if (style & ILD_GRAY) { draw_gray(m, i, hdc, x, y); return; }
    if (style & ILD_MASK || (sx & 7)) {         /* the mask itself; what does not begin at a byte of it */
        u32 from = dc_on(style & ILD_MASK ? m->mask : m->image);
        ce_BitBlt(hdc, x, y, w, h, from, sx, i * m->cy + sy, SRCCOPY);
        ce_DeleteDC(from);
        return;
    }
    surface_t image = part_of(m->image, m, (u32)i, sx, sy, w, h), mask = part_of(m->mask, m, (u32)i, sx, sy, w, h);
    if (back == CLR_DEFAULT) back = m->back;
    if (!(style & (ILD_TRANSPARENT | ILD_IMAGE)) && back != CLR_NONE) gdi_fill(d, &(rect_t){ x, y, x + w, y + h }, gdi_rgb(back));
    if (w > 0 && h > 0) gdi_draw_masked(d, x, y, w, h, &image, style & ILD_IMAGE ? NULL : &mask);
    if (style & (ILD_BLEND25 | ILD_BLEND50) && front != CLR_NONE && w <= 64) {  /* every second dot of what is there */
        u32 rgb = front == CLR_DEFAULT ? gdi_system_color(COLOR_HIGHLIGHT) : gdi_rgb(front);
        for (int32_t j = 0; j < h; j++) {
            uint8_t row[8];
            const uint8_t *k = mask.bits + j * mask.stride;
            for (int32_t b = 0; b < (w + 7) / 8; b++) { uint8_t v = 0; for (int32_t t = 0; t < 8; t++) if (!(k[b] >> (7 - t) & 1) && (t + j) & 1) v |= (uint8_t)(1 << t); row[b] = v; }
            gdi_glyph(d, x, y + j, (u32)w, 1, row, 8, rgb);
        }
    }
    u32 over = style >> 8 & 15;
    if (over && over <= 4 && m->over[over - 1]) draw(m, m->over[over - 1] - 1, hdc, x, y, w, h, sx, sy, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
}
void images_draw(u32 list, int32_t i, u32 hdc, int32_t x, int32_t y, u32 style) { images_t *m = gwe_get(list, OBJ_IMAGES); if (m) draw(m, i, hdc, x, y, 0, 0, 0, 0, CLR_DEFAULT, CLR_DEFAULT, style); }
bool images_size(u32 list, int32_t *w, int32_t *h) { images_t *m = gwe_get(list, OBJ_IMAGES); *w = m ? m->cx : 0; *h = m ? m->cy : 0; return m; }
u32 ce_ImageList_DrawEx(u32 h, int32_t i, u32 hdc, int32_t x, int32_t y, int32_t dx, int32_t dy, u32 back, u32 front, u32 style) {
    images_t *m = list_of(h);
    if (!m || i < 0 || (u32)i >= m->n) return 0;
    draw(m, i, hdc, x, y, dx, dy, 0, 0, back, front, style);
    return 1;
}
u32 ce_ImageList_Draw(u32 h, int32_t i, u32 hdc, int32_t x, int32_t y, u32 style) { return ce_ImageList_DrawEx(h, i, hdc, x, y, 0, 0, CLR_DEFAULT, CLR_DEFAULT, style); }
u32 ce_ImageList_DrawIndirect(u32 params) {
    const struct { u32 size, list; int32_t i; u32 hdc; int32_t x, y, cx, cy, sx, sy; u32 back, front, style, rop; } *p = G(const void, params);
    images_t *m = list_of(p->list);
    if (!m || p->i < 0 || (u32)p->i >= m->n) return 0;
    draw(m, p->i, p->hdc, p->x, p->y, p->cx, p->cy, p->sx, p->sy, p->back, p->front, p->style);
    return 1;
}

/* ---- from one to another ---- */

u32 ce_ImageList_GetIcon(u32 h, u32 i, u32 flags) {
    images_t *m = list_of(h);
    (void)flags;
    if (!m || i >= m->n) return 0;
    u32 hdc = ce_GetDC(0), info[5] = { 1, 0, 0, ce_CreateBitmap(m->cx, m->cy, 1, 1, 0), ce_CreateCompatibleBitmap(hdc, m->cx, m->cy) }, icon = 0;
    ce_ReleaseDC(0, hdc);
    if (info[3] && info[4]) {
        copy(info[3], 0, 0, m->cx, m->cy, m->mask, 0, (int32_t)i * m->cy);
        copy(info[4], 0, 0, m->cx, m->cy, m->image, 0, (int32_t)i * m->cy);
        icon = ce_CreateIconIndirect(P(info));
    }
    if (info[3]) ce_DeleteObject(info[3]);
    if (info[4]) ce_DeleteObject(info[4]);
    return icon;
}
u32 ce_ImageList_Duplicate(u32 h) {
    images_t *m = list_of(h);
    u32 to = m ? ce_ImageList_Create(m->cx, m->cy, 1, (int32_t)m->room, (int32_t)m->grow) : 0;
    images_t *t = to ? list_of(to) : NULL;
    if (!t) return 0;
    t->n = m->n;
    t->back = m->back;
    memcpy(t->over, m->over, sizeof t->over);
    copy(t->image, 0, 0, m->cx, m->cy * (int32_t)m->n, m->image, 0, 0);
    copy(t->mask, 0, 0, m->cx, m->cy * (int32_t)m->n, m->mask, 0, 0);
    return to;
}
static void one_to(images_t *t, u32 i, const images_t *f, u32 k) {
    copy(t->image, 0, (int32_t)i * t->cy, t->cx, t->cy, f->image, 0, (int32_t)k * f->cy);
    copy(t->mask, 0, (int32_t)i * t->cy, t->cx, t->cy, f->mask, 0, (int32_t)k * f->cy);
}
u32 ce_ImageList_Copy(u32 to, u32 i, u32 from, u32 k, u32 swap) {
    images_t *t = list_of(to), *f = list_of(from);
    if (!t || !f || i >= t->n || k >= f->n) return 0;
    if (swap) {
        int32_t spare = more(t, 1);
        if (spare < 0) return 0;
        one_to(t, (u32)spare, t, i);
        one_to(t, i, f, k);
        one_to(f, k, t, (u32)spare);
        t->n--;
    } else one_to(t, i, f, k);
    return 1;
}
/* The other image of the pair, for a drag: every second dot of it */
u32 ce_ImageList_CopyDitherImage(u32 to, u32 i, int32_t x, int32_t y, u32 from, u32 k, u32 style) { (void)x; (void)y; (void)style; return ce_ImageList_Copy(to, i & 0xffff, from, k, 0); }
u32 ce_ImageList_Merge(u32 a, u32 i, u32 b, u32 k, int32_t dx, int32_t dy) {    /* the second one over the first */
    images_t *m = list_of(a), *n = list_of(b);
    if (!m || !n || i >= m->n || k >= n->n) return 0;
    int32_t x = dx < 0 ? -dx : 0, y = dy < 0 ? -dy : 0, w = x + m->cx > x + dx + n->cx ? x + m->cx : x + dx + n->cx, h = y + m->cy > y + dy + n->cy ? y + m->cy : y + dy + n->cy;
    u32 to = ce_ImageList_Create(w, h, 1, 1, 1);
    images_t *t = to ? list_of(to) : NULL;
    if (!t) return 0;
    t->n = 1;
    u32 mask = dc_on(t->mask), image = dc_on(t->image), from = dc_on(m->mask);
    ce_FillRect(mask, P(&(rect_t){ 0, 0, w, h }), ce_GetStockObject(0));         /* white: nothing */
    ce_BitBlt(mask, x, y, m->cx, m->cy, from, 0, (int32_t)i * m->cy, SRCCOPY);
    ce_SelectObject(from, n->mask);
    ce_BitBlt(mask, x + dx, y + dy, n->cx, n->cy, from, 0, (int32_t)k * n->cy, 0x8800c6);        /* SRCAND */
    draw(m, (int32_t)i, image, x, y, 0, 0, 0, 0, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
    draw(n, (int32_t)k, image, x + dx, y + dy, 0, 0, 0, 0, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
    ce_DeleteDC(mask); ce_DeleteDC(image); ce_DeleteDC(from);
    return to;
}
u32 ce_ImageList_LoadImage(u32 instance, u32 name, int32_t cx, int32_t grow, u32 color, u32 type, u32 flags) {
    (void)type; (void)flags;                    /* IMAGE_BITMAP */
    if (instance == ~0u && name < 8) { cx = 16; color = 0xc0c0c0; }             /* HINST_COMMCTRL: IDB_STD_xxx, IDB_VIEW_xxx */
    u32 bitmap = instance == ~0u ? icons_bitmap(name & 4 ? VIEW_ICONS : 0, name & 4 ? SHELL_ICONS - VIEW_ICONS : VIEW_ICONS) : ce_LoadBitmapW(instance, name);
    const bitmap_t *b = gwe_get(bitmap, OBJ_BITMAP);
    if (!b) return 0;
    u32 h = ce_ImageList_Create(cx > 0 ? cx : b->s.h, b->s.h, 1, cx > 0 ? b->s.w / cx : 4, grow);
    if (h) ce_ImageList_AddMasked(h, bitmap, color);
    ce_DeleteObject(bitmap);
    return h;
}
u32 icons_bitmap(u32 first, u32 n) {
    static const uint8_t rgb[16][3] = { { 0, 0, 0 }, { 0, 0, 128 }, { 0, 128, 0 }, { 0, 128, 128 }, { 128, 0, 0 }, { 128, 0, 128 }, { 128, 128, 0 }, { 192, 192, 192 },
        { 128, 128, 128 }, { 0, 0, 255 }, { 0, 255, 0 }, { 0, 255, 255 }, { 255, 0, 0 }, { 255, 0, 255 }, { 255, 255, 0 }, { 255, 255, 255 } };
    u32 hdc = ce_GetDC(0), h = ce_CreateCompatibleBitmap(hdc, 16 * (int32_t)n, 15), m = h ? dc_on(h) : 0;
    dc_t *d = m ? gdi_dc(m) : NULL;
    ce_ReleaseDC(0, hdc);
    if (d) for (u32 i = 0; i < n && first + i < ICONS; i++) for (int32_t y = 0; y < 15; y++) for (int32_t x = 0; x < 16; x++) {
        const uint8_t *c = rgb[ce_icons[first + i][y] >> (60 - 4 * x) & 15];
        int32_t at = (int32_t)i * 16 + x;
        gdi_fill(d, &(rect_t){ at, y, at + 1, y + 1 }, (u32)c[0] << 16 | (u32)c[1] << 8 | c[2]);
    }
    if (m) ce_DeleteDC(m);
    return h;
}

/* ---- to drag one ---- */

static struct { u32 list, wnd, under; int32_t i, hx, hy, x, y; bool shown; } D;         /* under: what the picture covers */
static void drag_draw(bool on) {
    images_t *m = gwe_get(D.list, OBJ_IMAGES);
    if (!m || !D.under || on == D.shown) return;
    u32 hdc = D.wnd ? ce_GetWindowDC(D.wnd) : ce_GetDC(0), u = dc_on(D.under);
    if (on) {
        ce_BitBlt(u, 0, 0, m->cx, m->cy, hdc, D.x - D.hx, D.y - D.hy, SRCCOPY);
        draw(m, D.i, hdc, D.x - D.hx, D.y - D.hy, 0, 0, 0, 0, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
    } else ce_BitBlt(hdc, D.x - D.hx, D.y - D.hy, m->cx, m->cy, u, 0, 0, SRCCOPY);
    ce_DeleteDC(u);
    ce_ReleaseDC(D.wnd, hdc);
    D.shown = on;
}
void ce_ImageList_EndDrag(void) { drag_draw(false); if (D.under) ce_DeleteObject(D.under); memset(&D, 0, sizeof D); }
u32 ce_ImageList_BeginDrag(u32 h, int32_t i, int32_t hx, int32_t hy) {
    images_t *m = list_of(h);
    if (!m || i < 0 || (u32)i >= m->n) return 0;
    ce_ImageList_EndDrag();
    u32 hdc = ce_GetDC(0);
    D.under = ce_CreateCompatibleBitmap(hdc, m->cx, m->cy);
    ce_ReleaseDC(0, hdc);
    D.list = h; D.i = i; D.hx = hx; D.hy = hy;
    return D.under != 0;
}
u32 ce_ImageList_DragEnter(u32 h, int32_t x, int32_t y) { drag_draw(false); D.wnd = h; D.x = x; D.y = y; drag_draw(true); return 1; }
u32 ce_ImageList_DragMove(int32_t x, int32_t y) { drag_draw(false); D.x = x; D.y = y; drag_draw(true); return 1; }
u32 ce_ImageList_DragLeave(u32 h) { (void)h; drag_draw(false); return 1; }
u32 ce_ImageList_DragShowNolock(u32 on) { drag_draw(on); return 1; }
u32 ce_ImageList_SetDragCursorImage(u32 h, int32_t i, int32_t hx, int32_t hy) { (void)h; (void)i; (void)hx; (void)hy; return 1; }        /* the pointer stays what it is */
u32 ce_ImageList_GetDragImage(u32 at, u32 hot) { if (at) *G(point_t, at) = (point_t){ D.x, D.y }; if (hot) *G(point_t, hot) = (point_t){ D.hx, D.hy }; return D.list; }
