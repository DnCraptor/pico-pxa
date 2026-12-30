/*
 * pico-pxa: which fonts there are, and a font at a size, ready to be drawn. They come from three places: four are
 * in the flash (made by tools/fonts.py out of Arimo, Cousine and Tinos), then \Windows\*.ttf and \Windows\Fonts\*.ttf
 * on the card, and what a program adds with AddFontResource(). The card's go first. Everything here is in the
 * program's memory (PSRAM) and goes with it.
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <string.h>

#include "api.h"
#include "gwe_api.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

typedef uint32_t u32;
enum { ERROR_FILE_NOT_FOUND = 2, ERROR_INVALID_DATA = 13, ERROR_INVALID_PARAMETER = 87 };
#define P(p) ((u32)(uintptr_t)(p))

static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* ---- the ones in the flash ---- */

#ifndef CE_FONTS
#define CE_FONTS "src/ce/fonts/"                /* from where the compiler runs */
#endif
#define FONT(name, file) \
    __asm__(".pushsection .rodata.ce_font_" #name ",\"a\",%progbits\n .balign 4\n .global ce_font_" #name ", ce_font_" #name "_end\n" \
            "ce_font_" #name ":\n .incbin \"" CE_FONTS file "\"\nce_font_" #name "_end:\n .popsection\n"); \
    extern const uint8_t ce_font_##name[], ce_font_##name##_end[]
FONT(sans, "sans.ttf");
FONT(sans_bold, "sans-bold.ttf");
FONT(mono, "mono.ttf");
FONT(serif, "serif.ttf");

/* The names they go by; the system's, Tahoma, has bitmaps at its usual size */
#define DATA(name) ce_font_##name, ce_font_##name##_end
static const struct { const WCHAR *family; const uint8_t *data, *end; uint16_t weight; uint8_t bits; } own[] = {
    { u"Tahoma", DATA(sans), 400, FONT_SMALL }, { u"Tahoma", DATA(sans_bold), 700, FONT_SMALL },
    { u"Arial", DATA(sans), 400, 0 }, { u"Arial", DATA(sans_bold), 700, 0 },
    { u"Courier New", DATA(mono), 400, FONT_LARGE }, { u"Times New Roman", DATA(serif), 400, 0 },
};
static const WCHAR *const others[][2] = {       /* what programs ask for besides */
    { u"MS Sans Serif", u"Tahoma" }, { u"MS Shell Dlg", u"Tahoma" }, { u"System", u"Tahoma" }, { u"Verdana", u"Tahoma" }, { u"Helvetica", u"Arial" }, { u"Helv", u"Arial" },
    { u"Courier", u"Courier New" }, { u"Lucida Console", u"Courier New" }, { u"Fixedsys", u"Courier New" }, { u"Terminal", u"Courier New" }, { u"Consolas", u"Courier New" },
    { u"Times", u"Times New Roman" }, { u"MS Serif", u"Times New Roman" }, { u"Georgia", u"Times New Roman" }, { u"Tms Rmn", u"Times New Roman" },
};

/* ---- the list ---- */

u32 ce_FindFirstFileW(u32 name, u32 to);
u32 ce_FindNextFileW(u32 h, u32 to);
u32 ce_FindClose(u32 h);

enum { OPEN_MOST = 4, SLOTS = 12, SMOOTH_FROM = 14, SCAN_MOST = 64 };
struct face {
    face_t *next;
    ttfont *f;                                  /* NULL: a file that is not open */
    const uint8_t *data;                        /* in the flash */
    u32 size, at;                               /* the file's; where in it the font is */
    WCHAR *path;
    u32 handle, used, added;                    /* added: by how many AddFontResource() */
    bool system, bad;
    uint8_t bits;
    const WCHAR *family;
    uint16_t full[64], style[32], name[32];
    int32_t weight, italic, fixed, klass, symbol;
    int32_t gray, crisp;                        /* gasp: smooth up to this size; black and white up to that one */
};
static face_t *faces;
static font_real_t slots[SLOTS] CE_COLD_BSS;
static u32 stamps, now;
uint32_t ce_font_smooth;                        /* the setting: 0 the font's own idea, 1 all of them, 2 none */

static int read_face(void *p, u32 from, void *to, u32 n) { return ce_file_move(((face_t *)p)->handle, from, to, n, false); }

static void slot_free(font_real_t *r) {
    if (!r->stamp) return;
    tt_hint_free(r->hint);
    if (r->widths) plat_free(r->widths);
    memset(r, 0, sizeof *r);
}
static void face_close(face_t *f) {
    if (!f->f || f->data) return;
    for (u32 i = 0; i < SLOTS; i++) if (slots[i].face == f) slot_free(&slots[i]);
    tt_close(f->f);
    f->f = NULL;
    ce_CloseHandle(f->handle);
}
static bool handle_open(face_t *f) {
    f->handle = ce_CreateFileW(P(f->path), 0x80000000, 3, 0, 3, 0, 0);
    if (f->handle == ~0u) return false;
    f->size = ce_GetFileSize(f->handle, 0);
    return true;
}
/* Its tables, if it is a file, come into memory; not many are open at a time */
static bool face_open(face_t *f) {
    f->used = ++now;
    if (f->f || f->bad) return !f->bad;
    if (f->data) f->f = tt_open(f->data, f->size);
    else {
        for (;;) {
            face_t *oldest = NULL;
            u32 n = 0;
            for (face_t *i = faces; i; i = i->next) if (i->f && !i->data) { n++; if (!oldest || i->used < oldest->used) oldest = i; }
            if (n < OPEN_MOST) break;
            face_close(oldest);
        }
        if (handle_open(f) && !(f->f = tt_open_file(read_face, f, f->size, f->at, 0))) ce_CloseHandle(f->handle);
    }
    f->bad = !f->f;
    return !f->bad;
}
static void face_free(face_t *f) {
    for (face_t **p = &faces; *p; p = &(*p)->next) if (*p == f) { *p = f->next; break; }
    face_close(f);
    plat_free(f->path);
    plat_free(f);
}

/* All fonts of a file go to the head of the list; how many there are */
static u32 file_add(const WCHAR *path, bool system) {
    u32 n = (ce_wide_length(path) + 1) * 2, found = 0, count = 1;
    for (u32 i = 0; i < count; i++) {
        face_t *f = plat_alloc(sizeof *f, 8);
        if (!f) break;
        memset(f, 0, sizeof *f);
        f->path = plat_alloc(n, 4);
        if (!f->path) { plat_free(f); break; }
        memcpy(f->path, path, n);
        ttfont *t = NULL;
        if (handle_open(f)) {
            uint8_t h[12], b[4];
            if (read_face(f, 0, h, 12) && !memcmp(h, "ttcf", 4)) {              /* a collection */
                count = (u32)(h[8] << 24 | h[9] << 16 | h[10] << 8 | h[11]);
                if (count > 16) count = 16;
                if (i < count && read_face(f, 12 + 4 * i, b, 4)) f->at = (u32)(b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]);
            }
            t = tt_open_file(read_face, f, f->size, f->at, 1);
        }
        if (t) {
            const ttinfo *in = tt_info(t);
            memcpy(f->name, in->family, sizeof f->name);
            memcpy(f->full, in->full, sizeof f->full);
            memcpy(f->style, in->style, sizeof f->style);
            f->family = f->name;
            f->weight = in->weight; f->italic = in->italic; f->fixed = in->fixed; f->klass = in->family_class; f->symbol = in->symbol;
            tt_smooth_sizes(t, &f->gray, &f->crisp);
            f->system = system;
            f->next = faces;
            faces = f;
            found++;
            tt_close(t);
        }
        if (f->handle != ~0u) ce_CloseHandle(f->handle);
        if (!t) { plat_free(f->path); plat_free(f); if (count == 1) break; }
    }
    return found;
}
static void folder_add(const WCHAR *folder) {
    WCHAR path[300];
    struct { u32 attributes, times[6], high, low, oid; WCHAR name[260]; } d;
    u32 n = ce_wide_length(folder), left = SCAN_MOST;
    memcpy(path, folder, n * 2);
    memcpy(path + n, u"*.tt?", 12);
    u32 h = ce_FindFirstFileW(P(path), P(&d));
    if (h == ~0u) return;
    do {
        u32 k = ce_wide_length(d.name);
        if (d.attributes & 0x10 || n + k >= 300) continue;
        memcpy(path + n, d.name, (k + 1) * 2);
        if (file_add(path, true)) left--;
    } while (left && ce_FindNextFileW(h, P(&d)));
    ce_FindClose(h);
}
static void fonts_find(void) {
    if (faces) return;
    u32 error = ce_last_error;
    for (u32 i = sizeof own / sizeof *own; i--;) {
        face_t *f = plat_alloc(sizeof *f, 8);
        if (!f) return;
        memset(f, 0, sizeof *f);
        f->data = own[i].data;
        f->size = (u32)(own[i].end - own[i].data);
        f->family = own[i].family;
        f->weight = own[i].weight;
        f->bits = own[i].bits;
        if (!face_open(f)) { plat_free(f); continue; }
        const ttinfo *in = tt_info(f->f);
        f->fixed = in->fixed; f->klass = in->family_class;
        tt_smooth_sizes(f->f, &f->gray, &f->crisp);
        memcpy(f->style, in->style, sizeof f->style);
        u32 n = ce_wide_length(f->family);
        memcpy(f->full, f->family, n * 2);
        if (f->weight == 700) memcpy(f->full + n, u" Bold", 12);
        f->next = faces;
        faces = f;
    }
    folder_add(u"\\Windows\\");
    folder_add(u"\\Windows\\Fonts\\");
    ce_last_error = error;
}

/* ---- which one is meant ---- */

static bool same(const WCHAR *a, const WCHAR *b) { return !ce_wide_compare(a, b, 32); }
/* The one of a family that is nearest in weight and slant, one from the card before one in the flash */
static face_t *pick(const WCHAR *name, int32_t weight, bool italic) {
    face_t *best = NULL;
    int32_t least = 0;
    for (face_t *f = faces; f; f = f->next) {
        if (f->bad || (!same(name, f->family) && !same(name, f->full))) continue;
        int32_t d = weight - f->weight, score = (d < 0 ? -d : d) + (f->data ? 10000 : 0) + (italic != (f->italic != 0) ? 2000 : 0);
        if (!best || score < least) { best = f; least = score; }
    }
    return best;
}
static face_t *map(const logfont_t *l) {
    enum { FIXED = 1, ROMAN = 0x10, MODERN = 0x30 };
    const WCHAR *name = l->face + (*l->face == '@');                            /* "@": for vertical text */
    int32_t weight = l->weight ? l->weight : 400;
    face_t *f = *name ? pick(name, weight, l->italic) : NULL;
    for (u32 i = 0; !f && *name && i < sizeof others / sizeof *others; i++) if (same(name, others[i][0])) f = pick(others[i][1], weight, l->italic);
    if (!f) f = pick((l->pitch & 3) == FIXED || (l->pitch & 0xf0) == MODERN ? u"Courier New" : (l->pitch & 0xf0) == ROMAN ? u"Times New Roman" : u"Tahoma", weight, l->italic);
    return f;
}

/* What a font comes to; without memory for it, the bitmaps are always there */
static void realize(font_real_t *r) {
    static const ttinfo none = { .em = 2048, .ascent = 1854, .descent = 434, .avgw = 1191, .maxw = 2048 };
    face_t *f = r->k.face;
    const ttinfo *in = f ? tt_info(f->f) : &none;
    float k = (float)r->k.ppem / (float)in->em, wide = k;
    r->ascent = gdi_round((float)in->ascent * k);
    r->height = r->ascent + gdi_round((float)in->descent * k);
    if (r->height < 1) r->height = 1;
    r->internal = r->height > r->k.ppem ? r->height - r->k.ppem : 0;
    r->external = gdi_round((float)in->line_gap * k);
    r->average = gdi_round((float)in->avgw * k);
    if (r->average < 1) r->average = 1;
    if (r->k.width && r->k.width != r->average) { wide = (float)r->k.width / (float)in->avgw; r->average = r->k.width; r->stretched = true; }
    r->most = gdi_round((float)in->maxw * wide);
    if (r->k.bits == FONT_SMALL) { r->height = 13; r->ascent = 10; r->internal = 2; r->external = 0; r->average = 6; r->most = 11; }
    if (r->k.bits == FONT_LARGE) { r->height = 16; r->ascent = 12; r->internal = 2; r->external = 0; r->average = r->most = 8; }
    r->bold = r->k.bold ? 1 + (r->k.ppem - 1) / 50 : 0;
    r->most += r->bold;
    float c = 1, s = 0, lean = r->k.lean ? 0.25f : 0;
    if (r->k.angle) { const double a = r->k.angle * (3.14159265358979 / 1800); c = (float)cos(a); s = (float)sin(a); r->stretched = true; }
    r->along = c; r->across = s;
    r->wide = wide;
    r->m[0] = c * wide; r->m[1] = s * wide; r->m[2] = (c * lean - s) * k; r->m[3] = (s * lean + c) * k;
    r->line = r->k.ppem / 18 + 1;
    r->below = r->k.bits ? 1 : r->k.ppem / 11 + (r->k.ppem < 11);
    if (f && r->k.ppem >= 20) {
        ttmetrics m;
        tt_metrics(f->f, &m);
        if (m.under_size > 0) { r->line = gdi_round((float)m.under_size * k); r->below = gdi_round((float)-m.under_pos * k); }
    }
    if (r->line < 1) r->line = 1;
    if (r->k.bits) r->line = 1;
}
static font_real_t *slot_of(const font_key_t *k) {
    font_real_t *r = NULL;
    for (u32 i = 0; i < SLOTS; i++) if (slots[i].stamp && !memcmp(&slots[i].k, k, sizeof *k)) r = &slots[i];
    if (!r) {
        r = &slots[0];
        for (u32 i = 1; i < SLOTS; i++) if (slots[i].used < r->used) r = &slots[i];
        slot_free(r);
        memcpy(&r->k, k, sizeof *k);            /* with what is between its parts */
        r->face = k->face;
        r->stamp = ++stamps;
        realize(r);
    }
    r->used = ++now;
    return r;
}

font_real_t *font_real(font_t *o) {
    if (o->stamp && slots[o->slot].stamp == o->stamp) {
        font_real_t *r = &slots[o->slot];
        r->used = ++now;
        if (r->face) r->face->used = now;
        return r;
    }
    const logfont_t *l = &o->f;
    font_key_t k;
    face_t *f;
    u32 error = ce_last_error;
    memset(&k, 0, sizeof k);
    fonts_find();
    do f = map(l); while (f && !face_open(f));
    ce_last_error = error;
    int32_t h = l->height, cell = h < 0 ? 2 - h : h, em = 2048, high = 2288;
    if (f) { const ttinfo *in = tt_info(f->f); em = in->em; if (in->ascent + in->descent > 0) high = in->ascent + in->descent; else high = em; }
    int32_t ppem = h < 0 ? -h : h ? (h * em + high / 2) / high : 12;
    k.face = f;
    k.ppem = (int16_t)(ppem < 1 ? 1 : ppem > 500 ? 500 : ppem);
    k.width = (int16_t)(l->width < 0 ? -l->width : l->width);
    k.angle = (int16_t)(l->escapement % 3600);
    k.bold = l->weight >= 600 && (!f || f->weight < 600);
    k.lean = l->italic && !(f && f->italic);
    if (!f || (f->bits == FONT_SMALL && (cell == 0 || cell == 13 || cell == 14) && (!k.width || k.width == 6))) k.bits = FONT_SMALL;
    else if (f->bits == FONT_LARGE && (cell == 0 || cell == 16) && (!k.width || k.width == 8)) k.bits = FONT_LARGE;
    if (k.angle && f) k.bits = 0;
    if (k.bits) { k.width = 0; k.bold = l->weight >= 600; k.ppem = k.bits == FONT_SMALL ? 11 : 13; }
    font_real_t *r = slot_of(&k);
    o->slot = (u32)(r - slots);
    o->stamp = r->stamp;
    return r;
}
/* The same with a font from the flash, for characters that the first does not have */
static font_real_t *linked(font_real_t *r) {
    face_t *f = r->face;
    if (!f) return NULL;
    if (r->link_stamp && slots[r->link].stamp == r->link_stamp) { slots[r->link].used = ++now; return &slots[r->link]; }
    font_key_t k;
    memcpy(&k, &r->k, sizeof k);
    if (r->k.bits) k.bold = false;              /* the very font, without its bitmaps */
    else {
        int32_t weight = r->k.bold ? 700 : f->weight;
        f = NULL;
        for (face_t *i = faces; i; i = i->next)
            if (i->data && same(i->family, r->face->fixed ? u"Courier New" : r->face->klass == 0x10 ? u"Times New Roman" : u"Arial") && (!f || (weight >= 600) == (i->weight >= 600))) f = i;
        if (!f || f == r->face || !face_open(f)) return NULL;
        k.bold = weight >= 600 && f->weight < 600;
        k.lean = r->k.lean || r->face->italic;
    }
    k.face = f;
    k.bits = 0;
    font_real_t *l = slot_of(&k);
    r->link = (u32)(l - slots);
    r->link_stamp = l->stamp;
    return l;
}
font_real_t *font_outlines(font_real_t *r) { return r->k.bits ? linked(r) : r->face ? r : NULL; }
int32_t font_metrics(const font_real_t *r, ttmetrics *m) { tt_metrics(r->face->f, m); return tt_info(r->face->f)->em; }
font_real_t *font_find(font_real_t *r, u32 c, u32 *glyph) {
    u32 g = r->face && !r->k.bits ? tt_glyph_index(r->face->f, c) : 0;
    if (!g) {
        font_real_t *l = linked(r);
        u32 other = l ? tt_glyph_index(l->face->f, c) : 0;
        if (l && (other || r->k.bits)) { r = l; g = other; }
    }
    *glyph = g;
    return r;
}

/* ---- the glyphs ---- */

static tthint *hint_of(font_real_t *r) {
    if (!r->hint && !r->no_hint && !r->stretched) { r->hint = tt_hint_new(r->face->f, r->k.ppem); r->no_hint = !r->hint; }
    return r->hint;
}
int32_t font_advance(font_real_t *r, u32 glyph) {
    const ttinfo *in = tt_info(r->face->f);
    if (!r->widths && !r->no_widths) {          /* found once: 255 for the ones that are wider */
        r->n = tt_glyphs(r->face->f);
        r->widths = plat_alloc(r->n, 4);
        if (r->widths) memset(r->widths, 0, r->n); else r->no_widths = true;
        if (!r->stretched) tt_hdmx_load(r->face->f, r->k.ppem);
    }
    if (r->widths && glyph < r->n && r->widths[glyph] && r->widths[glyph] != 255) return r->widths[glyph] - 1;
    int32_t w = r->stretched ? -1 : tt_hdmx(r->face->f, r->k.ppem, glyph);
    if (w < 0 && !in->even && !r->stretched && hint_of(r)) {
        ttpath p;
        int drop, a = -1;
        if (tt_hint_path(r->hint, glyph, &p, &a, &drop)) { tt_path_free(&p); w = a; }
    }
    if (w < 0) w = gdi_round((float)tt_advance(r->face->f, glyph) * r->wide);
    w += r->bold != 0;
    if (r->widths && glyph < r->n) r->widths[glyph] = (uint8_t)(w < 0 || w > 253 ? 255 : w + 1);
    return w;
}
bool font_is_smooth(const font_real_t *r, const logfont_t *l) {
    if (ce_font_smooth == 2 || !r->face || r->k.bits || l->quality == 1 || l->quality == 3) return false;               /* DRAFT_, NONANTIALIASED_QUALITY */
    if (ce_font_smooth == 1 || l->quality >= 4 || r->k.angle) return true;                                                /* ANTIALIASED_, CLEARTYPE_QUALITY */
    return r->face->crisp || r->face->gray ? r->k.ppem <= r->face->gray || r->k.ppem > r->face->crisp : r->k.ppem >= SMOOTH_FROM;
}

/* One block for all, emptied when it is full */
enum { CACHE = 64 * 1024, HEADS = 256 };
static struct { u32 used; uint16_t head[HEADS]; u32 room[]; } *cache;
static font_glyph_t *large;                     /* the last one that is too large for it */

const font_glyph_t *font_glyph(font_real_t *r, u32 glyph, bool smooth) {
    const u32 key = r->stamp << 1 | smooth, head = (glyph * 31 + key * 7) % HEADS;
    if (!cache) {
        cache = plat_alloc(CACHE, 8);
        if (!cache) return NULL;
        memset(cache, 0, sizeof *cache);
    }
    for (u32 i = cache->head[head]; i;) {
        font_glyph_t *g = (font_glyph_t *)&cache->room[i - 1];
        if (g->key == key && g->glyph == glyph) return g;
        i = g->next;
    }
    if (large && large->key == key && large->glyph == glyph) return large;
    ttbits b;
    u32 error = ce_last_error;
    tt_draw(r->face->f, hint_of(r), glyph, r->m, r->k.lean && !r->stretched ? 0.25f : 0, smooth, &b);
    ce_last_error = error;
    if (!b.bits) b.w = b.h = b.pitch = 0;
    const u32 extra = b.w ? r->bold : 0, w = (u32)b.w + extra, pitch = smooth ? (w + 1) / 2 : (w + 7) / 8;
    const u32 words = (sizeof(font_glyph_t) + pitch * (u32)b.h + 3) / 4, most = (CACHE - sizeof *cache) / 4;
    font_glyph_t *g;
    if (words > most / 8) {
        if (large) plat_free(large);
        g = large = plat_alloc(words * 4, 4);
        if (!g) { if (b.bits) plat_free(b.bits); return NULL; }
        memset(g, 0, words * 4);
    } else {
        if (cache->used + words > most) memset(cache, 0, sizeof *cache);
        g = (font_glyph_t *)&cache->room[cache->used];
        memset(g, 0, words * 4);
        g->next = cache->head[head];
        cache->head[head] = (uint16_t)(cache->used + 1);
        cache->used += words;
    }
    g->key = key;
    g->glyph = glyph;
    g->x = (int16_t)b.x0; g->top = (int16_t)b.top; g->w = (uint16_t)w; g->h = (uint16_t)b.h; g->pitch = (uint16_t)pitch;
    for (u32 y = 0; y < (u32)b.h; y++) {        /* made bold: drawn again to the right */
        const uint8_t *from = b.bits + y * (u32)b.pitch;
        uint8_t *to = g->bits + y * pitch;
        if (!extra) { memcpy(to, from, pitch); continue; }
        for (u32 x = 0; x < (u32)b.w; x++) {
            if (!smooth) { if (from[x >> 3] >> (x & 7) & 1) for (u32 i = 0; i <= extra; i++) to[(x + i) >> 3] |= (uint8_t)(1u << ((x + i) & 7)); continue; }
            u32 v = from[x >> 1] >> (x & 1) * 4 & 15;
            for (u32 i = 0; v && i <= extra; i++) {
                uint8_t *p = &to[(x + i) >> 1];
                u32 shift = ((x + i) & 1) * 4;
                if ((*p >> shift & 15u) < v) *p = (uint8_t)((*p & ~(15u << shift)) | v << shift);
            }
        }
    }
    if (b.bits) plat_free(b.bits);
    return g;
}

/* ---- the API's side ---- */

const WCHAR *font_family(const font_real_t *r) { return r->face ? r->face->family : u"Tahoma"; }
void font_about(const face_t *f, font_about_t *a) {
    *a = (font_about_t){ .family = f->family, .full = f->full, .style = f->style, .weight = f->weight, .italic = f->italic != 0, .fixed = f->fixed != 0, .klass = (uint8_t)f->klass, .symbol = f->symbol != 0 };
}
const face_t *font_next(const face_t *f) {
    if (!f) fonts_find();
    for (f = f ? f->next : faces; f; f = f->next) {
        const face_t *i = f->data ? faces : NULL;
        while (i && (i->data || i->bad || !same(i->family, f->family))) i = i->next;
        if (!f->bad && !i) break;               /* one from the card hides the flash's of that name */
    }
    return f;
}
/* The file's own bytes: a table or all of it; -1: there is none */
int32_t font_data(font_real_t *r, u32 tag, u32 from, void *to, u32 n) {
    face_t *f = r->face;
    uint8_t d[16];
    u32 at = 0, size;
    if (!f) return -1;
    size = f->size;
    #define READ(where, p, k) (f->data ? (where) <= f->size && (k) <= f->size - (where) && memcpy(p, f->data + (where), k) : read_face(f, where, p, k))
    if (tag) {
        if (!READ(f->at, d, 12)) return -1;
        u32 count = (u32)(d[4] << 8 | d[5]), i = 0;
        for (; i < count; i++) if (!READ(f->at + 12 + 16 * i, d, 16)) return -1; else if (!memcmp(d, &tag, 4)) break;
        if (i == count) return -1;
        at = (u32)(d[8] << 24 | d[9] << 16 | d[10] << 8 | d[11]);
        size = (u32)(d[12] << 24 | d[13] << 16 | d[14] << 8 | d[15]);
    }
    if (!to || !n) return (int32_t)size;
    if (from >= size) return -1;
    if (n > size - from) n = size - from;
    return READ(at + from, to, n) ? (int32_t)n : -1;
}
static bool is_path(const face_t *f, const WCHAR *path) { return f->path && f->added && !ce_wide_compare(f->path, path, ~0u); }

u32 ce_AddFontResourceW(u32 name) {
    u32 n = 0;
    if (!name) return fail(ERROR_INVALID_PARAMETER);
    fonts_find();
    const WCHAR *path = G(const WCHAR, name);
    for (face_t *f = faces; f; f = f->next) if (is_path(f, path)) { f->added++; n++; }
    if (n) return n;
    n = file_add(path, false);
    face_t *f = faces;
    for (u32 i = 0; i < n; i++, f = f->next) f->added = 1;
    if (n) for (u32 i = 0; i < SLOTS; i++) slot_free(&slots[i]);                /* a name may mean another one now */
    else if (!ce_last_error) fail(ERROR_INVALID_DATA);
    return n;
}
u32 ce_RemoveFontResourceW(u32 name) {
    u32 n = 0;
    if (!name) return fail(ERROR_INVALID_PARAMETER);
    for (face_t *f = faces, *next; f; f = next) {
        next = f->next;
        if (!is_path(f, G(const WCHAR, name))) continue;
        n++;
        if (!--f->added) face_free(f);
    }
    if (n) for (u32 i = 0; i < SLOTS; i++) slot_free(&slots[i]);
    return n ? 1 : fail(ERROR_FILE_NOT_FOUND);
}

void fonts_init(void) {                         /* what was there went with the last program's memory */
    faces = NULL;
    cache = NULL;
    large = NULL;
    memset(slots, 0, sizeof slots);
    stamps = now = 0;
}
