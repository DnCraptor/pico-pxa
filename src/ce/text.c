/*
 * pico-pxa: text. The fonts are TrueType (fonts.c), except at the two sizes where dots set by hand are easier to read:
 * 13 lines high, the system's, which is as wide as CE's Tahoma, and 16 lines, all 8 dots wide. The first has what
 * the TrueType fonts in the flash have, the second what code page 866 has; the rest comes out of a TrueType font.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;
#define P(p) ((u32)(uintptr_t)(p))
enum { ERROR_INVALID_HANDLE = 6, ERROR_INSUFFICIENT_BUFFER = 122 };

enum { TA_UPDATECP = 1, TA_RIGHT = 2, TA_CENTER = 6, TA_BOTTOM = 8, TA_BASELINE = 24 };

static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* A character's number: in code page 866, or 256 and its place among the small font's others; -1: it has no bitmap */
static int32_t bitmap_of(u32 c, bool small) {
    static const WCHAR more[] = u"\u2591\u2592\u2593\u2502\u2524\u2561\u2562\u2556\u2555\u2563\u2551\u2557\u255d\u255c\u255b\u2510\u2514\u2534\u252c\u251c\u2500\u253c\u255e\u255f"
        u"\u255a\u2554\u2569\u2566\u2560\u2550\u256c\u2567\u2568\u2564\u2565\u2559\u2558\u2552\u2553\u256b\u256a\u2518\u250c\u2588\u2584\u258c\u2590\u2580";     /* 0xb0 on */
    static const WCHAR last[] = u"\u0401\u0451\u0404\u0454\u0407\u0457\u040e\u045e\u00b0\u2022\u00b7\u221a\u2116\u00a4\u25a0\u00a0";                                /* 0xf0 on */
    if (c < 0x80) return (int32_t)c;
    if (c - 0x410 < 48) return (int32_t)c - 0x410 + 0x80;
    if (c - 0x440 < 16) return (int32_t)c - 0x440 + 0xe0;
    for (u32 i = 0; i < 16; i++) if (last[i] == c) return i == 15 ? ' ' : (int32_t)(0xf0 + i);
    for (u32 i = 0; i < 48; i++) if (more[i] == c) return (int32_t)(0xb0 + i);
    if (small) for (u32 lo = 0, hi = ce_font_small_more_n; lo < hi;) {
        u32 i = (lo + hi) / 2;
        if (ce_font_small_more[i].c == c) return (int32_t)(256 + i);
        if (ce_font_small_more[i].c < c) lo = i + 1; else hi = i;
    }
    return c == 0x2018 || c == 0x2019 || c == 0xb4 ? '\'' : c == 0x2013 || c == 0xad ? '-' : -1;
}
static u32 small_width(u32 g) { return g < 256 ? ce_font_small_width[g] : ce_font_small_more[g - 256].width; }

typedef struct { font_real_t *r; const logfont_t *f; bool indexes; int32_t extra; } text_t;     /* indexes: glyphs' numbers instead of characters */
typedef struct { font_real_t *r; u32 glyph; } sign_t;                                             /* r NULL: a bitmap */
static text_t text_of(const dc_t *d) { return (text_t){ font_real(d->font), &d->font->f, false, d->extra }; }

/* A character's glyph and how far the next one is */
static int32_t step(const text_t *t, u32 c, sign_t *s) {
    font_real_t *r = t->r;
    if (r->k.bits && !t->indexes) {
        int32_t g = bitmap_of(c, r->k.bits == FONT_SMALL);
        if (g < 0 && !r->face) g = '?';
        if (g >= 0) { *s = (sign_t){ NULL, (u32)g }; return (r->k.bits == FONT_LARGE ? 8 : (int32_t)small_width((u32)g)) + r->bold + t->extra; }
    }
    if (t->indexes) *s = (sign_t){ font_outlines(r), c };
    else s->r = font_find(r, c < ' ' ? ' ' : c, &s->glyph);
    if (!s->r) return t->extra;
    return (r->k.bits == FONT_LARGE ? 8 + r->bold : font_advance(s->r, s->glyph)) + t->extra;
}
static int32_t width(const text_t *t, const WCHAR *s, u32 n) {
    sign_t g;
    int32_t w = 0;
    while (n--) w += step(t, *s++, &g);
    return w;
}
int32_t gdi_text_width(dc_t *d, const WCHAR *s, u32 n) { text_t t = text_of(d); return width(&t, s, n); }
int32_t gdi_text_height(dc_t *d) { return font_real(d->font)->height; }

/* y: the top of its cell */
static void draw_bitmap(dc_t *d, const font_real_t *r, int32_t x, int32_t y, u32 g, u32 rgb) {
    const bool small = r->k.bits == FONT_SMALL;
    const u32 lines = (u32)r->height;
    const uint16_t *rows = !small ? NULL : g < 256 ? ce_font_small[g] : ce_font_small_more[g - 256].rows;
    uint16_t moved[16];
    if (small && !r->bold && !r->k.lean) { gdi_glyph(d, x, y, small_width(g) + 1, lines, (const uint8_t *)rows, 2, rgb); return; }
    for (u32 i = 0; i < lines; i++) {
        u32 dots = small ? rows[i] : ce_font_8x16[g * 16 + i];
        if (r->bold) dots |= dots << 1;
        moved[i] = (uint16_t)(r->k.lean ? dots << (lines - 1 - i) / 4 : dots);
    }
    gdi_glyph(d, x, y, 16, lines, (const uint8_t *)moved, 2, rgb);
}
/* From x on, on the baseline y; with an underline and the like; dx: the program's own distances */
static void put(dc_t *d, const text_t *t, int32_t x, int32_t y, const WCHAR *s, u32 n, u32 rgb, const int32_t *dx) {
    font_real_t *r = t->r;
    const bool smooth = font_is_smooth(r, t->f) && d->s->bpp > 8;
    int32_t at = 0;
    for (u32 i = 0; i < n; i++) {
        sign_t c;
        int32_t w = step(t, s[i], &c), px = x + at, py = y;
        if (r->k.angle) { px = x + gdi_round((float)at * r->along); py = y - gdi_round((float)at * r->across); }
        at += dx ? dx[i] : w;
        if (!c.r) { if (c.glyph != ' ') draw_bitmap(d, r, px, py - r->ascent, c.glyph, rgb); continue; }
        const font_glyph_t *g = font_glyph(c.r, c.glyph, smooth);
        if (g && g->w) (smooth ? gdi_glyph_smooth : gdi_glyph)(d, px + g->x, py - g->top, g->w, g->h, g->bits, g->pitch, rgb);
    }
    if (r->k.angle) return;
    int32_t middle = r->k.bits ? r->ascent - r->height / 2 + 1 : r->k.ppem * 26 / 100 + r->line / 2;
    if (t->f->underline) gdi_fill(d, &(rect_t){ x, y + r->below, x + at, y + r->below + r->line }, rgb);
    if (t->f->strikeout) gdi_fill(d, &(rect_t){ x, y - middle, x + at, y - middle + r->line }, rgb);
}
void gdi_text(dc_t *d, int32_t x, int32_t y, const WCHAR *s, u32 n, u32 rgb) { text_t t = text_of(d); put(d, &t, x, y + t.r->ascent, s, n, rgb, NULL); }

u32 ce_ExtTextOutW(u32 hdc, int32_t x, int32_t y, u32 options, u32 rect, u32 text, u32 n, u32 distances) {
    enum { OPAQUE = 2, CLIPPED = 4, GLYPH_INDEX = 16 };
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    const WCHAR *s = n ? G(const WCHAR, text) : u"";
    const int32_t *dx = distances ? G(const int32_t, distances) : NULL;
    const rect_t *r = rect ? G(const rect_t, rect) : NULL;
    text_t t = text_of(d);
    t.indexes = options & GLYPH_INDEX;
    if (n == ~0u) n = ce_wide_length(s);
    int32_t w = 0, h = t.r->height, along = 0, down = t.r->ascent;              /* from (x, y) to where the baseline starts */
    if (dx) for (u32 i = 0; i < n; i++) w += dx[i];
    else w = width(&t, s, n);
    if (d->align & TA_UPDATECP) { x = d->at.x; y = d->at.y; }
    if ((d->align & TA_CENTER) == TA_CENTER) along = -(w / 2);
    else if (d->align & TA_RIGHT) along = -w;
    if ((d->align & TA_BASELINE) == TA_BASELINE) down = 0;
    else if (d->align & TA_BOTTOM) down -= h;
    if (t.r->k.angle) {
        const float a = (float)along, b = (float)down;
        x += gdi_round(a * t.r->along + b * t.r->across);
        y += gdi_round(b * t.r->along - a * t.r->across);
    } else { x += along; y += down; }
    if (options & OPAQUE && r) gdi_fill(d, r, d->back);
    if (options & CLIPPED && r) gdi_clip_more(d, r);
    if (d->back_mode == 2 && n && !t.r->k.angle && !(options & OPAQUE && r)) gdi_fill(d, &(rect_t){ x, y - t.r->ascent, x + w, y - t.r->ascent + h }, d->back);
    put(d, &t, x, y, s, n, d->text, dx);
    if (options & CLIPPED && r) gdi_clip_again(d);
    if (d->align & TA_UPDATECP && !(d->align & TA_RIGHT)) d->at.x += w;
    return 1;
}

u32 ce_GetTextExtentExPointW(u32 hdc, u32 text, u32 n, int32_t most, u32 fit, u32 distances, u32 size) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    const WCHAR *s = G(const WCHAR, text);
    text_t t = text_of(d);
    sign_t g;
    if (n == ~0u) n = ce_wide_length(s);
    int32_t w = 0;
    u32 fits = 0;
    for (u32 i = 0; i < n; i++) {
        w += step(&t, s[i], &g);
        if (fit && w > most) continue;          /* the size is the whole text's */
        fits = i + 1;
        if (distances) G(int32_t, distances)[i] = w;
    }
    if (fit) *G(u32, fit) = fits;
    if (size) *G(point_t, size) = (point_t){ w, t.r->height };
    return 1;
}
u32 ce_SetTextCharacterExtra(u32 hdc, int32_t extra) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0x80000000;
    int32_t old = d->extra;
    d->extra = extra;
    return (u32)old;
}
u32 ce_GetTextCharacterExtra(u32 hdc) { dc_t *d = gdi_dc(hdc); return d ? (u32)d->extra : 0x80000000; }

/* ---- what a font is like ---- */

typedef struct {                                /* a TEXTMETRIC, the rest of a NEWTEXTMETRICEX */
    int32_t height, ascent, descent, internal, external, average, most, weight, overhang, ax, ay;
    WCHAR first, last, none, gap;
    uint8_t italic, underline, strikeout, pitch, charset;
    u32 flags, em, cell, em_average, signature[6];
} metrics_t;
enum { TEXTMETRIC = 60 };
static void metrics_of(font_t *o, metrics_t *m) {
    font_real_t *r = font_real(o);
    font_about_t a = { .weight = 400, .klass = 0x20 };
    if (r->face) font_about(r->face, &a);
    *m = (metrics_t){ r->height, r->ascent, r->height - r->ascent, r->internal, r->external, r->average, r->most, r->bold ? 700 : a.weight, 0, 96, 96,
        ' ', r->k.bits ? 0x44f : 0x266b, r->k.bits ? '?' : 0x1f, ' ', o->f.italic || a.italic, o->f.underline, o->f.strikeout, (uint8_t)((a.fixed ? 0 : 1) | 6 | a.klass),
        a.symbol ? 2 : o->f.charset == 1 ? 0 : o->f.charset, 0, 0, 0, 0, { 0 } };                 /* TMPF_VECTOR, TMPF_TRUETYPE */
}
u32 ce_GetTextMetricsW(u32 hdc, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    metrics_t m;
    metrics_of(d->font, &m);
    memcpy(G(void, to), &m, TEXTMETRIC);
    return 1;
}
/* The program is told of a font as it is 16 lines high */
static u32 ask_font(const face_t *face, u32 f, u32 param) {
    struct { logfont_t f; WCHAR full[64], style[32], script[32]; } l = { 0 };                       /* an ENUMLOGFONTEX */
    font_about_t a;
    font_t o = { 0 };
    metrics_t m;
    font_about(face, &a);
    l.f = (logfont_t){ .height = 16, .weight = a.weight, .italic = a.italic, .charset = a.symbol ? 2 : 0, .out = 3, .clip = 2, .quality = 1, .pitch = (uint8_t)((a.fixed ? 1 : 2) | a.klass) };
    memcpy(l.f.face, a.family, (ce_wide_length(a.family) + 1) * 2);
    memcpy(l.full, a.full, (ce_wide_length(a.full) + 1) * 2);
    memcpy(l.style, a.style, (ce_wide_length(a.style) + 1) * 2);
    memcpy(l.script, u"Western", 16);
    o.f = l.f;
    metrics_of(&o, &m);
    l.f.width = m.average;
    m.flags = (a.italic ? 1 : 0) | (a.weight >= 600 ? 0x20 : 0) | (!a.italic && a.weight < 600 ? 0x40 : 0);
    m.em = 2048;
    m.cell = (u32)(m.height * 2048 / (m.height - m.internal));
    m.em_average = (u32)(m.average * 2048 / (m.height - m.internal));
    m.signature[0] = 0x287;                     /* Latin, Greek, Cyrillic, ... */
    m.signature[4] = 0x9f;                      /* code pages 1252, 1250, 1251, 1253, 1254, 1257 */
    return (u32)xlat_call(P(&l), P(&m), 4, param, f);                                               /* TRUETYPE_FONTTYPE */
}
/* One of each family, or all of one. The program may add and remove some in between */
static u32 ask_fonts(u32 hdc, const WCHAR *family, u32 f, u32 param) {
    enum { MOST = 128 };
    const face_t **all = gdi_dc(hdc) ? plat_alloc(MOST * sizeof *all, 8) : NULL;
    u32 n = 0, r = 1;
    if (!all) return 0;
    for (const face_t *i = font_next(NULL); i && n < MOST; i = font_next(i)) {
        font_about_t a, b;
        bool wanted = true;
        font_about(i, &a);
        if (family) wanted = !ce_wide_compare(a.family, family, 32) || !ce_wide_compare(a.full, family, 32);
        else for (u32 k = 0; k < n && wanted; k++) { font_about(all[k], &b); wanted = ce_wide_compare(a.family, b.family, 32) != 0; }
        if (wanted) all[n++] = i;
    }
    for (u32 k = 0; k < n && r; k++) {
        const face_t *i = font_next(NULL);
        while (i && i != all[k]) i = font_next(i);
        if (i) r = ask_font(i, f, param);
    }
    plat_free(all);
    return r;
}
u32 ce_EnumFontFamiliesW(u32 hdc, u32 family, u32 f, u32 param) { return ask_fonts(hdc, family ? G(const WCHAR, family) : NULL, f, param); }
u32 ce_EnumFontsW(u32 hdc, u32 family, u32 f, u32 param) { return ce_EnumFontFamiliesW(hdc, family, f, param); }
u32 ce_EnumFontFamiliesExW(u32 hdc, u32 log, u32 f, u32 param, u32 flags) {
    const logfont_t *l = G(const logfont_t, log);
    (void)flags;
    return ask_fonts(hdc, log && *l->face ? l->face : NULL, f, param);
}
u32 ce_GetTextFaceW(u32 hdc, u32 n, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    const WCHAR *name = font_family(font_real(d->font));
    u32 have = ce_wide_length(name) + 1;
    if (!to) return have;
    if (!n) return 0;
    if (have > n) have = n;
    memcpy(G(WCHAR, to), name, have * 2);
    G(WCHAR, to)[have - 1] = 0;
    return have;
}
u32 ce_GetCharWidth32(u32 hdc, u32 first, u32 last, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    text_t t = text_of(d);
    sign_t g;
    t.extra = 0;
    for (u32 c = first; c <= last && c < 0x10000; c++) G(int32_t, to)[c - first] = step(&t, c, &g);
    return 1;
}
/* What is left of the ink, the ink, what is right of it */
typedef struct { int32_t a; u32 b; int32_t c; } abc_t;
static abc_t abc_of(const text_t *t, u32 c) {
    sign_t s;
    int32_t w = step(t, c, &s);
    if (!s.r) return (abc_t){ 0, (u32)(w - 1), 1 };
    const font_glyph_t *g = font_glyph(s.r, s.glyph, false);
    return g ? (abc_t){ g->x, g->w, w - g->x - g->w } : (abc_t){ 0, 0, w };
}
u32 ce_GetCharABCWidths(u32 hdc, u32 first, u32 last, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d || !to) return 0;
    text_t t = text_of(d);
    t.extra = 0;
    for (u32 c = first; c <= last && c < 0x10000; c++) G(abc_t, to)[c - first] = abc_of(&t, c);
    return 1;
}
u32 ce_GetCharABCWidthsI(u32 hdc, u32 first, u32 n, u32 indexes, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d || !to) return 0;
    text_t t = text_of(d);
    t.extra = 0;
    t.indexes = true;
    for (u32 i = 0; i < n; i++) G(abc_t, to)[i] = abc_of(&t, indexes ? G(const uint16_t, indexes)[i] : first + i);
    return 1;
}
u32 ce_GetFontData(u32 hdc, u32 table, u32 from, u32 to, u32 n) {
    dc_t *d = gdi_dc(hdc);
    return d ? (u32)font_data(font_real(d->font), table, from, to ? G(void, to) : NULL, n) : ~0u;
}
u32 ce_GetOutlineTextMetricsW(u32 hdc, u32 bytes, u32 to) {
    dc_t *d = gdi_dc(hdc);
    struct {
        u32 size;
        uint8_t text[TEXTMETRIC], filler, panose[10];
        u32 selection, type;
        int32_t rise, run, italic;
        u32 em;
        int32_t ascent, descent;
        u32 gap, cap, x;
        rect_t box;
        int32_t mac_ascent, mac_descent;
        u32 mac_gap, least;
        point_t sub, sub_at, super, super_at;
        u32 strike_size;
        int32_t strike, under_size, under;
        u32 names[4];                           /* the family, the face, the style, the full name: from the start */
    } o = { 0 };
    if (!d) return 0;
    font_real_t *r = font_real(d->font);
    metrics_t t;
    font_about_t a;
    ttmetrics m;
    if (!r->face) return fail(ERROR_INVALID_HANDLE);
    font_about(r->face, &a);
    const WCHAR *const names[4] = { a.family, a.full, a.style, a.full };
    u32 size = sizeof o;
    for (u32 i = 0; i < 4; i++) { o.names[i] = size; size += (ce_wide_length(names[i]) + 1) * 2; }
    if (!to) return size;
    if (bytes < sizeof o) return fail(ERROR_INSUFFICIENT_BUFFER);
    metrics_of(d->font, &t);
    const float k = (float)r->k.ppem / (float)font_metrics(r, &m);
    #define S(v) (gdi_round((float)(v) * k))
    o.size = size;
    memcpy(o.text, &t, TEXTMETRIC);
    memcpy(o.panose, m.panose, 10);
    o.selection = ((u32)m.fs_selection & ~0x12u) | (d->font->f.underline ? 2 : 0) | (d->font->f.strikeout ? 16 : 0);
    o.type = (u32)m.fs_type;
    o.rise = m.slope_rise; o.run = m.slope_run; o.italic = m.italic_angle;
    o.em = (u32)gdi_round((float)r->k.ppem / k);
    o.ascent = S(m.typo_ascender); o.descent = S(m.typo_descender); o.gap = (u32)S(m.typo_line_gap);
    o.cap = (u32)S(m.cap_height); o.x = (u32)S(m.x_height);
    o.box = (rect_t){ S(m.xmin), S(m.ymax), S(m.xmax), S(m.ymin) };
    o.mac_ascent = S(m.mac_ascent); o.mac_descent = S(m.mac_descent); o.mac_gap = (u32)S(m.mac_line_gap);
    o.least = (u32)m.min_ppem;
    o.sub = (point_t){ S(m.sub_x), S(m.sub_y) }; o.sub_at = (point_t){ S(m.sub_xoff), S(m.sub_yoff) };
    o.super = (point_t){ S(m.sup_x), S(m.sup_y) }; o.super_at = (point_t){ S(m.sup_xoff), S(m.sup_yoff) };
    o.strike_size = (u32)S(m.strike_size); o.strike = S(m.strike_pos); o.under_size = S(m.under_size); o.under = S(m.under_pos);
    memcpy(G(void, to), &o, sizeof o);
    for (u32 i = 0; i < 4; i++) { u32 n = (ce_wide_length(names[i]) + 1) * 2; if (o.names[i] + n <= bytes) memcpy(G(char, to) + o.names[i], names[i], n); }
    return size < bytes ? size : bytes;
}

/* ---- DrawText ---- */

enum { DT_CENTER = 1, DT_RIGHT = 2, DT_VCENTER = 4, DT_BOTTOM = 8, DT_WORDBREAK = 0x10, DT_SINGLELINE = 0x20, DT_NOCLIP = 0x100, DT_CALCRECT = 0x400,
       DT_EXTERNALLEADING = 0x200, DT_NOPREFIX = 0x800, DT_END_ELLIPSIS = 0x8000 };
/* A line of at most `room` dots: its characters without the '&', which one of them is underlined */
typedef struct { WCHAR s[256]; u32 n; int32_t mark, w; } line_t;
static u32 take_line(dc_t *d, const WCHAR *s, u32 n, u32 flags, int32_t room, line_t *l) {
    text_t t = text_of(d);
    sign_t g;
    u32 i = 0, space = 0, n_space = 0;
    int32_t w_space = 0;
    l->n = 0;
    l->mark = -1;
    l->w = 0;
    while (i < n) {
        u32 c = s[i];
        if ((c == '\r' || c == '\n') && !(flags & DT_SINGLELINE)) return i + (c == '\r' && i + 1 < n && s[i + 1] == '\n' ? 2 : 1);
        if (c == '&' && !(flags & DT_NOPREFIX) && i + 1 < n) { c = s[++i]; if (c != '&') l->mark = (int32_t)l->n; }
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (c == ' ') { space = i + 1; n_space = l->n; w_space = l->w; }
        int32_t w = step(&t, c, &g);
        if (flags & DT_WORDBREAK && l->w + w > room && l->n && c != ' ') {
            if (space) { l->n = n_space; l->w = w_space; return space; }
            return i;
        }
        if (l->n < 256) { l->s[l->n++] = (WCHAR)c; l->w += w; }
        i++;
    }
    return i;
}
u32 ce_DrawTextW(u32 hdc, u32 text, u32 count, u32 rect, u32 flags) {
    dc_t *d = gdi_dc(hdc);
    if (!d || !text || !rect) return 0;
    const WCHAR *s = G(const WCHAR, text);
    rect_t *out = G(rect_t, rect), r = *out;
    u32 n = count == ~0u ? ce_wide_length(s) : count;
    const font_real_t *f = font_real(d->font);
    int32_t h = f->height + (flags & DT_EXTERNALLEADING ? f->external : 0), under = f->ascent + (f->k.bits ? 0 : 1), y = r.t, w = 0, lines = 0;
    line_t *l = plat_alloc(sizeof *l, 8);
    if (!l) return 0;
    if (flags & DT_SINGLELINE) flags &= ~(u32)DT_WORDBREAK;
    if (flags & DT_SINGLELINE && flags & DT_VCENTER) y = r.t + (r.b - r.t - h) / 2;
    else if (flags & DT_SINGLELINE && flags & DT_BOTTOM) y = r.b - h;
    if (!(flags & (DT_CALCRECT | DT_NOCLIP))) gdi_clip_more(d, &r);
    do {
        u32 used = take_line(d, s, n, flags, r.r - r.l, l);
        s += used;
        n -= used;
        if (flags & DT_END_ELLIPSIS && l->w > r.r - r.l) {
            int32_t dots = gdi_text_width(d, u"...", 3);
            while (l->n && l->w + dots > r.r - r.l) l->w -= gdi_text_width(d, &l->s[--l->n], 1);
            for (u32 i = 0; i < 3 && l->n < 256; i++) l->s[l->n++] = '.';
            l->w += dots;
        }
        if (l->w > w) w = l->w;
        if (!(flags & DT_CALCRECT)) {
            int32_t x = flags & DT_CENTER ? r.l + (r.r - r.l - l->w) / 2 : flags & DT_RIGHT ? r.r - l->w : r.l;
            if (d->back_mode == 2) gdi_fill(d, &(rect_t){ x, y, x + l->w, y + h }, d->back);
            gdi_text(d, x, y, l->s, l->n, d->text);
            if (l->mark >= 0) {
                int32_t from = x + gdi_text_width(d, l->s, (u32)l->mark), to = from + gdi_text_width(d, l->s + l->mark, 1) - 1;
                gdi_fill(d, &(rect_t){ from, y + under, to, y + under + 1 }, d->text);
            }
        }
        y += h;
        lines++;
    } while (n && !(flags & DT_SINGLELINE) && (flags & (DT_CALCRECT | DT_NOCLIP) || y < r.b));
    if (flags & DT_CALCRECT) {
        out->r = r.l + w;
        out->b = r.t + lines * h;
    } else if (!(flags & DT_NOCLIP)) gdi_clip_again(d);
    plat_free(l);
    return (u32)(y - r.t);
}
