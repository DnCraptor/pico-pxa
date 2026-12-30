/*
 * truetype.h - TrueType fonts: a font file read and its glyphs drawn at any
 * size, hinted, black and white with dropout control or smooth, 16 steps.
 *
 * From murm386 (apps/win/core). Changed here: characters are Unicode's; a
 * font can be a file whose glyphs are read one by one; smooth glyphs.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#ifndef WIN_TRUETYPE_H
#define WIN_TRUETYPE_H

#include <stdint.h>

typedef struct ttfont ttfont;

/* what the font says of itself */
typedef struct {
    uint16_t family[32];            /* its name table's family */
    uint16_t full[64];              /* its full name */
    uint16_t style[32];             /* its subfamily: "Regular", "Bold" ... */
    int      em;                    /* units per em */
    int      ascent, descent;       /* OS/2's usWinAscent, usWinDescent (units) */
    int      line_gap;              /* what hhea's line gap leaves outside them */
    int      avgw, maxw;            /* OS/2's average width, hhea's largest advance */
    int      weight, italic, fixed, symbol;
    int      family_class;          /* FF_ROMAN, FF_SWISS ... */
    int      even;                  /* its widths are the em's share, whatever the hints do */
} ttinfo;

/* the rest of what it says, in font units (OUTLINETEXTMETRIC's) */
typedef struct {
    uint8_t  panose[10];
    int      fs_type, fs_selection;
    int      slope_rise, slope_run;     /* the caret's */
    int      italic_angle;              /* tenths of a degree */
    int      typo_ascender, typo_descender, typo_line_gap;
    int      cap_height, x_height;
    int      xmin, ymin, xmax, ymax;    /* every glyph's box */
    int      mac_ascent, mac_descent, mac_line_gap;
    int      min_ppem;
    int      sub_x, sub_y, sub_xoff, sub_yoff, sup_x, sup_y, sup_xoff, sup_yoff;
    int      strike_size, strike_pos, under_size, under_pos;
} ttmetrics;

/* Bytes of the file, anywhere in it */
typedef int (*tt_read)(void *file, uint32_t from, void *to, uint32_t n);
/* A font (NULL: not TrueType, or no memory). In memory, all of it: it stays
 * there; or in a file: the tables are read now (without the kerning and the
 * like, some 50 KB for Arial), a glyph when it is drawn. names: only what
 * tt_info() says is wanted, no glyphs. at: where the font begins in the file,
 * a collection (.TTC) has several */
ttfont *tt_open(const uint8_t *data, uint32_t size);
ttfont *tt_open_file(tt_read read, void *file, uint32_t size, uint32_t at, int names);
void tt_close(ttfont *f);
const ttinfo *tt_info(const ttfont *f);
void tt_metrics(const ttfont *f, ttmetrics *m);
/* is it a TrueType font (its first 12 bytes) */
int tt_is_ttf(const uint8_t *d, uint32_t n);

/* what its table "gasp" says: it wants to be smooth up to gray pixels an em, and
 * above crisp ones; 0, 0: it says nothing */
void tt_smooth_sizes(const ttfont *f, int32_t *gray, int32_t *crisp);

/* a character's glyph index (0: the missing one) */
unsigned tt_glyph_index(const ttfont *f, unsigned ch);
unsigned tt_glyphs(const ttfont *f);        /* how many there are */
/* its advance width in font units */
int tt_advance(const ttfont *f, unsigned glyph);

/* a glyph's outline, its points (x, y) made (m0 x + m2 y, m1 x + m3 y),
 * pixels, y up: each contour a TT_MOVE to its start, then TT_LINE to a
 * point, TT_QUAD through a control point (x0, y0) to (x1, y1), back to the
 * start, and TT_CLOSE */
enum { TT_MOVE, TT_LINE, TT_QUAD, TT_CLOSE };
typedef void (*tt_sink)(void *ctx, int op, float x0, float y0, float x1, float y1);
void tt_outline(const ttfont *f, unsigned glyph, const float m[4], tt_sink sink, void *ctx);

/* dropout control (SCANTYPE): none, simple (the left or lower pixel),
 * smart (the one nearest the span's middle); each with the stubs (a
 * stroke's end between two scan lines) or without */
enum {
    TT_DROPOUT_NONE, TT_DROPOUT_SIMPLE, TT_DROPOUT_SIMPLE_NOSTUBS, TT_DROPOUT_SMART,
    TT_DROPOUT_SMART_NOSTUBS
};

/* the font's hints (ttinterp.c) at a size: its instructions (fpgm, prep)
 * run for ppem pixels to the em; NULL if there is no memory */
typedef struct tthint tthint;
tthint *tt_hint_new(const ttfont *f, int ppem);
void tt_hint_free(tthint *h);
/* a glyph hinted: its outline (pixels, y up, its origin at 0) to the sink,
 * its advance (whole pixels), the dropout control its hints ask for;
 * 0 if it has none to draw (sink unused) */
int tt_hint_glyph(tthint *h, unsigned glyph, tt_sink sink, void *ctx, int *advance,
                  int *dropout);
/* a glyph's path: its points (26.6, y up), on the curve (bit 0), its
 * contours' last points; one win_alloc block (tt_path_free) */
typedef struct {
    int       n, ncont;
    int32_t  *x, *y;
    uint8_t  *on;
    uint16_t *ends;
} ttpath;

/* the glyph hinted (ttinterp.c): its path from its origin, its advance
 * (pixels), the dropout control its hints ask for; 0 if it cannot be */
int tt_hint_path(tthint *h, unsigned glyph, ttpath *out, int *advance, int *dropout);
int tt_hint_ppem(const tthint *h);
void tt_path_free(ttpath *p);

/* a glyph drawn: hinted, or (h NULL) at m[0], m[3] pixels per font unit, through
 * m as tt_outline() does it; slant: the hinted one leans by that share of its
 * height. smooth: rows of 4 bits a pixel, 15 all of it covered, the low ones on
 * the left; else 1 bit, bit 0 on the left. pitch: a row's bytes. The caller frees
 * them (plat_free); NULL for an empty one. x0: its left from the origin, top: its
 * top above the baseline (pixels), advance only hinted */
typedef struct { int w, h, x0, top, pitch, advance; uint8_t *bits; } ttbits;
void tt_draw(const ttfont *f, tthint *h, unsigned glyph, const float m[4], float slant, int smooth, ttbits *out);
/* the hdmx table's advance (pixels) of the glyph at ppem; -1 if none */
int tt_hdmx(const ttfont *f, int ppem, unsigned glyph);

/* the hdmx table's advances of a size read, if they are in a file */
void tt_hdmx_load(ttfont *f, int ppem);

#endif
