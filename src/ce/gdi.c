/*
 * pico-pxa: drawing: device contexts, bitmaps, brushes, pens, palettes, blits and shapes.
 * SPDX-License-Identifier: MIT
 *
 * The screen has 16 bits a pixel (5-6-5) and is in SRAM; there is no other copy of it. Bitmaps may
 * have 1, 4, 8, 16, 24 or 32. Every operation goes row by row over the rectangles of the DC's clip
 * region: a plain copy or fill in one go, anything else as native pixels of the destination,
 * a few at a time, through the ROP3 code's truth table.
 */
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;

enum { ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87 };
enum { SRCCOPY = 0xcc, PATCOPY = 0xf0 };        /* a ROP3 code is its bits 16-23 */
enum { CHUNK = 160 };                           /* pixels at a time */
static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* ---- handles ---- */

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
enum { HANDLES = 1024 };
static struct { void *p; uint16_t gen; uint8_t kind; } handles[HANDLES] CE_COLD_BSS;
static u32 last_handle;

u32 gwe_new(u32 kind, void *p) {
    for (u32 k = 0; k < HANDLES; k++) {
        u32 i = last_handle = (last_handle + 1) % HANDLES;
        if (handles[i].kind) continue;
        handles[i].p = p;
        handles[i].kind = (uint8_t)kind;
        handles[i].gen = (handles[i].gen + 1) & 0x7fff;
        if (!handles[i].gen) handles[i].gen = 1;
        return (u32)handles[i].gen << 16 | i << 2 | 2;
    }
    return fail(ERROR_NOT_ENOUGH_MEMORY);
}
void *gwe_any(u32 h, u32 *kind) {
    u32 i = (h & 0xffff) >> 2;
    if (i >= HANDLES || !handles[i].kind || ((u32)handles[i].gen << 16 | i << 2 | 2) != h) return NULL;
    *kind = handles[i].kind;
    return handles[i].p;
}
void *gwe_get(u32 h, u32 kind) { u32 k; void *p = gwe_any(h, &k); return p && k == kind ? p : NULL; }
void gwe_drop(u32 h) { u32 k; if (gwe_any(h, &k)) handles[(h & 0xffff) >> 2].kind = 0; }

/* ---- pixels ---- */

surface_t gdi_screen;
rect_t gdi_screen_rect;
static u32 *scratch;                            /* the platform's fast memory: four rows of CHUNK, a table */
static bitmap_t no_bitmap;                      /* a new memory DC's: one black dot */

static inline u32 to_rgb(const surface_t *s, u32 v) {
    switch (s->bpp) {
    case 16: {
        u32 r = s->x555 ? v >> 10 & 31 : v >> 11, g = s->x555 ? (v >> 5 & 31) << 1 : v >> 5 & 63, b = v & 31;
        return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
    }
    case 24: case 32: return v & 0xffffff;
    default: return s->colors ? s->colors[v] : v ? 0xffffff : 0;
    }
}
static u32 distance(u32 a, u32 b) {
    int r = (int)(a >> 16 & 255) - (int)(b >> 16 & 255), g = (int)(a >> 8 & 255) - (int)(b >> 8 & 255), x = (int)(a & 255) - (int)(b & 255);
    return (u32)(r * r + g * g + x * x);
}
static u32 nearest(const u32 *colors, u32 n, u32 rgb) {
    u32 best = 0, d = ~0u;
    for (u32 i = 0; i < n && d; i++) { u32 e = distance(colors[i], rgb); if (e < d) { d = e; best = i; } }
    return best;
}
static u32 from_rgb(const surface_t *s, u32 c) {
    switch (s->bpp) {
    case 16: return s->x555 ? (c >> 9 & 0x7c00) | (c >> 6 & 0x3e0) | (c >> 3 & 31) : (c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 31);
    case 24: case 32: return c;
    default: return s->colors ? nearest(s->colors, 1u << s->bpp, c) : (c >> 16) + (c >> 7 & 0x1fe) + (c & 255) >= 512;
    }
}
static uint8_t *line(const surface_t *s, int32_t y) { return s->bits + y * s->stride; }

/* n native pixels from (x, y) on; x in 1/65536 when stretched */
static void fetch(const surface_t *s, int32_t x, int32_t y, u32 n, u32 *to) {
    const uint8_t *p = line(s, y);
    switch (s->bpp) {
    case 1: for (; n--; x++) *to++ = p[x >> 3] >> (7 - (x & 7)) & 1; break;
    case 2: for (; n--; x++) *to++ = p[x >> 2] >> (6 - (x & 3) * 2) & 3; break;
    case 4: for (; n--; x++) *to++ = p[x >> 1] >> (x & 1 ? 0 : 4) & 15; break;
    case 8: for (p += x; n--;) *to++ = *p++; break;
    case 16: for (const uint16_t *q = (const uint16_t *)p + x; n--;) *to++ = *q++; break;
    case 24: for (p += x * 3; n--; p += 3) *to++ = p[0] | p[1] << 8 | p[2] << 16; break;
    default: memcpy(to, (const u32 *)p + x, n * 4); break;
    }
}
static void fetch_stretched(const surface_t *s, int64_t at, int64_t step, int32_t y, u32 n, u32 *to) {
    for (; n--; at += step) fetch(s, (int32_t)(at >> 32), y, 1, to++);
}
static void store(const surface_t *s, int32_t x, int32_t y, u32 n, const u32 *from) {
    uint8_t *p = line(s, y);
    switch (s->bpp) {
    case 1: for (; n--; x++) { uint8_t m = 0x80 >> (x & 7); p[x >> 3] = *from++ & 1 ? p[x >> 3] | m : p[x >> 3] & ~m; } break;
    case 2: for (; n--; x++) { u32 k = 6 - (x & 3) * 2; p[x >> 2] = (uint8_t)((p[x >> 2] & ~(3 << k)) | (*from++ & 3) << k); } break;
    case 4: for (; n--; x++) { u32 k = x & 1 ? 0 : 4; p[x >> 1] = (uint8_t)((p[x >> 1] & ~(15 << k)) | (*from++ & 15) << k); } break;
    case 8: for (p += x; n--;) *p++ = (uint8_t)*from++; break;
    case 16: for (uint16_t *q = (uint16_t *)p + x; n--;) *q++ = (uint16_t)*from++; break;
    case 24: for (p += x * 3; n--; p += 3, from++) { p[0] = (uint8_t)*from; p[1] = (uint8_t)(*from >> 8); p[2] = (uint8_t)(*from >> 16); } break;
    default: memcpy((u32 *)p + x, from, n * 4); break;
    }
}

/* From one surface's native pixels to another's */
typedef struct { const surface_t *from, *to; enum { SAME, TABLE, TO_MONO, ANY } how; u32 back; u32 *table; } change_t;
static change_t change(const surface_t *from, const surface_t *to, const dc_t *d, u32 source_back) {
    change_t c = { from, to, ANY, 0, scratch + 4 * CHUNK };
    if (from->bpp == 1 && to->bpp > 1 && !from->colors) {       /* a mask: 0 is the text's colour, 1 the background's */
        c.how = TABLE;
        c.table[0] = from_rgb(to, d->text);
        c.table[1] = from_rgb(to, d->back);
    } else if (to->bpp == 1 && from->bpp > 1 && !to->colors) {  /* and the way back: what has the source's background is 1 */
        c.how = TO_MONO;
        c.back = from_rgb(from, source_back);
    } else if (from->bpp == to->bpp && from->x555 == to->x555 &&
               (from->bpp > 8 || from->colors == to->colors || (from->colors && to->colors && !memcmp(from->colors, to->colors, 4u << from->bpp)))) c.how = SAME;
    else if (from->bpp <= 8) {
        c.how = TABLE;
        for (u32 i = 0; i < 1u << (from->bpp > 4 ? 0 : from->bpp); i++) c.table[i] = from_rgb(to, to_rgb(from, i));
        if (from->bpp == 8) for (u32 i = 0, last = 0, v = from_rgb(to, 0); i < 256; i++) {     /* many are equal */
            u32 rgb = to_rgb(from, i);
            if (rgb != last) v = from_rgb(to, last = rgb);
            c.table[i] = v;
        }
    }
    return c;
}
static void changed(const change_t *c, u32 *p, u32 n) {
    switch (c->how) {
    case SAME: break;
    case TABLE: for (; n--; p++) *p = c->table[*p]; break;
    case TO_MONO: for (; n--; p++) *p = *p == c->back; break;
    case ANY:
        if (c->from->bpp >= 24 && c->to->bpp == 16 && !c->to->x555) { for (; n--; p++) *p = (*p >> 8 & 0xf800) | (*p >> 5 & 0x7e0) | (*p >> 3 & 31); break; }
        for (; n--; p++) *p = from_rgb(c->to, to_rgb(c->from, *p));
        break;
    }
}

static u32 rop3(u32 code, u32 p, u32 s, u32 d) {
    u32 r = 0;
    if (code & 0x01) r |= ~p & ~s & ~d;
    if (code & 0x02) r |= ~p & ~s & d;
    if (code & 0x04) r |= ~p & s & ~d;
    if (code & 0x08) r |= ~p & s & d;
    if (code & 0x10) r |= p & ~s & ~d;
    if (code & 0x20) r |= p & ~s & d;
    if (code & 0x40) r |= p & s & ~d;
    if (code & 0x80) r |= p & s & d;
    return r;
}
static bool needs_source(u32 code) { return (code >> 2 & 0x33) != (code & 0x33); }
static bool needs_pattern(u32 code) { return code >> 4 != (code & 15); }
static bool needs_dest(u32 code) { return (code >> 1 & 0x55) != (code & 0x55); }

static void fill_row(const surface_t *s, int32_t x, int32_t y, u32 n, u32 v) {
    uint8_t *p = line(s, y);
    if (s->bpp == 16) {
        uint16_t *q = (uint16_t *)p + x;
        if (n && (uintptr_t)q & 2) { *q++ = (uint16_t)v; n--; }
        u32 *w = (u32 *)q, two = v | v << 16;
        for (; n >= 8; n -= 8, w += 4) { w[0] = two; w[1] = two; w[2] = two; w[3] = two; }
        for (q = (uint16_t *)w; n--;) *q++ = (uint16_t)v;
    } else if (s->bpp == 8) memset(p + x, (int)v, n);
    else for (u32 *t = scratch; n;) {
        u32 k = n < CHUNK ? n : CHUNK;
        for (u32 i = 0; i < k; i++) t[i] = v;
        store(s, x, y, k, t);
        x += (int32_t)k;
        n -= k;
    }
}

/* What is drawn: a rectangle of the surface, with a source and a brush where the code needs them */
typedef struct {
    rect_t to;
    u32 code;
    const surface_t *from;                      /* its part at (sx, sy), (sw, sh) large; negative: mirrored */
    int32_t sx, sy, sw, sh;
    u32 from_back;
    const brush_t *brush;
    const surface_t *mask;                      /* one bit: 1 this code, 0 mask_code */
    int32_t mx, my;
    u32 mask_code;
    bool keyed;                                 /* source pixels of this colour are not drawn */
    u32 key;
} job_t;

static void draw_rect(dc_t *d, const job_t *j, const rect_t *r, const change_t *c, const change_t *pattern, bool upwards) {
    const surface_t *s = d->s;
    int32_t w = j->to.r - j->to.l, h = j->to.b - j->to.t;
    bool stretched = j->from && (j->sw != w || j->sh != h);
    /* Upwards, so that a source pixel starts at the right place: w squared is below 2^32 */
    int64_t step = !stretched ? 0 : j->sw < 0 ? -(((-(int64_t)j->sw << 32) + w - 1) / w) : (((int64_t)j->sw << 32) + w - 1) / w;
    u32 solid = j->brush ? from_rgb(s, j->brush->rgb) : 0, wide = s->bpp == 32 ? ~0u : (1u << s->bpp) - 1;
    const surface_t *pat = j->brush && j->brush->pattern ? &j->brush->pattern->s : NULL;
    bool plain = !j->mask && !j->keyed;
    bool fill = plain && !needs_source(j->code) && !needs_dest(j->code) && (!pat || !needs_pattern(j->code));
    if (fill) solid = rop3(j->code, solid, 0, 0) & wide;
    u32 *S = scratch, *P = S + CHUNK, *D = P + CHUNK, *M = D + CHUNK;
    for (int32_t k = 0; k < r->b - r->t; k++) {
        int32_t y = upwards ? r->b - 1 - k : r->t + k, x = r->l;
        u32 n = (u32)(r->r - r->l);
        int32_t sy = !j->from ? 0 : stretched ? j->sy + (int32_t)((int64_t)(y - j->to.t) * j->sh / h) - (j->sh < 0) : j->sy + y - j->to.t;
        if (fill) { fill_row(s, x, y, n, solid); continue; }
        if (plain && j->code == SRCCOPY && !stretched && c->how == SAME && s->bpp >= 8) {
            u32 b = s->bpp / 8;
            ce_copy(line(s, y) + x * (int32_t)b, line(j->from, sy) + (j->sx + x - j->to.l) * (int32_t)b, n * b);
            continue;
        }
        while (n) {
            u32 m = n < CHUNK ? n : CHUNK;
            if (j->from) {
                if (stretched) fetch_stretched(j->from, ((int64_t)j->sx << 32) - (step < 0) + (x - j->to.l) * step, step, sy, m, S);
                else fetch(j->from, j->sx + x - j->to.l, sy, m, S);
                if (j->keyed) for (u32 i = 0; i < m; i++) M[i] = to_rgb(j->from, S[i]) != j->key;
                changed(c, S, m);
            }
            if (plain && j->code == SRCCOPY) { store(s, x, y, m, S); x += (int32_t)m; n -= m; continue; }
            if (pat) {
                int32_t py = (y - d->brush_origin.y - d->oy) % pat->h, px = (x - d->brush_origin.x - d->ox) % pat->w;
                if (py < 0) py += pat->h;
                if (px < 0) px += pat->w;
                for (u32 i = 0; i < m; i++) { fetch(pat, px, py, 1, P + i); if (++px == pat->w) px = 0; }
                changed(pattern, P, m);
            } else for (u32 i = 0; i < m; i++) P[i] = solid;
            fetch(s, x, y, m, D);
            if (j->mask) fetch(j->mask, j->mx + x - j->to.l, j->my + y - j->to.t, m, M);
            for (u32 i = 0; i < m; i++) {
                if (j->keyed && !M[i]) S[i] = D[i];
                else S[i] = rop3(j->mask && !M[i] ? j->mask_code : j->code, P[i], S[i], D[i]) & wide;
            }
            store(s, x, y, m, S);
            x += (int32_t)m;
            n -= m;
        }
    }
}

/* j->to: on the surface */
static void draw(dc_t *d, const job_t *j) {
    const surface_t *f = j->from;
    if (rect_empty(&j->to)) return;
    rect_t to = j->to;
    if (f && j->sw == to.r - to.l && j->sh == to.b - to.t) {    /* only what there is: outside of it nothing is drawn */
        rect_t have = { to.l - j->sx, to.t - j->sy, to.l - j->sx + f->w, to.t - j->sy + f->h };
        if (!rect_and(&to, &to, &have)) return;
    } else if (f) {
        int32_t l = j->sw < 0 ? j->sx + j->sw : j->sx, r = j->sw < 0 ? j->sx : j->sx + j->sw, t = j->sh < 0 ? j->sy + j->sh : j->sy, b = j->sh < 0 ? j->sy : j->sy + j->sh;
        if (l < 0 || t < 0 || r > f->w || b > f->h) return;
    }
    if (j->mask) {
        rect_t have = { j->to.l - j->mx, j->to.t - j->my, j->to.l - j->mx + j->mask->w, j->to.t - j->my + j->mask->h };
        if (!rect_and(&to, &to, &have)) return;
    }
    if (!rect_and(&to, &to, &d->clip.box)) return;
    change_t c = { 0 }, p = { 0 };
    u32 colours[2];
    if (j->brush && j->brush->pattern) {        /* its table must not be the source's */
        p = change(&j->brush->pattern->s, d->s, d, 0);
        if (p.how == TABLE && f) {
            if (p.from->bpp == 1) { memcpy(colours, p.table, sizeof colours); p.table = colours; }
            else p.how = ANY;
        }
    }
    if (f) c = change(f, d->s, d, j->from_back);
    /* The same surface, overlapping: from the end that is not overwritten, and in one piece */
    bool same = f && f->bits == d->s->bits, upwards = same && j->sy < j->to.t;
    job_t k = *j;
    surface_t copy = { 0 };
    if (same && d->clip.n > 1) {
        copy = *f;
        copy.stride = f->stride < 0 ? -f->stride : f->stride;
        copy.bits = plat_alloc((u32)(copy.stride * f->h), 8);
        if (copy.bits) { for (int32_t y = 0; y < f->h; y++) memcpy(copy.bits + y * copy.stride, line(f, y), (u32)copy.stride); k.from = &copy; }
    }
    for (u32 i = 0; i < d->clip.n; i++) {
        rect_t r;
        if (rect_and(&r, &to, &d->clip.r[i])) draw_rect(d, &k, &r, &c, &p, upwards);
    }
    if (copy.bits) plat_free(copy.bits);
}
static rect_t placed(const dc_t *d, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    x += d->ox + d->viewport.x;
    y += d->oy + d->viewport.y;
    return (rect_t){ x, y, x + w, y + h };
}

void gdi_fill_brush(dc_t *d, const rect_t *r, const brush_t *b, u32 code) {
    if (!b || (b->style == 1 && needs_pattern(code))) return;
    job_t j = { .to = rect_moved(r, d->ox + d->viewport.x, d->oy + d->viewport.y), .code = code, .brush = b };
    draw(d, &j);
}
void gdi_fill(dc_t *d, const rect_t *r, u32 rgb) {
    brush_t b = { .rgb = rgb };
    gdi_fill_brush(d, r, &b, PATCOPY);
}
void gdi_copy(dc_t *d, int32_t x, int32_t y, int32_t w, int32_t h, const surface_t *from, int32_t sx, int32_t sy) {
    job_t j = { .to = placed(d, x, y, w, h), .code = SRCCOPY, .from = from, .sx = sx, .sy = sy, .sw = w, .sh = h };
    draw(d, &j);
}
void gdi_glyph(dc_t *d, int32_t x, int32_t y, u32 w, u32 h, const uint8_t *bits, u32 pitch, u32 rgb) {
    rect_t all = placed(d, x, y, (int32_t)w, (int32_t)h);
    u32 v = from_rgb(d->s, rgb);
    for (u32 i = 0; i < d->clip.n; i++) {
        rect_t r;
        if (!rect_and(&r, &all, &d->clip.r[i])) continue;
        for (int32_t py = r.t; py < r.b; py++) {
            const uint8_t *g = bits + (u32)(py - all.t) * pitch;
            for (int32_t px = r.l; px < r.r; px++) {
                u32 k = (u32)(px - all.l);
                if (g[k >> 3] >> (k & 7) & 1) { if (d->s->bpp == 16) ((uint16_t *)line(d->s, py))[px] = (uint16_t)v; else store(d->s, px, py, 1, &v); }
            }
        }
    }
}

void gdi_glyph_smooth(dc_t *d, int32_t x, int32_t y, u32 w, u32 h, const uint8_t *bits, u32 pitch, u32 rgb) {
    static const uint8_t share[16] = { 0, 2, 4, 6, 9, 11, 13, 15, 17, 19, 21, 23, 26, 28, 30, 32 };    /* of 32 */
    enum { APART = 0x07e0f81f };                /* a 565 colour with room between its parts */
    rect_t all = placed(d, x, y, (int32_t)w, (int32_t)h);
    const bool fast = d->s->bpp == 16 && !d->s->x555;
    u32 v = from_rgb(d->s, rgb), ink = (v | v << 16) & APART;
    for (u32 i = 0; i < d->clip.n; i++) {
        rect_t r;
        if (!rect_and(&r, &all, &d->clip.r[i])) continue;
        for (int32_t py = r.t; py < r.b; py++) {
            const uint8_t *g = bits + (u32)(py - all.t) * pitch;
            uint16_t *to = (uint16_t *)line(d->s, py);
            for (int32_t px = r.l; px < r.r; px++) {
                u32 k = (u32)(px - all.l), a = share[g[k >> 1] >> (k & 1) * 4 & 15];
                if (!a) continue;
                if (fast) {
                    if (a == 32) { to[px] = (uint16_t)v; continue; }
                    u32 was = (to[px] | (u32)to[px] << 16) & APART;
                    was = (was + (((ink - was) * a) >> 5)) & APART;
                    to[px] = (uint16_t)(was | was >> 16);
                } else {
                    u32 p, c = 0;
                    fetch(d->s, px, py, 1, &p);
                    p = to_rgb(d->s, p);
                    for (u32 shift = 0; shift < 24; shift += 8) c |= ((p >> shift & 255) * (32 - a) + (rgb >> shift & 255) * a) / 32 << shift;
                    p = from_rgb(d->s, c);
                    store(d->s, px, py, 1, &p);
                }
            }
        }
    }
}

/* What is on the screen goes along with a window: g is where it comes to. One rectangle after the
 * other, first one that covers nothing which has still to move: with rectangles there always is one. */
void gdi_screen_move(const region_t *g, int32_t dx, int32_t dy) {
    u32 left = g->n;
    rect_t *r = left ? plat_alloc(left * sizeof *r, 8) : NULL;
    if (!r) return;
    memcpy(r, g->r, left * sizeof *r);
    while (left) {
        u32 i = 0;
        for (; i + 1 < left; i++) {
            bool free = true;
            for (u32 k = 0; k < left && free; k++) { rect_t from = rect_moved(&r[k], -dx, -dy), both; free = k == i || !rect_and(&both, &r[i], &from); }
            if (free) break;
        }
        const rect_t t = r[i];
        for (int32_t k = 0, h = t.b - t.t; k < h; k++) {
            int32_t y = dy > 0 ? t.b - 1 - k : t.t + k;
            ce_copy((uint16_t *)line(&gdi_screen, y) + t.l, (uint16_t *)line(&gdi_screen, y - dy) + t.l - dx, (u32)(t.r - t.l) * 2);
        }
        r[i] = r[--left];
    }
    plat_free(r);
}

void gdi_draw_masked(dc_t *d, int32_t x, int32_t y, int32_t w, int32_t h, const surface_t *from, const surface_t *mask) {
    for (int32_t j = 0; j < h; j++) for (int32_t i = 0; i < w; i++) {
        u32 v, sx = (u32)(i * from->w / w), sy = (u32)(j * from->h / h);
        if (mask) { fetch(mask, (int32_t)sx, (int32_t)sy, 1, &v); if (v) continue; }
        fetch(from, (int32_t)sx, (int32_t)sy, 1, &v);
        gdi_fill(d, &(rect_t){ x + i, y + j, x + i + 1, y + j + 1 }, to_rgb(from, v));
    }
}

/* ---- objects ---- */

/* The system's colours, COLOR_SCROLLBAR (0) to COLOR_STATICTEXT (26) */
static u32 colors[27];
static const u32 color_defaults[27] = { 0xc0c0c0, 0x008080, 0x000080, 0x808080, 0xc0c0c0, 0xffffff, 0x000000, 0x000000, 0x000000, 0xffffff,
    0xc0c0c0, 0xc0c0c0, 0x808080, 0x000080, 0xffffff, 0xc0c0c0, 0x808080, 0x808080, 0x000000, 0xc0c0c0, 0xffffff, 0x000000, 0xc0c0c0,
    0x000000, 0xffffe1, 0xc0c0c0, 0x000000 };
u32 gdi_system_color(u32 i) { i &= 0x3fffffff; return i < 27 ? colors[i] : 0; }

/* The stock: brushes 0-5, pens 6-8, the font 13 and the palette 15 */
static brush_t stock_brushes[6], system_brushes[27];
static pen_t stock_pens[3];
static font_t stock_font;
static palette_t *stock_palette;
enum { MAX_OBJECT_SIZE = 0x02000000 };

static void *made(u32 kind, void *p) {          /* its first word is the handle */
    if (!p) { fail(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    u32 h = gwe_new(kind, p);
    if (!h) { plat_free(p); return NULL; }
    *(u32 *)p = h;
    return p;
}
static void *new_object(u32 bytes) {
    if (!gwe_start()) return NULL;
    void *p = plat_alloc(bytes, 8);
    if (p) memset(p, 0, bytes);
    return p;
}

brush_t *gdi_brush(u32 h) {
    if (h & 0x40000000) { u32 i = h & 0x3fffffff; return i < 27 ? &system_brushes[i] : NULL; }  /* SYS_COLOR_INDEX_FLAG */
    if (h - 1 < 27) return &system_brushes[h - 1];
    return gwe_get(h, OBJ_BRUSH);
}

static bitmap_t *new_bitmap(int32_t w, int32_t h, u32 bpp, bool x555, bool down, void *bits, u32 n_colors) {
    bool memory = !bits, up = h < 0 ? (h = -h, false) : !down;
    if (bpp == 0) bpp = 16;
    if (w <= 0 || !h || (u32)w > 0x7fff || (u32)h > 0x7fff || (bpp != 1 && bpp != 2 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)) { fail(ERROR_INVALID_PARAMETER); return NULL; }
    u32 stride = ((u32)w * bpp + 31) / 32 * 4;
    if (stride * (u32)h > MAX_OBJECT_SIZE) { fail(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    bitmap_t *b = new_object(sizeof *b + n_colors * 4);
    if (!b) return NULL;
    if (memory && !(bits = b->memory = plat_alloc(stride * (u32)h, 8))) { plat_free(b); fail(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    if (memory) ce_fill(bits, 0, stride * (u32)h);
    b->s = (surface_t){ .bits = up ? (uint8_t *)bits + stride * (u32)(h - 1) : bits, .stride = up ? -(int32_t)stride : (int32_t)stride,
                        .w = w, .h = h, .bpp = (uint8_t)bpp, .x555 = x555, .colors = n_colors ? (u32 *)(b + 1) : NULL };
    if (!made(OBJ_BITMAP, b)) { if (memory) plat_free(bits); return NULL; }
    return b;
}
static void default_colors(u32 *c, u32 n) {     /* 6 x 6 x 6 of them, and the 20 fixed ones around */
    static const u32 first[16] = { 0, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xc0c0c0, 0x808080, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff };
    for (u32 i = 0; i < n; i++) {
        u32 k = i - 20;
        c[i] = n <= 16 ? first[i] : i < 10 ? (i == 8 ? 0xc0dcc0 : i == 9 ? 0xa6caf0 : first[i]) :
               i >= 246 ? (i == 246 ? 0xfffbf0 : i == 247 ? 0xa0a0a4 : first[i - 240]) : k < 216 ? (k / 36 * 51) << 16 | (k / 6 % 6 * 51) << 8 | k % 6 * 51 : 0;
    }
}

u32 ce_CreateBitmap(int32_t w, int32_t h, u32 planes, u32 bpp, u32 bits) {
    bpp *= planes ? planes : 1;
    bitmap_t *b = new_bitmap(w, h, bpp, false, true, NULL, bpp == 2 || bpp == 4 || bpp == 8 ? 1u << bpp : 0);
    if (!b) return 0;
    if (b->s.colors) default_colors(b->s.colors, 1u << bpp);
    if (bits) for (int32_t y = 0; y < b->s.h; y++) {            /* its rows are of 16-bit words */
        u32 row = ((u32)b->s.w * bpp + 15) / 16 * 2;
        memcpy(line(&b->s, y), G(uint8_t, bits) + (u32)y * row, row);
    }
    return b->h;
}
u32 ce_CreateCompatibleBitmap(u32 hdc, int32_t w, int32_t h) {
    dc_t *d = gdi_dc(hdc);
    u32 bpp = d && d->kind == OBJ_MEMDC ? d->s->bpp : 16;
    u32 b = ce_CreateBitmap(w ? w : 1, h ? h : 1, 1, bpp, 0);
    bitmap_t *p = gwe_get(b, OBJ_BITMAP);
    if (p && d && bpp <= 8 && d->s->colors && p->s.colors) memcpy(p->s.colors, d->s->colors, 4u << bpp);
    if (p && d && d->kind == OBJ_MEMDC) p->s.x555 = d->s->x555;
    return b;
}

/* BITMAPINFOHEADER, then masks or colours */
typedef struct { u32 size; int32_t w, h; uint16_t planes, bpp; u32 compression, image, xppm, yppm, used, important; u32 more[]; } dib_t;
enum { BI_RGB, BI_BITFIELDS = 3 };
static bitmap_t *bitmap_of(const dib_t *i, void *bits, u32 *used) {
    u32 n = i->bpp <= 8 ? i->used ? i->used : 1u << i->bpp : 0, all = i->bpp <= 8 ? 1u << i->bpp : 0;
    const u32 *more = (const u32 *)((const char *)i + i->size);
    if ((i->compression & ~0x8000u) == BI_BITFIELDS) { if (used) *used = i->size + 12; }
    else if (i->compression) { fail(ERROR_INVALID_PARAMETER); return NULL; }    /* RLE: not for DIB sections either */
    else if (used) *used = i->size + n * 4;
    if (n > all) n = all;
    bool x555 = i->bpp == 16 && !((i->compression & ~0x8000u) == BI_BITFIELDS && more[1] == 0x7e0);
    bitmap_t *b = new_bitmap(i->w, i->h, i->bpp, x555, false, bits, all);
    if (b) for (u32 k = 0; k < n; k++) b->s.colors[k] = more[k] & 0xffffff;
    return b;
}
u32 ce_CreateDIBSection(u32 hdc, u32 info, u32 usage, u32 pbits, u32 section, u32 offset) {
    (void)section; (void)offset;
    if (pbits) *G(u32, pbits) = 0;
    if (!info || G(dib_t, info)->size < 40) return fail(ERROR_INVALID_PARAMETER);
    bitmap_t *b = bitmap_of(G(dib_t, info), NULL, NULL);
    if (!b) return 0;
    if (usage == 1 && b->s.colors) {            /* DIB_PAL_COLORS: numbers in the DC's palette */
        dc_t *d = gdi_dc(hdc);
        const uint16_t *k = (const uint16_t *)((const char *)G(dib_t, info) + G(dib_t, info)->size);
        for (u32 i = 0; d && i < 1u << b->s.bpp; i++) b->s.colors[i] = d->palette->rgb[k[i] & 255];
    }
    if (pbits) *G(u32, pbits) = (u32)(uintptr_t)b->memory;
    return b->h;
}
u32 gdi_bitmap_from_dib(const void *dib, u32 bytes) {
    const dib_t *i = dib;
    u32 used;
    if (bytes < 40 || i->size < 40 || !gwe_start()) return 0;
    bitmap_t *b = bitmap_of(i, NULL, &used);
    if (!b) return 0;
    u32 row = ((u32)b->s.w * b->s.bpp + 31) / 32 * 4, n = row * (u32)b->s.h;
    if (used > bytes) used = bytes;
    memcpy(b->memory, (const char *)dib + used, n < bytes - used ? n : bytes - used);
    return b->h;
}
u32 ce_SetBitmapBits(u32 h, u32 n, u32 bits) {
    bitmap_t *b = gwe_get(h, OBJ_BITMAP);
    if (!b) return fail(ERROR_INVALID_HANDLE);
    u32 row = ((u32)b->s.w * b->s.bpp + 15) / 16 * 2, done = 0;
    for (int32_t y = 0; y < b->s.h && done + row <= n; y++, done += row) memcpy(line(&b->s, y), G(uint8_t, bits) + done, row);
    return done;
}
/* SetDIBitsToDevice, StretchDIBits: a bitmap for the time of the call */
static u32 dib_to(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sx, int32_t sy, int32_t sw, int32_t sh, u32 bits, u32 info, u32 code, bool from_below) {
    dc_t *d = gdi_dc(hdc);
    if (!d || !info || !bits) return 0;
    bitmap_t *b = bitmap_of(G(dib_t, info), G(void, bits), NULL);
    if (!b) return 0;
    if (from_below && G(dib_t, info)->h > 0) sy = b->s.h - sy - sh;             /* its origin is the lower left corner */
    job_t j = { .to = placed(d, x, y, w, h), .code = code >> 16 & 255, .from = &b->s, .sx = sx, .sy = sy, .sw = w < 0 ? -sw : sw, .sh = h < 0 ? -sh : sh, .brush = d->brush };
    draw(d, &j);
    gwe_drop(b->h);
    plat_free(b);
    return (u32)(sh < 0 ? -sh : sh);
}
u32 ce_StretchDIBits(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sx, int32_t sy, int32_t sw, int32_t sh, u32 bits, u32 info, u32 usage, u32 rop) {
    (void)usage;
    return dib_to(hdc, x, y, w, h, sx, sy, sw, sh, bits, info, rop, true);
}
u32 ce_SetDIBitsToDevice(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sx, int32_t sy, u32 first, u32 lines, u32 bits, u32 info, u32 usage) {
    (void)usage; (void)first; (void)lines;
    return dib_to(hdc, x, y, w, h, sx, sy, w, h, bits, info, 0xcc0020, true);
}

static brush_t *new_brush(u32 style, u32 color) {
    brush_t *b = made(OBJ_BRUSH, new_object(sizeof *b));
    if (b) { b->style = style; b->rgb = gdi_rgb(color); }
    return b;
}
u32 ce_CreateSolidBrush(u32 color) { brush_t *b = new_brush(0, color); return b ? b->h : 0; }
static bitmap_t *copy_of(const surface_t *s) {
    bitmap_t *b = new_bitmap(s->w, s->h, s->bpp, s->x555, true, NULL, s->colors ? 1u << s->bpp : 0);
    if (!b) return NULL;
    if (s->colors) memcpy(b->s.colors, s->colors, 4u << s->bpp);
    for (int32_t y = 0; y < s->h; y++) memcpy(line(&b->s, y), line(s, y), ((u32)s->w * s->bpp + 7) / 8);
    return b;
}
bitmap_t *gdi_bitmap_copy(const bitmap_t *b) { return copy_of(&b->s); }
u32 ce_CreatePatternBrush(u32 h) {
    bitmap_t *from = gwe_get(h, OBJ_BITMAP), *copy = from ? copy_of(&from->s) : NULL;
    if (!copy) return from ? 0 : fail(ERROR_INVALID_HANDLE);
    brush_t *b = new_brush(3, 0);
    if (!b) return 0;
    b->pattern = copy;
    return b->h;
}
u32 ce_CreateDIBPatternBrushPt(u32 dib, u32 usage) {
    (void)usage;
    u32 h = dib ? gdi_bitmap_from_dib(G(void, dib), MAX_OBJECT_SIZE) : 0;
    brush_t *b = h ? new_brush(3, 0) : NULL;
    if (!b) return 0;
    b->pattern = gwe_get(h, OBJ_BITMAP);
    return b->h;
}
u32 ce_GetSysColorBrush(u32 i) { i &= 0x3fffffff; return i < 27 && gwe_start() ? i | 0x40000000 : 0; }
u32 ce_GetSysColor(u32 i) {
    i &= 0x3fffffff;
    return i < 27 ? gdi_colorref(gdi_screen.bits ? colors[i] : color_defaults[i]) : 0;
}
u32 ce_SetSysColors(u32 n, u32 which, u32 values) {
    if (!gwe_start()) return 0;
    for (u32 i = 0; i < n; i++) { u32 k = G(u32, which)[i]; if (k < 27) system_brushes[k].rgb = colors[k] = gdi_rgb(G(u32, values)[i]); }
    return 1;
}
u32 ce_CreatePen(u32 style, u32 width, u32 color) {
    pen_t *p = made(OBJ_PEN, new_object(sizeof *p));
    if (!p) return 0;
    p->style = style; p->width = width ? width : 1; p->rgb = gdi_rgb(color);
    return p->h;
}
u32 ce_CreatePenIndirect(u32 log) { const u32 *l = G(const u32, log); return ce_CreatePen(l[0], l[1], l[3]); }

u32 ce_CreatePalette(u32 log) {
    struct { uint16_t version, n; u32 e[]; } *l = G(void, log);
    palette_t *p = made(OBJ_PAL, new_object(sizeof *p));
    if (!p) return 0;
    p->n = l->n < 256 ? l->n : 256;
    for (u32 i = 0; i < p->n; i++) p->rgb[i] = gdi_rgb(l->e[i]);
    return p->h;
}
u32 ce_SetPaletteEntries(u32 h, u32 first, u32 n, u32 from) {
    palette_t *p = gwe_get(h, OBJ_PAL);
    if (!p) return fail(ERROR_INVALID_HANDLE);
    if (first >= p->n) return 0;
    if (n > p->n - first) n = p->n - first;
    for (u32 i = 0; i < n; i++) p->rgb[first + i] = gdi_rgb(G(u32, from)[i]);
    return n;
}
u32 ce_GetPaletteEntries(u32 h, u32 first, u32 n, u32 to) {
    palette_t *p = gwe_get(h, OBJ_PAL);
    if (!p) return fail(ERROR_INVALID_HANDLE);
    if (!to) return p->n;
    if (first >= p->n) return 0;
    if (n > p->n - first) n = p->n - first;
    for (u32 i = 0; i < n; i++) G(u32, to)[i] = gdi_colorref(p->rgb[first + i]);
    return n;
}
u32 ce_GetNearestPaletteIndex(u32 h, u32 color) { palette_t *p = gwe_get(h, OBJ_PAL); return p && p->n ? nearest(p->rgb, p->n, gdi_rgb(color)) : ~0u; }
u32 ce_GetSystemPaletteEntries(u32 hdc, u32 first, u32 n, u32 to) { (void)hdc; (void)first; (void)n; (void)to; return 0; }     /* the screen has none */
u32 ce_SelectPalette(u32 hdc, u32 h, u32 background) {
    dc_t *d = gdi_dc(hdc);
    palette_t *p = gwe_get(h, OBJ_PAL);
    (void)background;
    if (!d || !p) return fail(ERROR_INVALID_HANDLE);
    u32 old = d->palette->h;
    d->palette = p;
    return old;
}
u32 ce_RealizePalette(u32 hdc) { (void)hdc; return 0; }

u32 ce_CreateFontIndirectW(u32 log) {
    font_t *f = made(OBJ_FONT, new_object(sizeof *f));
    if (!f) return 0;
    if (log) f->f = *G(logfont_t, log);
    f->f.face[31] = 0;
    return f->h;
}

u32 ce_GetStockObject(u32 i) {
    if (!gwe_start()) return 0;
    if (i < 6) return stock_brushes[i].h;
    if (i < 9) return stock_pens[i - 6].h;
    if (i >= 10 && i < 18 && i != 15) return stock_font.h;
    return i == 15 ? stock_palette->h : 0;
}

u32 ce_GetObjectType(u32 h) {
    u32 kind;
    return h & 0x40000000 && gdi_brush(h) ? OBJ_BRUSH : gwe_any(h, &kind) && kind < OBJ_WINDOW ? kind : fail(ERROR_INVALID_HANDLE);
}
u32 ce_GetObjectW(u32 h, u32 bytes, u32 to) {
    u32 kind, n = 0;
    void *p = gwe_any(h, &kind);
    union { struct { u32 type; int32_t w, h, row; uint16_t planes, bpp; u32 bits; dib_t i; } bitmap; u32 w[23]; uint16_t n; } o = { 0 };
    if (h & 0x40000000 && (p = gdi_brush(h))) kind = OBJ_BRUSH;
    if (!p) return fail(ERROR_INVALID_HANDLE);
    if (kind == OBJ_BITMAP) {
        const surface_t *s = &((bitmap_t *)p)->s;
        o.bitmap.w = s->w; o.bitmap.h = s->h; o.bitmap.planes = 1; o.bitmap.bpp = s->bpp;
        o.bitmap.row = s->stride < 0 ? -s->stride : s->stride;
        o.bitmap.bits = (u32)(uintptr_t)((bitmap_t *)p)->memory;
        o.bitmap.i = (dib_t){ .size = 40, .w = s->w, .h = s->stride < 0 ? s->h : -s->h, .planes = 1, .bpp = s->bpp, .image = (u32)(o.bitmap.row * s->h) };
        n = bytes >= 84 ? 84 : 24;              /* a DIBSECTION, a BITMAP */
        if (n == 84 && s->bpp == 16) { o.bitmap.i.compression = BI_BITFIELDS; o.w[16] = s->x555 ? 0x7c00 : 0xf800; o.w[17] = s->x555 ? 0x3e0 : 0x7e0; o.w[18] = 31; }
    } else if (kind == OBJ_BRUSH) { brush_t *b = p; o.w[0] = b->style; o.w[1] = gdi_colorref(b->rgb); o.w[2] = b->pattern ? b->pattern->h : 0; n = 12; }
    else if (kind == OBJ_PEN) { pen_t *q = p; o.w[0] = q->style; o.w[1] = q->width; o.w[3] = gdi_colorref(q->rgb); n = 16; }
    else if (kind == OBJ_FONT) { memcpy(&o, &((font_t *)p)->f, sizeof(logfont_t)); n = sizeof(logfont_t); }
    else if (kind == OBJ_PAL) { o.n = (uint16_t)((palette_t *)p)->n; n = 2; }
    if (!to) return n;
    if (bytes < n) n = kind == OBJ_FONT ? bytes : 0;
    memcpy(G(void, to), &o, n);
    return n;
}

static bool in_use(const void *p);
u32 ce_DeleteObject(u32 h) {
    u32 kind;
    if (h & 0x40000000) return 1;
    void *p = gwe_any(h, &kind);
    if (!p || kind >= OBJ_WINDOW || kind == OBJ_DC || kind == OBJ_MEMDC) return fail(ERROR_INVALID_HANDLE);
    if (p == stock_palette || p == &stock_font || (p >= (void *)stock_brushes && p < (void *)(stock_brushes + 6)) || (p >= (void *)stock_pens && p < (void *)(stock_pens + 3))) return 1;
    if (in_use(p)) return fail(170);            /* ERROR_BUSY */
    if (kind == OBJ_BITMAP && ((bitmap_t *)p)->memory) plat_free(((bitmap_t *)p)->memory);
    if (kind == OBJ_BRUSH && ((brush_t *)p)->pattern) ce_DeleteObject(((brush_t *)p)->pattern->h);
    if (kind == OBJ_REGION) region_free(&((hrgn_t *)p)->g);
    gwe_drop(h);
    plat_free(p);
    return 1;
}

/* ---- device contexts ---- */

static bool in_use(const void *p) {
    for (u32 i = 0; i < HANDLES; i++) {
        if (handles[i].kind != OBJ_DC && handles[i].kind != OBJ_MEMDC) continue;
        const dc_t *d = handles[i].p;
        if (d->bitmap == p || d->brush == p || d->pen == p || d->font == p || d->palette == p) return true;
    }
    return false;
}

static void reset(dc_t *d) {
    d->brush = &stock_brushes[0];
    d->pen = &stock_pens[1];
    d->font = &stock_font;
    d->palette = stock_palette;
    d->text = 0;
    d->back = 0xffffff;
    d->back_mode = 2;
    d->rop2 = 13;
}
dc_t *gdi_dc_new(window_t *w, bool whole) {
    dc_t *d = made(OBJ_DC, new_object(sizeof *d));
    if (!d) return NULL;
    d->kind = OBJ_DC;
    d->s = &gdi_screen;
    d->wnd = w;
    d->whole = whole;
    d->seen = layout - 1;
    reset(d);
    return d;
}
void gdi_dc_free(dc_t *d) {
    region_free(&d->visible);
    region_free(&d->user);
    region_free(&d->clip);
    while (d->saved) { dc_t *s = d->saved; d->saved = s->saved; region_free(&s->user); plat_free(s); }
    gwe_drop(d->h);
    plat_free(d);
}
void gdi_clip_again(dc_t *d) {
    if (d->clipped) region_combine(&d->clip, &d->visible, &d->user, RGN_AND);
    else region_copy(&d->clip, &d->visible);
}
void gdi_clip_more(dc_t *d, const rect_t *r) {
    rect_t x = rect_moved(r, d->ox + d->viewport.x, d->oy + d->viewport.y);
    region_rect(&d->clip, &x, RGN_AND);
}
dc_t *gdi_dc(u32 h) {
    u32 kind;
    dc_t *d = gwe_any(h, &kind);
    if (!d || (kind != OBJ_DC && kind != OBJ_MEMDC)) { fail(ERROR_INVALID_HANDLE); return NULL; }
    if (kind == OBJ_DC && !d->painting && d->seen != layout) {
        d->seen = layout;
        const rect_t *at = d->wnd ? d->whole ? &d->wnd->rc : &d->wnd->client : &gdi_screen_rect;
        if (d->clipped) region_move(&d->user, at->l - d->ox, at->t - d->oy);
        d->ox = at->l;
        d->oy = at->t;
        if (d->wnd) window_visible(d->wnd, d->whole, &d->visible);
        else region_set(&d->visible, &gdi_screen_rect);
        gdi_clip_again(d);
    }
    return d;
}

void gdi_paint_begins(dc_t *d, const region_t *update) {
    d->painting = true;
    region_combine(&d->visible, &d->visible, update, RGN_AND);
    gdi_clip_again(d);
}
void gdi_window_gone(const window_t *w) {
    for (u32 i = 0; i < HANDLES; i++) {
        dc_t *d = handles[i].p;
        if (handles[i].kind != OBJ_DC || d->wnd != w) continue;
        d->wnd = NULL;
        d->painting = true;
        region_set(&d->visible, &(rect_t){ 0 });
        gdi_clip_again(d);
    }
}

u32 ce_CreateCompatibleDC(u32 like) {
    (void)like;
    dc_t *d = made(OBJ_MEMDC, new_object(sizeof *d));
    if (!d) return 0;
    d->kind = OBJ_MEMDC;
    reset(d);
    d->bitmap = &no_bitmap;
    d->s = &no_bitmap.s;
    region_set(&d->visible, &(rect_t){ 0, 0, 1, 1 });
    gdi_clip_again(d);
    return d->h;
}
u32 ce_CreateDCW(u32 driver, u32 device, u32 output, u32 init) {
    (void)driver; (void)device; (void)output; (void)init;
    dc_t *d = gwe_start() ? gdi_dc_new(NULL, true) : NULL;
    return d ? d->h : 0;
}
u32 ce_DeleteDC(u32 h) {
    u32 kind;
    dc_t *d = gwe_any(h, &kind);
    if (!d || (kind != OBJ_DC && kind != OBJ_MEMDC)) return fail(ERROR_INVALID_HANDLE);
    if (d->wnd && d->wnd->own == d) return 1;
    if (d->bitmap) d->bitmap->users--;
    gdi_dc_free(d);
    return 1;
}
u32 ce_GetDC(u32 h) {
    window_t *w = h ? window_of(h) : NULL;
    if ((h && !w) || !gwe_start()) return 0;
    if (w && w->own) return w->own->h;
    dc_t *d = gdi_dc_new(w == desktop ? NULL : w, false);
    if (d && w && w->cls->style & CS_OWNDC) w->own = d;
    return d ? d->h : 0;
}
u32 ce_GetWindowDC(u32 h) {
    window_t *w = h ? window_of(h) : NULL;
    if ((h && !w) || !gwe_start()) return 0;
    dc_t *d = gdi_dc_new(w == desktop ? NULL : w, true);
    return d ? d->h : 0;
}
u32 ce_ReleaseDC(u32 h, u32 hdc) {
    dc_t *d = gwe_get(hdc, OBJ_DC);
    (void)h;
    if (!d) return fail(ERROR_INVALID_HANDLE);
    if (!(d->wnd && d->wnd->own == d)) gdi_dc_free(d);
    return 1;
}

u32 ce_SelectObject(u32 hdc, u32 h) {
    dc_t *d = gdi_dc(hdc);
    u32 kind, old = 0;
    void *p = gwe_any(h, &kind);
    if (h & 0x40000000 && (p = gdi_brush(h))) kind = OBJ_BRUSH;
    if (!d) return 0;
    if (!p) return fail(ERROR_INVALID_HANDLE);
    switch (kind) {
    case OBJ_BITMAP: {
        bitmap_t *b = p;
        if (d->kind != OBJ_MEMDC || (b != d->bitmap && b != &no_bitmap && b->users)) return fail(ERROR_INVALID_PARAMETER);
        old = d->bitmap->h;
        d->bitmap->users--;
        b->users++;
        d->bitmap = b;
        d->s = &b->s;
        region_set(&d->visible, &(rect_t){ 0, 0, b->s.w, b->s.h });
        d->clipped = false;
        gdi_clip_again(d);
        return old;
    }
    case OBJ_BRUSH: old = d->brush->h; d->brush = p; return old;
    case OBJ_PEN: old = d->pen->h; d->pen = p; return old;
    case OBJ_FONT: old = d->font->h; d->font = p; return old;
    case OBJ_REGION: return ce_SelectClipRgn(hdc, h);
    default: return fail(ERROR_INVALID_HANDLE);
    }
}
u32 ce_GetCurrentObject(u32 hdc, u32 kind) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    switch (kind) {
    case OBJ_PEN: return d->pen->h;
    case OBJ_BRUSH: return d->brush->h;
    case OBJ_PAL: return d->palette->h;
    case OBJ_FONT: return d->font->h;
    case OBJ_BITMAP: return d->bitmap ? d->bitmap->h : no_bitmap.h;
    default: return fail(ERROR_INVALID_PARAMETER);
    }
}
u32 ce_SaveDC(u32 hdc) {
    dc_t *d = gdi_dc(hdc), *s = d ? plat_alloc(sizeof *s, 8) : NULL;
    if (!s) return 0;
    *s = *d;
    s->user = (region_t){ 0 };
    if (d->clipped) region_copy(&s->user, &d->user);
    d->saved = s;
    u32 n = 0;
    for (; s; s = s->saved) n++;
    return n;
}
u32 ce_RestoreDC(u32 hdc, int32_t which) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    int32_t n = 0;
    for (dc_t *s = d->saved; s; s = s->saved) n++;
    if (which < 0) which += n + 1;
    if (which < 1 || which > n) return fail(ERROR_INVALID_PARAMETER);
    for (; n >= which; n--) {
        dc_t *s = d->saved;
        region_free(&d->user);
        d->user = s->user;
        d->clipped = s->clipped;
        d->brush = s->brush; d->pen = s->pen; d->font = s->font; d->palette = s->palette;
        d->text = s->text; d->back = s->back; d->back_mode = s->back_mode; d->align = s->align; d->rop2 = s->rop2;
        d->extra = s->extra; d->at = s->at; d->brush_origin = s->brush_origin; d->viewport = s->viewport;
        d->saved = s->saved;
        plat_free(s);
    }
    gdi_clip_again(d);
    return 1;
}

#define ATTRIBUTE(set, get, field, in, out, bad) \
    u32 ce_##set(u32 hdc, u32 v) { dc_t *d = gdi_dc(hdc); if (!d) return bad; u32 old = out(d->field); d->field = in(v); return old; } \
    u32 ce_##get(u32 hdc) { dc_t *d = gdi_dc(hdc); return d ? out(d->field) : bad; }
ATTRIBUTE(SetTextColor, GetTextColor, text, gdi_rgb, gdi_colorref, ~0u)
ATTRIBUTE(SetBkColor, GetBkColor, back, gdi_rgb, gdi_colorref, ~0u)
ATTRIBUTE(SetBkMode, GetBkMode, back_mode, , , 0)
ATTRIBUTE(SetTextAlign, GetTextAlign, align, , , ~0u)
ATTRIBUTE(SetROP2, GetROP2, rop2, , , 0)
static u32 set_point(u32 hdc, point_t *p, int32_t x, int32_t y, u32 old) {
    if (!hdc) return 0;
    if (old) *G(point_t, old) = *p;
    *p = (point_t){ x, y };
    return 1;
}
u32 ce_SetBrushOrgEx(u32 hdc, int32_t x, int32_t y, u32 old) { dc_t *d = gdi_dc(hdc); return d ? set_point(1, &d->brush_origin, x, y, old) : 0; }
u32 ce_SetViewportOrgEx(u32 hdc, int32_t x, int32_t y, u32 old) { dc_t *d = gdi_dc(hdc); return d ? set_point(1, &d->viewport, x, y, old) : 0; }
u32 ce_GetViewportOrgEx(u32 hdc, u32 to) { dc_t *d = gdi_dc(hdc); if (d) *G(point_t, to) = d->viewport; return d != NULL; }
u32 ce_GetCurrentPositionEx(u32 hdc, u32 to) { dc_t *d = gdi_dc(hdc); if (d) *G(point_t, to) = d->at; return d != NULL; }
u32 ce_MoveToEx(u32 hdc, int32_t x, int32_t y, u32 old) { dc_t *d = gdi_dc(hdc); return d ? set_point(1, &d->at, x, y, old) : 0; }

u32 ce_GetDeviceCaps(u32 hdc, u32 what) {
    dc_t *d = gdi_dc(hdc);
    int32_t w, h;
    if (!d) return 0;
    plat_screen_size(&w, &h);
    switch (what) {
    case 0: return 0x500;                       /* DRIVERVERSION */
    case 2: return 1;                           /* TECHNOLOGY: a raster display */
    case 4: return (u32)w * 254 / 960;          /* HORZSIZE, VERTSIZE: mm at 96 dots an inch */
    case 6: return (u32)h * 254 / 960;
    case 8: return (u32)w;
    case 10: return (u32)h;
    case 12: return d->kind == OBJ_MEMDC ? d->s->bpp : 16;
    case 14: return 1;                          /* PLANES */
    case 16: case 18: return ~0u;               /* NUMBRUSHES, NUMPENS */
    case 24: return ~0u;                        /* NUMCOLORS: more than 256 */
    case 36: return 1;                          /* CLIPCAPS */
    case 38: return 0x2e89;                     /* RASTERCAPS: BITBLT, DI_BITMAP, STRETCHBLT, STRETCHDIB, ... */
    case 40: case 42: return 36;                /* ASPECTX, ASPECTY */
    case 44: return 51;
    case 88: case 90: return 96;                /* LOGPIXELSX, LOGPIXELSY */
    case 108: return 16;                        /* COLORRES */
    default: return 0;
    }
}
/* The frame buffer itself, for games. GETRAWFRAMEBUFFER (pocket PC 2003): RawFrameBufferInfo; GETGXINFO: GAPI's own way to it */
u32 ce_ExtEscape(u32 hdc, u32 what, u32 n, u32 in, u32 bytes, u32 to) {
    enum { QUERYESCSUPPORT = 8, GETRAWFRAMEBUFFER = 0x20001, GETGXINFO = 0x20000 };
    (void)hdc;
    if (!gwe_start()) return 0;
    if (what == QUERYESCSUPPORT) return n >= 4 && in && (*G(u32, in) == GETRAWFRAMEBUFFER || *G(u32, in) == GETGXINFO);
    if (what == GETGXINFO) return gx_info(bytes, to);
    if (what != GETRAWFRAMEBUFFER || bytes < 24 || !to) return 0;
    struct { uint16_t format, bpp; u32 pixels; int32_t x, y, w, h; } *i = G(void, to);
    i->format = 1;                              /* FORMAT_565 */
    i->bpp = 16;
    i->pixels = (u32)(uintptr_t)gdi_screen.bits;
    i->x = 2; i->y = gdi_screen.stride; i->w = gdi_screen.w; i->h = gdi_screen.h;
    return 1;
}

/* ---- blits ---- */

static u32 blit(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, int32_t sw, int32_t sh, job_t *j) {
    dc_t *d = gdi_dc(hdc), *s = NULL;
    if (!d) return 0;
    j->to = placed(d, x, y, w, h);
    j->brush = d->brush;
    bool source = needs_source(j->code) || (j->mask && needs_source(j->mask_code)) || j->keyed, pattern = needs_pattern(j->code) || (j->mask && needs_pattern(j->mask_code));
    if (pattern && d->brush->style == 1) return 1;
    if (source) {
        if (!(s = gdi_dc(from))) return 0;
        j->from = s->s;
        j->from_back = s->back;
        j->sx = sx + s->ox + s->viewport.x;
        j->sy = sy + s->oy + s->viewport.y;
        j->sw = w < 0 ? -sw : sw;
        j->sh = h < 0 ? -sh : sh;
        if (w < 0) j->sx += sw;
        if (h < 0) j->sy += sh;
    }
    draw(d, j);
    return 1;
}
u32 ce_BitBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, u32 rop) {
    job_t j = { .code = rop >> 16 & 255 };
    return blit(hdc, x, y, w, h, from, sx, sy, w, h, &j);
}
u32 ce_StretchBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, int32_t sw, int32_t sh, u32 rop) {
    job_t j = { .code = rop >> 16 & 255 };
    return blit(hdc, x, y, w, h, from, sx, sy, sw, sh, &j);
}
u32 ce_InvertRect(u32 hdc, u32 r) { const rect_t *p = G(const rect_t, r); return ce_BitBlt(hdc, p->l, p->t, p->r - p->l, p->b - p->t, 0, 0, 0, 0x550009); }           /* DSTINVERT */
u32 ce_PatBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 rop) { return ce_BitBlt(hdc, x, y, w, h, 0, 0, 0, rop); }
u32 ce_MaskBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, u32 mask, int32_t mx, int32_t my, u32 rop) {
    bitmap_t *m = gwe_get(mask, OBJ_BITMAP);
    job_t j = { .code = rop >> 16 & 255, .mask = m && m->s.bpp == 1 ? &m->s : NULL, .mx = mx, .my = my, .mask_code = rop >> 24 };
    return blit(hdc, x, y, w, h, from, sx, sy, w, h, &j);
}
/* The source may also be a bitmap's handle */
u32 ce_TransparentBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, int32_t sw, int32_t sh, u32 color) {
    job_t j = { .code = SRCCOPY, .keyed = true, .key = gdi_rgb(color) };
    bitmap_t *b = gwe_get(from, OBJ_BITMAP);
    dc_t *s = b ? NULL : gdi_dc(from), *d;
    const surface_t *f = b ? &b->s : s ? s->s : NULL;
    if (!f) return 0;
    j.key = to_rgb(f, from_rgb(f, j.key));      /* as the source can show it */
    if (!b) return blit(hdc, x, y, w, h, from, sx, sy, sw, sh, &j);
    if (!(d = gdi_dc(hdc))) return 0;
    j.to = placed(d, x, y, w, h);
    j.from = f; j.sx = sx; j.sy = sy; j.sw = sw; j.sh = sh;
    draw(d, &j);
    return 1;
}
u32 ce_TransparentImage(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, int32_t sw, int32_t sh, u32 color) {
    return ce_TransparentBlt(hdc, x, y, w, h, from, sx, sy, sw, sh, color);
}

static const uint8_t *rop2_codes(void) {
    static const uint8_t c[17] = { PATCOPY, 0x00, 0x05, 0x0a, 0x0f, 0x50, 0x55, 0x5a, 0x5f, 0xa0, 0xa5, 0xaa, 0xaf, 0xf0, 0xf5, 0xfa, 0xff };
    return c;
}
#define ROP2(d) (rop2_codes()[(d)->rop2 <= 16 ? (d)->rop2 : 13])
static void dot(dc_t *d, int32_t x, int32_t y, u32 rgb, u32 code) {
    brush_t b = { .rgb = rgb };
    gdi_fill_brush(d, &(rect_t){ x, y, x + 1, y + 1 }, &b, code);
}
u32 ce_SetPixel(u32 hdc, int32_t x, int32_t y, u32 color) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return ~0u;
    dot(d, x, y, gdi_rgb(color), PATCOPY);
    return gdi_colorref(to_rgb(d->s, from_rgb(d->s, gdi_rgb(color))));
}
u32 ce_GetPixel(u32 hdc, int32_t x, int32_t y) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return ~0u;
    x += d->ox + d->viewport.x;
    y += d->oy + d->viewport.y;
    for (u32 i = 0; i < d->clip.n; i++) if (rect_has(&d->clip.r[i], x, y)) { u32 v; fetch(d->s, x, y, 1, &v); return gdi_colorref(to_rgb(d->s, v)); }
    return ~0u;
}
u32 ce_GetNearestColor(u32 hdc, u32 color) { dc_t *d = gdi_dc(hdc); return d ? gdi_colorref(to_rgb(d->s, from_rgb(d->s, gdi_rgb(color)))) : ~0u; }

/* ---- shapes ---- */

u32 ce_FillRect(u32 hdc, u32 r, u32 h) {
    dc_t *d = gdi_dc(hdc);
    brush_t *b = gdi_brush(h);
    if (!d || !b) return b ? 0 : fail(ERROR_INVALID_HANDLE);
    gdi_fill_brush(d, G(rect_t, r), b, PATCOPY);
    return 1;
}
/* Not the last point: the next line has it */
static void segment(dc_t *d, point_t a, point_t b, bool last) {
    const pen_t *p = d->pen;
    if (p->style == 5) return;
    brush_t ink = { .rgb = p->rgb };
    u32 code = ROP2(d), run = 0;
    int32_t half = (int32_t)(p->width - 1) / 2, wide = (int32_t)p->width, dx = b.x - a.x, dy = b.y - a.y;
    if ((!dx || !dy) && p->style != 1) {
        rect_t r = { dx < 0 ? b.x + !last : a.x, dy < 0 ? b.y + !last : a.y, dx > 0 ? b.x + last : a.x + 1, dy > 0 ? b.y + last : a.y + 1 };
        if (!dx && !dy && !last) return;
        r = (rect_t){ r.l - half, r.t - half, r.r - half + wide - 1, r.b - half + wide - 1 };
        gdi_fill_brush(d, &r, &ink, code);
        return;
    }
    int32_t ix = dx < 0 ? -1 : 1, iy = dy < 0 ? -1 : 1, ax = dx * ix, ay = dy * iy, e = ax - ay;
    for (;;) {
        bool end = a.x == b.x && a.y == b.y;
        if (end && !last) return;
        if (p->style != 1 || run++ % 6 < 3) gdi_fill_brush(d, &(rect_t){ a.x - half, a.y - half, a.x - half + wide, a.y - half + wide }, &ink, code);
        if (end) return;
        int32_t e2 = e * 2;
        if (e2 > -ay) { e -= ay; a.x += ix; }
        if (e2 < ax) { e += ax; a.y += iy; }
    }
}
u32 ce_LineTo(u32 hdc, int32_t x, int32_t y) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    segment(d, d->at, (point_t){ x, y }, false);
    d->at = (point_t){ x, y };
    return 1;
}
u32 ce_Polyline(u32 hdc, u32 points, int32_t n) {
    dc_t *d = gdi_dc(hdc);
    const point_t *p = G(point_t, points);
    if (!d || n < 2) return 0;
    for (int32_t i = 0; i + 1 < n; i++) segment(d, p[i], p[i + 1], false);
    return 1;
}
static void span(dc_t *d, int32_t l, int32_t r, int32_t y) { if (l < r) gdi_fill_brush(d, &(rect_t){ l, y, r, y + 1 }, d->brush, ROP2(d)); }
u32 ce_Polygon(u32 hdc, u32 points, int32_t n) {
    dc_t *d = gdi_dc(hdc);
    const point_t *p = G(point_t, points);
    if (!d || n < 2) return 0;
    int32_t top = p[0].y, bottom = p[0].y, *x = plat_alloc((u32)n * sizeof *x, 8);
    if (!x) return fail(ERROR_NOT_ENOUGH_MEMORY);
    for (int32_t i = 1; i < n; i++) { if (p[i].y < top) top = p[i].y; if (p[i].y > bottom) bottom = p[i].y; }
    if (top < d->clip.box.t - d->oy - d->viewport.y) top = d->clip.box.t - d->oy - d->viewport.y;
    if (bottom > d->clip.box.b - d->oy - d->viewport.y) bottom = d->clip.box.b - d->oy - d->viewport.y;
    for (int32_t y = top; y < bottom && d->brush->style != 1; y++) {            /* even-odd, at the middle of the row */
        int32_t m = 0;
        for (int32_t i = 0; i < n; i++) {
            const point_t *a = &p[i], *b = &p[(i + 1) % n];
            if ((a->y <= y) == (b->y <= y)) continue;
            int64_t k = ((int64_t)(2 * (y - a->y) + 1) * (b->x - a->x) * 128) / (b->y - a->y);
            int32_t at = a->x + (int32_t)((k + 128) >> 8), q = m++;
            for (; q && x[q - 1] > at; q--) x[q] = x[q - 1];
            x[q] = at;
        }
        for (int32_t i = 0; i + 1 < m; i += 2) span(d, x[i], x[i + 1], y);
    }
    plat_free(x);
    for (int32_t i = 0; i < n; i++) segment(d, p[i], p[(i + 1) % n], false);
    return 1;
}
u32 ce_Rectangle(u32 hdc, int32_t l, int32_t t, int32_t r, int32_t b) {
    dc_t *d = gdi_dc(hdc);
    if (!d || l >= r || t >= b) return d != NULL;
    int32_t w = d->pen->style == 5 ? 0 : (int32_t)d->pen->width;
    if (w * 2 > r - l || w * 2 > b - t) w = 1;
    gdi_fill_brush(d, &(rect_t){ l + w, t + w, r - w, b - w }, d->brush, ROP2(d));
    brush_t ink = { .rgb = d->pen->rgb };
    if (!w) return 1;
    gdi_fill_brush(d, &(rect_t){ l, t, r, t + w }, &ink, ROP2(d));
    gdi_fill_brush(d, &(rect_t){ l, b - w, r, b }, &ink, ROP2(d));
    gdi_fill_brush(d, &(rect_t){ l, t + w, l + w, b - w }, &ink, ROP2(d));
    gdi_fill_brush(d, &(rect_t){ r - w, t + w, r, b - w }, &ink, ROP2(d));
    return 1;
}
/* How far the edge of a corner w x h is in at row y of it: an ellipse's quarter */
static int32_t inset(int32_t w, int32_t h, int32_t y) {
    if (y >= h) return 0;
    int64_t dy = 2 * (h - y) - 1, need = (int64_t)w * w * (4 * (int64_t)h * h - dy * dy);       /* (2x h)^2 <= need */
    int32_t x = 0;
    for (int32_t bit = 1 << 14; bit; bit >>= 1) if (4 * (int64_t)(x + bit) * (x + bit) * h * h <= need) x += bit;
    return w - (x > w ? w : x);
}
static void rounded(dc_t *d, int32_t l, int32_t t, int32_t r, int32_t b, int32_t w, int32_t h) {
    int32_t ink = d->pen->style == 5 ? 0 : (int32_t)d->pen->width;
    brush_t pen = { .rgb = d->pen->rgb };
    for (int32_t y = 0; y < b - t; y++) {
        int32_t from_edge = y < b - t - 1 - y ? y : b - t - 1 - y, out = inset(w, h, from_edge);
        int32_t in = from_edge < ink ? (r - l + 1) / 2 : ink + inset(w > ink ? w - ink : 0, h > ink ? h - ink : 0, from_edge - ink);
        if (in < out + (ink > 0)) in = out + (ink > 0);
        if (ink) {
            int32_t x1 = l + in < r - out ? l + in : r - out, x2 = r - in > x1 ? r - in : x1;
            gdi_fill_brush(d, &(rect_t){ l + out, t + y, x1, t + y + 1 }, &pen, ROP2(d));
            gdi_fill_brush(d, &(rect_t){ x2, t + y, r - out, t + y + 1 }, &pen, ROP2(d));
        } else in = out;
        span(d, l + in, r - in, t + y);
    }
}
u32 ce_Ellipse(u32 hdc, int32_t l, int32_t t, int32_t r, int32_t b) {
    dc_t *d = gdi_dc(hdc);
    if (!d || l >= r || t >= b) return d != NULL;
    rounded(d, l, t, r, b, (r - l + 1) / 2, (b - t + 1) / 2);
    return 1;
}
u32 ce_RoundRect(u32 hdc, int32_t l, int32_t t, int32_t r, int32_t b, int32_t w, int32_t h) {
    dc_t *d = gdi_dc(hdc);
    if (!d || l >= r || t >= b) return d != NULL;
    rounded(d, l, t, r, b, (w < r - l ? w : r - l) / 2, (h < b - t ? h : b - t) / 2);
    return 1;
}
u32 ce_DrawFocusRect(u32 hdc, u32 rect) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    rect_t r = *G(rect_t, rect);
    for (int32_t x = r.l; x < r.r; x += 2) { dot(d, x, r.t, 0xffffff, 0x5a); dot(d, x, r.b - 1, 0xffffff, 0x5a); }
    for (int32_t y = r.t + 2; y < r.b - 1; y += 2) { dot(d, r.l, y, 0xffffff, 0x5a); dot(d, r.r - 1, y, 0xffffff, 0x5a); }
    return 1;
}
u32 ce_DrawEdge(u32 hdc, u32 rect, u32 edge, u32 flags) {
    enum { BF_LEFT = 1, BF_TOP = 2, BF_RIGHT = 4, BF_BOTTOM = 8, BF_MIDDLE = 0x800, BF_ADJUST = 0x2000, BF_FLAT = 0x4000, BF_MONO = 0x8000 };
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    rect_t r = *G(rect_t, rect);
    for (u32 i = 0; i < 2; i++) {               /* the outer one, the inner one: 1 raised, 2 sunken */
        u32 k = edge >> (i * 2) & 3;
        if (!k) continue;
        u32 light = i ? k == 1 ? 0xffffff : 0x000000 : k == 1 ? 0xe0e0e0 : 0x808080, dark = i ? k == 1 ? 0x808080 : 0xe0e0e0 : k == 1 ? 0x000000 : 0xffffff;
        if (flags & (BF_FLAT | BF_MONO)) light = dark = flags & BF_MONO ? 0 : 0x808080;
        if (flags & BF_BOTTOM) { gdi_fill(d, &(rect_t){ r.l, r.b - 1, r.r, r.b }, dark); r.b--; }
        if (flags & BF_RIGHT) { gdi_fill(d, &(rect_t){ r.r - 1, r.t, r.r, r.b }, dark); r.r--; }
        if (flags & BF_TOP) { gdi_fill(d, &(rect_t){ r.l, r.t, r.r, r.t + 1 }, light); r.t++; }
        if (flags & BF_LEFT) { gdi_fill(d, &(rect_t){ r.l, r.t, r.l + 1, r.b }, light); r.l++; }
    }
    if (flags & BF_MIDDLE) gdi_fill(d, &r, gdi_system_color(15));
    if (flags & BF_ADJUST) *G(rect_t, rect) = r;
    return 1;
}

/* ---- regions ---- */

u32 ce_CreateRectRgn(int32_t l, int32_t t, int32_t r, int32_t b) {
    hrgn_t *g = made(OBJ_REGION, new_object(sizeof *g));
    if (!g) return 0;
    region_set(&g->g, &(rect_t){ l < r ? l : r, t < b ? t : b, l < r ? r : l, t < b ? b : t });
    return g->h;
}
u32 ce_CreateRectRgnIndirect(u32 r) { const rect_t *p = G(rect_t, r); return ce_CreateRectRgn(p->l, p->t, p->r, p->b); }
static region_t *region_of(u32 h) { hrgn_t *g = gwe_get(h, OBJ_REGION); if (!g) fail(ERROR_INVALID_HANDLE); return g ? &g->g : NULL; }
u32 ce_SetRectRgn(u32 h, int32_t l, int32_t t, int32_t r, int32_t b) { region_t *g = region_of(h); if (g) region_set(g, &(rect_t){ l, t, r, b }); return g != NULL; }
u32 ce_CombineRgn(u32 to, u32 a, u32 b, u32 how) {
    region_t *t = region_of(to), *x = region_of(a), *y = how == RGN_COPY ? x : region_of(b);
    if (!t || !x || !y || !how || how > RGN_COPY) return 0;
    region_combine(t, x, y, how);
    return region_kind(t);
}
u32 ce_OffsetRgn(u32 h, int32_t dx, int32_t dy) { region_t *g = region_of(h); if (g) region_move(g, dx, dy); return g ? region_kind(g) : 0; }
u32 ce_GetRgnBox(u32 h, u32 to) { region_t *g = region_of(h); if (g) *G(rect_t, to) = g->box; return g ? region_kind(g) : 0; }
u32 ce_PtInRegion(u32 h, int32_t x, int32_t y) { region_t *g = region_of(h); for (u32 i = 0; g && i < g->n; i++) if (rect_has(&g->r[i], x, y)) return 1; return 0; }
u32 ce_RectInRegion(u32 h, u32 r) { region_t *g = region_of(h); rect_t x; for (u32 i = 0; g && i < g->n; i++) if (rect_and(&x, &g->r[i], G(rect_t, r))) return 1; return 0; }
u32 ce_EqualRgn(u32 a, u32 b) {
    region_t *x = region_of(a), *y = region_of(b), t = { 0 };
    if (!x || !y) return 0;
    region_combine(&t, x, y, RGN_XOR);
    bool same = !t.n;
    region_free(&t);
    return same;
}
u32 ce_FillRgn(u32 hdc, u32 h, u32 brush) {
    dc_t *d = gdi_dc(hdc);
    region_t *g = region_of(h);
    brush_t *b = gdi_brush(brush);
    if (!d || !g || !b) return 0;
    for (u32 i = 0; i < g->n; i++) gdi_fill_brush(d, &g->r[i], b, PATCOPY);
    return 1;
}
u32 ce_GetRegionData(u32 h, u32 bytes, u32 to) {
    region_t *g = region_of(h);
    if (!g) return 0;
    u32 need = 32 + g->n * 16;
    if (!to) return need;
    if (bytes < need) return 0;
    u32 *p = G(u32, to);
    p[0] = 32; p[1] = 1; p[2] = g->n; p[3] = g->n * 16;
    memcpy(p + 4, &g->box, 16);
    if (g->n) memcpy(p + 8, g->r, g->n * 16);
    return need;
}

/* A clip region is in the device's units: the viewport's origin does not move it */
u32 ce_SelectClipRgn(u32 hdc, u32 h) {
    dc_t *d = gdi_dc(hdc);
    region_t *g = h ? region_of(h) : NULL;
    if (!d || (h && !g)) return 0;
    d->clipped = g != NULL;
    if (g) { region_copy(&d->user, g); region_move(&d->user, d->ox, d->oy); }
    gdi_clip_again(d);
    return region_kind(&d->clip);
}
static u32 clip_rect(u32 hdc, int32_t l, int32_t t, int32_t r, int32_t b, u32 how) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    rect_t x = rect_moved(&(rect_t){ l, t, r, b }, d->ox + d->viewport.x, d->oy + d->viewport.y);
    if (!d->clipped) region_copy(&d->user, &d->visible);
    d->clipped = true;
    region_rect(&d->user, &x, how);
    gdi_clip_again(d);
    return region_kind(&d->clip);
}
u32 ce_IntersectClipRect(u32 hdc, int32_t l, int32_t t, int32_t r, int32_t b) { return clip_rect(hdc, l, t, r, b, RGN_AND); }
u32 ce_ExcludeClipRect(u32 hdc, int32_t l, int32_t t, int32_t r, int32_t b) { return clip_rect(hdc, l, t, r, b, RGN_DIFF); }
u32 ce_GetClipBox(u32 hdc, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    *G(rect_t, to) = d->clip.n ? rect_moved(&d->clip.box, -d->ox - d->viewport.x, -d->oy - d->viewport.y) : (rect_t){ 0 };
    return region_kind(&d->clip);
}
u32 ce_GetClipRgn(u32 hdc, u32 h) {
    dc_t *d = gdi_dc(hdc);
    region_t *g = region_of(h);
    if (!d || !g) return ~0u;
    if (!d->clipped) return 0;
    region_copy(g, &d->user);
    region_move(g, -d->ox, -d->oy);
    return 1;
}
u32 ce_RectVisible(u32 hdc, u32 r) {
    dc_t *d = gdi_dc(hdc);
    rect_t x, want;
    if (!d) return ~0u;
    want = rect_moved(G(rect_t, r), d->ox + d->viewport.x, d->oy + d->viewport.y);
    for (u32 i = 0; i < d->clip.n; i++) if (rect_and(&x, &want, &d->clip.r[i])) return 1;
    return 0;
}

/* ---- the start and the end ---- */

void gdi_init(void) {
    plat_screen_t p;
    fonts_init();
    memset(handles, 0, sizeof handles);
    if (!plat_screen(&p)) return;
    scratch = p.scratch;
    gdi_screen = (surface_t){ .bits = (uint8_t *)p.pixels, .stride = p.stride, .w = p.w, .h = p.h, .bpp = 16 };
    gdi_screen_rect = (rect_t){ 0, 0, p.w, p.h };
    memcpy(colors, color_defaults, sizeof colors);
    for (u32 i = 0; i < 27; i++) system_brushes[i] = (brush_t){ .h = i | 0x40000000, .rgb = colors[i] };
    static const u32 brush_colors[6] = { 0xffffff, 0xc0c0c0, 0x808080, 0x404040, 0, 0 }, pen_colors[3] = { 0xffffff, 0, 0 };
    for (u32 i = 0; i < 6; i++) { stock_brushes[i] = (brush_t){ .style = i == 5, .rgb = brush_colors[i] }; stock_brushes[i].h = gwe_new(OBJ_BRUSH, &stock_brushes[i]); }
    for (u32 i = 0; i < 3; i++) { stock_pens[i] = (pen_t){ .style = i == 2 ? 5 : 0, .width = 1, .rgb = pen_colors[i] }; stock_pens[i].h = gwe_new(OBJ_PEN, &stock_pens[i]); }
    stock_font = (font_t){ .f = { .height = -12, .weight = 400, .face = u"Tahoma" } };
    stock_font.h = gwe_new(OBJ_FONT, &stock_font);
    static u32 dark;
    no_bitmap = (bitmap_t){ .s = { .bits = (uint8_t *)&dark, .stride = 4, .w = 1, .h = 1, .bpp = 1 } };
    no_bitmap.h = gwe_new(OBJ_BITMAP, &no_bitmap);
    stock_palette = plat_alloc(sizeof *stock_palette, 8);
    if (stock_palette) { stock_palette->n = 256; default_colors(stock_palette->rgb, 256); stock_palette->h = gwe_new(OBJ_PAL, stock_palette); }
}
void gdi_end(void) {
    plat_screen_end();
    gdi_screen.bits = NULL;                     /* the memory goes with the program's */
}
