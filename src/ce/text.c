/*
 * pico-pxa: text: two fonts, each character as wide as it is: 13 lines high, the system's, which is as
 * wide as CE's Tahoma, and 16 lines (or all 8 dots wide where a program asks for a fixed pitch), which
 * gets larger by whole numbers. TrueType is for later.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;

enum { TA_UPDATECP = 1, TA_RIGHT = 2, TA_CENTER = 6, TA_BOTTOM = 8, TA_BASELINE = 24 };
enum { HEIGHT = 16, ASCENT = 12, SMALL_HEIGHT = 13, SMALL_ASCENT = 10 };

static u32 glyph_of(u32 c) {                    /* in code page 866 */
    static const WCHAR more[] = u"\u2591\u2592\u2593\u2502\u2524\u2561\u2562\u2556\u2555\u2563\u2551\u2557\u255d\u255c\u255b\u2510\u2514\u2534\u252c\u251c\u2500\u253c\u255e\u255f"
        u"\u255a\u2554\u2569\u2566\u2560\u2550\u256c\u2567\u2568\u2564\u2565\u2559\u2558\u2552\u2553\u256b\u256a\u2518\u250c\u2588\u2584\u258c\u2590\u2580";     /* 0xb0 on */
    static const WCHAR last[] = u"\u0401\u0451\u0404\u0454\u0407\u0457\u040e\u045e\u00b0\u2022\u00b7\u221a\u2116\u00a4\u25a0\u00a0";                                /* 0xf0 on */
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
    if (c < 0x80) return c;
    if (c - 0x410 < 48) return c - 0x410 + 0x80;
    if (c - 0x440 < 16) return c - 0x440 + 0xe0;
    if (c - 0xc0 < 64) return (uint8_t)latin[c - 0xc0];
    for (u32 i = 0; i < 16; i++) if (last[i] == c) return i == 15 ? ' ' : 0xf0 + i;
    for (u32 i = 0; i < 48; i++) if (more[i] == c) return 0xb0 + i;
    switch (c) {
    case 0x2018: case 0x2019: case 0xb4: return '\'';
    case 0x201c: case 0x201d: case 0x201e: return '"';
    case 0xab: case 0x2039: return '<';
    case 0xbb: case 0x203a: return '>';
    case 0x2013: case 0x2014: case 0xad: return '-';
    case 0x2026: return 0xfa;
    case 0xa9: return 'c';
    case 0xae: return 'r';
    default: return '?';
    }
}

/* What a glyph has in its cell: the first column with ink, how many; of the 256 found once */
static uint8_t left_of[256], width_of[256];
static void measure(void) {
    if (width_of['A']) return;
    for (u32 c = 0; c < 256; c++) {
        u32 ink = 0;
        for (u32 y = 0; y < HEIGHT; y++) ink |= ce_font_8x16[c * HEIGHT + y];
        u32 l = ink ? (u32)__builtin_ctz(ink) : 0, r = ink ? 32 - (u32)__builtin_clz(ink) : 3;
        if (c - 0xb0 < 0x30) { l = 0; r = 8; }  /* they are joined */
        left_of[c] = (uint8_t)l;
        width_of[c] = (uint8_t)(r - l);
    }
}
typedef struct { u32 scale, bold; bool fixed, small; int32_t height, ascent; const logfont_t *f; } face_t;
static face_t face_of(const dc_t *d) {
    const logfont_t *f = &d->font->f;
    int32_t h = f->height < 0 ? -f->height + 2 : f->height;     /* < 0: without the line's upper margin */
    measure();
    bool fixed = (f->pitch & 3) == 1 || !ce_wide_compare(f->face, u"Courier", 7), small = h < HEIGHT && !fixed;
    int32_t k = h >= 28 ? (h + 4) / HEIGHT : 1;
    return (face_t){ (u32)k, f->weight >= 600, fixed, small, small ? SMALL_HEIGHT : HEIGHT * k, small ? SMALL_ASCENT : ASCENT * k, f };
}
static int32_t advance(const face_t *f, u32 g) {
    return (int32_t)(((f->small ? ce_font_small_width[g] : f->fixed || g - 0xb0 < 0x30 ? 8 : width_of[g] + 1u) + f->bold) * f->scale);
}

int32_t gdi_text_width(dc_t *d, const WCHAR *s, u32 n) {
    face_t f = face_of(d);
    int32_t w = 0;
    while (n--) w += advance(&f, glyph_of(*s++));
    return w;
}
static void draw(dc_t *d, const face_t *f, int32_t x, int32_t y, u32 g, u32 rgb) {
    const uint8_t *rows = ce_font_8x16 + g * HEIGHT;
    u32 l = f->fixed ? 0 : left_of[g], w = f->fixed ? 8 : width_of[g], k = f->scale, lines = f->small ? SMALL_HEIGHT : HEIGHT;
    if (f->small && !f->bold && !f->f->italic) { gdi_glyph(d, x, y, ce_font_small_width[g] + 1, SMALL_HEIGHT, (const uint8_t *)ce_font_small[g], 2, rgb); return; }
    if (k == 1 && !f->bold && !f->f->italic) {
        uint8_t moved[HEIGHT];
        for (u32 i = 0; i < HEIGHT; i++) moved[i] = rows[i] >> l;
        gdi_glyph(d, x, y, w, HEIGHT, moved, 1, rgb);
        return;
    }
    for (u32 r = 0; r < lines; r++) {           /* runs of dots, k times larger */
        u32 dots = f->small ? ce_font_small[g][r] : (u32)rows[r] >> l, slant = f->f->italic ? (lines - 1 - r) * k / 4 : 0;
        if (f->bold) dots |= dots << 1;
        while (dots) {
            u32 a = (u32)__builtin_ctz(dots), n = (u32)__builtin_ctz(~(dots >> a));
            int32_t px = x + (int32_t)(a * k + slant), py = y + (int32_t)(r * k);
            gdi_fill(d, &(rect_t){ px, py, px + (int32_t)(n * k), py + (int32_t)k }, rgb);
            dots &= ~(((1u << n) - 1) << a);
        }
    }
}
/* With an underline and the like; dx: the program's own distances */
static int32_t put(dc_t *d, int32_t x, int32_t y, const WCHAR *s, u32 n, u32 rgb, const int32_t *dx) {
    face_t f = face_of(d);
    int32_t at = x, k = (int32_t)f.scale;
    for (u32 i = 0; i < n; i++) {
        u32 g = glyph_of(s[i]);
        if (g != ' ') draw(d, &f, at, y, g, rgb);
        at += dx ? dx[i] : advance(&f, g);
    }
    if (f.f->underline) gdi_fill(d, &(rect_t){ x, y + f.ascent + k, at, y + f.ascent + 2 * k }, rgb);
    if (f.f->strikeout) gdi_fill(d, &(rect_t){ x, y + f.height / 2 - k, at, y + f.height / 2 }, rgb);
    return at - x;
}
void gdi_text(dc_t *d, int32_t x, int32_t y, const WCHAR *s, u32 n, u32 rgb) { put(d, x, y, s, n, rgb, NULL); }
int32_t gdi_text_height(dc_t *d) { return face_of(d).height; }

u32 ce_ExtTextOutW(u32 hdc, int32_t x, int32_t y, u32 options, u32 rect, u32 text, u32 n, u32 distances) {
    enum { OPAQUE = 2, CLIPPED = 4 };
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    const WCHAR *s = n ? G(const WCHAR, text) : u"";
    const int32_t *dx = distances ? G(const int32_t, distances) : NULL;
    const rect_t *r = rect ? G(const rect_t, rect) : NULL;
    if (n == ~0u) n = ce_wide_length(s);
    int32_t w = 0, h = gdi_text_height(d);
    if (dx) for (u32 i = 0; i < n; i++) w += dx[i];
    else w = gdi_text_width(d, s, n);
    if (d->align & TA_UPDATECP) { x = d->at.x; y = d->at.y; }
    if ((d->align & TA_CENTER) == TA_CENTER) x -= w / 2;
    else if (d->align & TA_RIGHT) x -= w;
    if ((d->align & TA_BASELINE) == TA_BASELINE) y -= face_of(d).ascent;
    else if (d->align & TA_BOTTOM) y -= h;
    if (options & OPAQUE && r) gdi_fill(d, r, d->back);
    if (options & CLIPPED && r) gdi_clip_more(d, r);
    if (d->back_mode == 2 && n && !(options & OPAQUE && r)) gdi_fill(d, &(rect_t){ x, y, x + w, y + h }, d->back);
    put(d, x, y, s, n, d->text, dx);
    if (options & CLIPPED && r) gdi_clip_again(d);
    if (d->align & TA_UPDATECP && !(d->align & TA_RIGHT)) d->at.x += w;
    return 1;
}

u32 ce_GetTextExtentExPointW(u32 hdc, u32 text, u32 n, int32_t most, u32 fit, u32 distances, u32 size) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    const WCHAR *s = G(const WCHAR, text);
    face_t f = face_of(d);
    if (n == ~0u) n = ce_wide_length(s);
    int32_t w = 0;
    u32 fits = 0;
    for (u32 i = 0; i < n; i++) {
        w += advance(&f, glyph_of(s[i]));
        if (fit && w > most) continue;          /* the size is the whole text's */
        fits = i + 1;
        if (distances) G(int32_t, distances)[i] = w;
    }
    if (fit) *G(u32, fit) = fits;
    if (size) *G(point_t, size) = (point_t){ w, f.height };
    return 1;
}
u32 ce_GetTextMetricsW(u32 hdc, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    face_t f = face_of(d);
    int32_t k = (int32_t)f.scale;
    struct { int32_t height, ascent, descent, internal, external, average, max, weight, overhang, ax, ay; WCHAR first, last, none, gap; uint8_t italic, underline, strikeout, pitch, charset; } *m = G(void, to);
    *m = (__typeof__(*m)){ f.height, f.ascent, f.height - f.ascent, 2 * k, 0, (f.fixed ? 8 : f.small ? 6 : 7) * k, (f.small ? 11 : 8) * k + (int32_t)f.bold, f.bold ? 700 : 400, 0, 96, 96,
        ' ', 0x44f, '?', ' ', f.f->italic, f.f->underline, f.f->strikeout, f.fixed ? 0 : 1, 0 };
    return 1;
}
/* The two fonts there are, or the sizes of one */
static u32 ask_font(u32 hdc, const WCHAR *face, int32_t height, u32 f, u32 param) {
    struct { logfont_t f; WCHAR full[64], style[32]; } l = { .f = { .height = height, .weight = 400, .pitch = *face == 'C' ? 0x31 : 0x22 } };    /* an ENUMLOGFONT: FIXED_PITCH, FF_MODERN; VARIABLE_PITCH, FF_SWISS */
    struct { u32 w[15]; } m = { 0 };            /* a TEXTMETRIC */
    memcpy(l.f.face, face, (ce_wide_length(face) + 1) * 2);
    memcpy(l.full, face, (ce_wide_length(face) + 1) * 2);
    memcpy(l.style, u"Regular", 16);
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    font_t *was = d->font, now = { .h = was->h, .f = l.f };
    d->font = &now;
    ce_GetTextMetricsW(hdc, (u32)(uintptr_t)&m);
    d->font = was;
    return (u32)xlat_call((u32)(uintptr_t)&l, (u32)(uintptr_t)&m, 1, param, f);                 /* RASTER_FONTTYPE */
}
u32 ce_EnumFontFamiliesW(u32 hdc, u32 family, u32 f, u32 param) {
    static const WCHAR *const faces[2] = { u"Tahoma", u"Courier New" };
    u32 r = 1;
    for (u32 i = 0; i < 2 && r; i++) {
        if (!family) r = ask_font(hdc, faces[i], HEIGHT, f, param);
        else if (!ce_wide_compare(G(const WCHAR, family), faces[i], ~0u)) for (int32_t h = i ? HEIGHT : SMALL_HEIGHT; h <= 3 * HEIGHT && r; h += h < HEIGHT ? HEIGHT - h : HEIGHT) r = ask_font(hdc, faces[i], h, f, param);
    }
    return r;
}
u32 ce_EnumFontsW(u32 hdc, u32 family, u32 f, u32 param) { return ce_EnumFontFamiliesW(hdc, family, f, param); }
u32 ce_GetTextFaceW(u32 hdc, u32 n, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    u32 have = ce_wide_length(d->font->f.face) + 1;
    if (!to) return have;
    if (!n) return 0;
    if (have > n) have = n;
    memcpy(G(WCHAR, to), d->font->f.face, have * 2);
    G(WCHAR, to)[have - 1] = 0;
    return have;
}
u32 ce_GetCharWidth32(u32 hdc, u32 first, u32 last, u32 to) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    face_t f = face_of(d);
    for (u32 c = first; c <= last && c < 0x10000; c++) G(int32_t, to)[c - first] = advance(&f, glyph_of(c));
    return 1;
}

/* ---- DrawText ---- */

enum { DT_CENTER = 1, DT_RIGHT = 2, DT_VCENTER = 4, DT_BOTTOM = 8, DT_WORDBREAK = 0x10, DT_SINGLELINE = 0x20, DT_NOCLIP = 0x100, DT_CALCRECT = 0x400,
       DT_NOPREFIX = 0x800, DT_END_ELLIPSIS = 0x8000 };
/* A line of at most `room` dots: its characters without the '&', which one of them is underlined */
typedef struct { WCHAR s[256]; u32 n; int32_t mark, w; } line_t;
static u32 take_line(dc_t *d, const WCHAR *s, u32 n, u32 flags, int32_t room, line_t *l) {
    face_t f = face_of(d);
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
        int32_t w = advance(&f, glyph_of(c));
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
    int32_t h = gdi_text_height(d), y = r.t, w = 0, lines = 0;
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
                gdi_fill(d, &(rect_t){ from, y + h - 3, to, y + h - 2 }, d->text);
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
