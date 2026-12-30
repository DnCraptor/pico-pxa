/*
 * pico-pxa: what the parts of GWES share: windows (window.c), messages (message.c), drawing (gdi.c,
 * text.c), regions (region.c). Menus, dialogs and controls share more: control.h.
 * SPDX-License-Identifier: MIT
 *
 * One program at a time has the screen, so the tree of windows, the focus and the clipboard are
 * global; the message queues are its threads'. Native code is not interrupted by other threads, but
 * a message sent to a window procedure is a call into the program: afterwards a window may be gone,
 * and pointers to it have to be looked up again from its handle.
 */
#ifndef CE_GWE_H
#define CE_GWE_H

#include "ce.h"
#include "truetype.h"

typedef struct { int32_t l, t, r, b; } rect_t;  /* a RECT */
typedef struct { int32_t x, y; } point_t;       /* a POINT */

/* ---- region.c: lists of rectangles that do not overlap ---- */

typedef struct { rect_t box, *r; uint32_t n, room; } region_t;
enum { RGN_AND = 1, RGN_OR, RGN_XOR, RGN_DIFF, RGN_COPY };
bool rect_empty(const rect_t *r);
bool rect_and(rect_t *to, const rect_t *a, const rect_t *b);    /* false: nothing in common, *to is empty */
void rect_or(rect_t *to, const rect_t *a, const rect_t *b);     /* the smallest one with both */
bool rect_has(const rect_t *r, int32_t x, int32_t y);
rect_t rect_moved(const rect_t *r, int32_t dx, int32_t dy);
void region_set(region_t *g, const rect_t *r);
void region_free(region_t *g);
void region_copy(region_t *to, const region_t *from);
void region_combine(region_t *to, const region_t *a, const region_t *b, uint32_t how);  /* `to` may be a or b */
void region_rect(region_t *g, const rect_t *r, uint32_t how);                           /* g = g how r */
void region_move(region_t *g, int32_t dx, int32_t dy);
uint32_t region_kind(const region_t *g);        /* NULLREGION 1, SIMPLEREGION 2, COMPLEXREGION 3 */

/* ---- handles of windows and drawing objects ---- */

/* The kinds of GetObjectType(), then others */
enum { OBJ_PEN = 1, OBJ_BRUSH, OBJ_DC, OBJ_PAL = 5, OBJ_FONT, OBJ_BITMAP, OBJ_REGION, OBJ_MEMDC = 10, OBJ_WINDOW = 32, OBJ_CURSOR, OBJ_ACCEL, OBJ_MENU };
uint32_t gwe_new(uint32_t kind, void *p);       /* 0: no more */
void *gwe_get(uint32_t h, uint32_t kind);       /* NULL: it is none */
void *gwe_any(uint32_t h, uint32_t *kind);
void gwe_drop(uint32_t h);
/* The first function that needs the screen takes it. false: there is no memory for it. */
bool gwe_start(void);
void gwe_end(void);                             /* the program has ended */
void gwe_thread_ends(uint32_t thread);          /* its windows, its queue */

/* ---- gdi.c ---- */

/* Colours are 0xRRGGBB here; the program's COLORREF is 0x00BBGGRR */
static inline uint32_t gdi_rgb(uint32_t c) { return (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff); }
#define gdi_colorref gdi_rgb

typedef struct {
    uint8_t *bits;                              /* the top line */
    int32_t stride, w, h;                       /* stride < 0: a bottom-up bitmap */
    uint8_t bpp;
    bool x555;                                  /* 16 bits: 5-5-5, not 5-6-5 */
    uint32_t *colors;                           /* up to 8 bits: 0xRRGGBB */
} surface_t;

typedef struct { uint32_t h, users; surface_t s; void *memory; } bitmap_t;      /* memory: of the bits, if ours */
typedef struct { uint32_t h, style, rgb; bitmap_t *pattern; } brush_t;          /* style: 0 solid, 1 none, 3 pattern */
typedef struct { uint32_t h, style, width, rgb; } pen_t;                        /* style: 0 solid, 1 dash, 5 none */
typedef struct { int32_t height, width, escapement, orientation, weight; uint8_t italic, underline, strikeout, charset, out, clip, quality, pitch; WCHAR face[32]; } logfont_t;
typedef struct { uint32_t h; logfont_t f; uint32_t slot, stamp; } font_t;   /* the last two: fonts.c's */
typedef struct { uint32_t h, n, rgb[256]; } palette_t;
typedef struct { uint32_t h; region_t g; } hrgn_t;

struct window;
typedef struct dc {
    uint32_t h, kind;
    surface_t *s;
    struct window *wnd;                         /* NULL: a memory DC, or the whole screen's */
    bool whole;                                 /* the window with its frame */
    uint32_t seen;                              /* the layout of the windows that `clip` was made for */
    int32_t ox, oy;                             /* where the program's (0, 0) is on the surface */
    int32_t extra;                              /* SetTextCharacterExtra() */
    region_t visible, user, clip;               /* on the surface; user: SelectClipRgn's; clip: both */
    bool clipped, painting;                     /* user counts; visible is BeginPaint()'s and stays */
    bitmap_t *bitmap;
    brush_t *brush;
    pen_t *pen;
    font_t *font;
    palette_t *palette;
    uint32_t text, back;                        /* 0xRRGGBB */
    uint32_t back_mode, align, rop2;            /* 1 transparent, 2 opaque; TA_*; R2_* */
    point_t at, brush_origin, viewport;
    struct dc *saved;
} dc_t;

extern surface_t gdi_screen;
extern rect_t gdi_screen_rect;                  /* { 0, 0, its size } */
dc_t *gdi_dc(uint32_t h);                       /* ready to be drawn on; NULL and the error */
dc_t *gdi_dc_new(struct window *w, bool whole);
void gdi_dc_free(dc_t *d);
void gdi_paint_begins(dc_t *d, const region_t *update);
void gdi_clip_more(dc_t *d, const rect_t *r);   /* the program's coordinates; until gdi_clip_again() */
void gdi_clip_again(dc_t *d);
void gdi_window_gone(const struct window *w);   /* its DCs draw nothing any more */
/* On a DC, in the program's coordinates */
void gdi_fill(dc_t *d, const rect_t *r, uint32_t rgb);
void gdi_fill_brush(dc_t *d, const rect_t *r, const brush_t *b, uint32_t rop);
void gdi_copy(dc_t *d, int32_t x, int32_t y, int32_t w, int32_t h, const surface_t *from, int32_t sx, int32_t sy);
/* One-bit glyphs: rows of `pitch` bytes, bit 0 on the left */
void gdi_glyph(dc_t *d, int32_t x, int32_t y, uint32_t w, uint32_t h, const uint8_t *bits, uint32_t pitch, uint32_t rgb);
/* Smooth ones: 4 bits a dot, the low ones on the left, 15: all of it */
void gdi_glyph_smooth(dc_t *d, int32_t x, int32_t y, uint32_t w, uint32_t h, const uint8_t *bits, uint32_t pitch, uint32_t rgb);
brush_t *gdi_brush(uint32_t h);                 /* also COLOR_xxx + 1, and GetSysColorBrush's */
uint32_t gdi_system_color(uint32_t index);      /* 0xRRGGBB */
uint32_t gdi_bitmap_from_dib(const void *dib, uint32_t bytes);  /* a resource's; 0: no */
bitmap_t *gdi_bitmap_copy(const bitmap_t *b);
/* Larger or smaller; what is 1 in the mask is not drawn */
void gdi_screen_move(const region_t *g, int32_t dx, int32_t dy);
void gdi_draw_masked(dc_t *d, int32_t x, int32_t y, int32_t w, int32_t h, const surface_t *from, const surface_t *mask);
void gdi_init(void);
void gdi_end(void);
extern const uint8_t ce_font_8x16[4096];        /* code page 866 */
extern const uint16_t ce_font_small[256][13];   /* also, each ce_font_small_width wide */
extern const uint8_t ce_font_small_width[256];
typedef struct { uint16_t c, width, rows[13]; } ce_small_t;                      /* other characters, in order */
extern const ce_small_t ce_font_small_more[];
extern const uint32_t ce_font_small_more_n;
void gdi_text(dc_t *d, int32_t x, int32_t y, const WCHAR *s, uint32_t n, uint32_t rgb);     /* no background */
int32_t gdi_text_width(dc_t *d, const WCHAR *s, uint32_t n);
int32_t gdi_text_height(dc_t *d);

/* ---- fonts.c ---- */

static inline int32_t gdi_round(float v) { return v < 0 ? -(int32_t)(0.5f - v) : (int32_t)(v + 0.5f); }

typedef struct face face_t;
enum { FONT_SMALL = 1, FONT_LARGE };            /* the bitmaps: 13 lines, 16 lines all 8 wide */
typedef struct { face_t *face; int16_t ppem, width, angle; bool bold, lean; uint8_t bits; } font_key_t;     /* bold, lean: made so here */
/* A font at a size. `face` may be a file's, which fonts.c closes and opens as it needs to: this is
 * good until the next font_real() or font_find() */
typedef struct {
    font_key_t k;
    face_t *face;                               /* NULL: only bitmaps, no memory for more */
    uint32_t stamp, used, link, link_stamp, n;
    int32_t height, ascent, internal, external, average, most, bold, line, below;       /* line, below: of the underline */
    bool stretched, no_hint, no_widths;         /* stretched: or turned; without hints */
    float along, across, wide, m[4];            /* the cosine and the sine of lfEscapement; dots per unit across */
    tthint *hint;
    uint8_t *widths;
} font_real_t;
typedef struct { uint32_t key; uint16_t glyph, next; int16_t x, top; uint16_t w, h, pitch; uint8_t bits[]; } font_glyph_t;     /* from the origin, on the baseline; up is > 0 */
typedef struct { const WCHAR *family, *full, *style; int32_t weight; bool italic, fixed, symbol; uint8_t klass; } font_about_t;

void fonts_init(void);
font_real_t *font_real(font_t *f);              /* never NULL */
font_real_t *font_find(font_real_t *r, uint32_t c, uint32_t *glyph);    /* a character: perhaps in another font */
font_real_t *font_outlines(font_real_t *r);     /* itself, or what is behind the bitmaps; NULL */
int32_t font_metrics(const font_real_t *r, ttmetrics *m);       /* the units in an em */
int32_t font_advance(font_real_t *r, uint32_t glyph);
bool font_is_smooth(const font_real_t *r, const logfont_t *l);
const font_glyph_t *font_glyph(font_real_t *r, uint32_t glyph, bool smooth);    /* until the next one; NULL */
const WCHAR *font_family(const font_real_t *r);
const face_t *font_next(const face_t *f);       /* all there are; NULL: from the first */
void font_about(const face_t *f, font_about_t *a);
int32_t font_data(font_real_t *r, uint32_t tag, uint32_t from, void *to, uint32_t n);

void resources_end(void);
/* An icon out of a file that is a program or a DLL: the index-th one, < 0: the one with that number; want: how large.
 * count: how many there are. 0: there is none */
uint32_t resource_file_icon(const char *path, int32_t index, int32_t want, uint32_t *count);
void shell_icons_end(void);                     /* shell.c */
const void *resource_load(uint32_t module, uint32_t name, uint32_t type, uint32_t *size);  /* NULL and the error */

/* ---- window.c ---- */

typedef struct wclass {
    struct wclass *next;
    WCHAR *name;
    uint32_t atom, style, proc, class_extra, extra, instance, icon, cursor, background, windows;
    uint32_t bytes[];                           /* class_extra of them */
} wclass_t;

typedef struct { int32_t min, max, page, pos, track; bool off, dragged; } bar_t;         /* a scroll bar */
typedef struct window {
    uint32_t h;
    struct window *parent, *child, *next, *owner;       /* children: the top one first */
    wclass_t *cls;
    rect_t rc, client;                          /* on the screen */
    uint32_t style, ex, id, user, instance, proc;
    uint32_t thread;                            /* the handle of the one that made it; 0: the desktop */
    WCHAR *text;
    region_t update;                            /* on the screen: to be painted */
    bool erase, frame, dying, dialog;           /* its background, its frame; DestroyWindow has begun; made by dialog.c */
    uint8_t hollow;                             /* a group box: only its edge is there, at the top so many lines */
    dc_t *own;                                  /* CS_OWNDC */
    bar_t *bars;                                /* scroll.c: two, or NULL */
    uint32_t menu;                              /* SetAssociatedMenu's */
    struct prop *props;                         /* SetProp's */
    uint32_t extra[];
} window_t;

enum { WS_POPUP = (int)0x80000000, WS_CHILD = 0x40000000, WS_VISIBLE = 0x10000000, WS_DISABLED = 0x8000000, WS_CLIPSIBLINGS = 0x4000000,
       WS_CLIPCHILDREN = 0x2000000, WS_CAPTION = 0xc00000, WS_BORDER = 0x800000, WS_DLGFRAME = 0x400000, WS_VSCROLL = 0x200000,
       WS_HSCROLL = 0x100000, WS_SYSMENU = 0x80000, WS_THICKFRAME = 0x40000, WS_EX_DLGMODALFRAME = 1, WS_EX_TOPMOST = 8,
       WS_EX_WINDOWEDGE = 0x100, WS_EX_CLIENTEDGE = 0x200, WS_EX_CAPTIONOKBTN = (int)0x80000000 };
enum { CS_VREDRAW = 1, CS_HREDRAW = 2, CS_DBLCLKS = 8, CS_OWNDC = 0x20 };
enum { HTTRANSPARENT = -1, HTNOWHERE = 0, HTCLIENT, HTCAPTION, HTHSCROLL = 6, HTVSCROLL, HTBORDER = 18, HTCLOSE = 20, HTOK = 22 };

extern window_t *desktop, *active, *focus, *capture;
extern uint32_t layout;                         /* counts the changes of what is visible where */
window_t *window_of(uint32_t h);                /* NULL and the error */
bool window_shown(const window_t *w);           /* and all above it */
void window_visible(const window_t *w, bool whole, region_t *g);
window_t *window_at(int32_t x, int32_t y);      /* the deepest one; NULL: the desktop alone */
bool window_inside(const window_t *w, const window_t *top);     /* it is top or below it */
window_t *window_root(window_t *w);             /* the one on the desktop */
bool window_needs_paint(uint32_t thread);
window_t *window_to_paint(uint32_t thread);     /* the next one; draws frames first: that calls the program */
void window_activate(uint32_t h, uint32_t how); /* WM_ACTIVATE's: 1, 2 by the mouse */
void windows_thread_ends(uint32_t thread);
rect_t window_frame_rect(const window_t *w);    /* its client area with the scroll bars */

/* ---- scroll.c ---- */

enum { SCROLL_SIZE = 13 };                      /* how thick a bar is */
void scroll_draw(const window_t *w, dc_t *d);   /* the frame's bars */
void scroll_track(uint32_t h, uint32_t which, int32_t x, int32_t y);    /* pressed there, on the screen; until the button is up */

/* ---- dialog.c ---- */

void dialog_focus(window_t *w);                 /* it has just got the focus */

/* ---- caret.c ---- */

/* The caret goes away while something changes on the screen; pairs, they may be one in the other */
void caret_off(void);
void caret_on(void);
bool caret_in(const window_t *w);
uint32_t caret_blink(void);                     /* the ms until it is due again; ~0: there is none */
void caret_window_gone(uint32_t h);
void caret_end(void);
void clipboard_end(void);

/* ---- menu.c ---- */

void menus_end(void);

/* ---- message.c ---- */

enum { WM_CREATE = 1, WM_DESTROY, WM_MOVE, WM_SIZE = 5, WM_ACTIVATE, WM_SETFOCUS, WM_KILLFOCUS, WM_ENABLE = 0xa, WM_SETTEXT = 0xc,
       WM_GETTEXT, WM_GETTEXTLENGTH, WM_PAINT, WM_CLOSE, WM_QUIT = 0x12, WM_ERASEBKGND = 0x14, WM_SHOWWINDOW = 0x18, WM_SETCURSOR = 0x20,
       WM_MOUSEACTIVATE = 0x21, WM_WINDOWPOSCHANGED = 0x47, WM_STYLECHANGED = 0x7d, WM_NCDESTROY = 0x82, WM_NCCALCSIZE, WM_NCHITTEST, WM_NCPAINT,
       WM_NCLBUTTONDOWN = 0xa1, WM_NCLBUTTONUP, WM_KEYDOWN = 0x100, WM_KEYUP, WM_CHAR, WM_DEADCHAR, WM_SYSKEYDOWN, WM_SYSKEYUP, WM_SYSCHAR,
       WM_COMMAND = 0x111, WM_TIMER = 0x113, WM_CTLCOLORDLG = 0x136, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK,
       WM_RBUTTONDOWN, WM_RBUTTONUP, WM_RBUTTONDBLCLK, WM_MBUTTONDOWN, WM_MBUTTONUP, WM_MBUTTONDBLCLK, WM_MOUSEWHEEL };

typedef struct { uint32_t hwnd, message, wparam, lparam, time; point_t pt; } msg_t;     /* a MSG */
/* These call the program: what points to a window has to be looked up again from its handle. */
uint32_t gwe_send(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
bool gwe_post(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
void message_window_gone(uint32_t h);           /* its timers and messages */
void message_wake(uint32_t thread);             /* there is something to paint */
void messages_thread_ends(uint32_t thread);
void messages_init(void);
void messages_end(void);
extern volatile point_t gwe_mouse;              /* on the screen; an interrupt moves it */
void gwe_cursor(uint32_t shape);                /* 0: none */
void gwe_painter(uint32_t h);                   /* the window that draws on the screen itself; 0: none does */
bool gwe_key_down(uint32_t vk);                 /* when the last message was taken */
static inline uint32_t two_words(int32_t lo, int32_t hi) { return (uint32_t)(uint16_t)lo | (uint32_t)hi << 16; }

/* ---- the screen's and the input's side: the platform ---- */

/* 16 bits a pixel, 5-6-5. scratch: 3 KB of fast memory for drawing. false: there is none. */
typedef struct { uint16_t *pixels; int32_t w, h, stride; uint32_t *scratch; } plat_screen_t;
enum { PLAT_SCRATCH = 3072 };
bool plat_screen(plat_screen_t *s);
void plat_screen_end(void);
void plat_screen_size(int32_t *w, int32_t *h);  /* which it would have */
/* The pointer: 0 none, 1 an arrow, 2 a wait sign; where its tip is */
void plat_cursor(uint32_t shape, int32_t x, int32_t y);
/* Looks for new keys and mouse movements, if no interrupt does it. */
void plat_input_poll(void);
extern const uint32_t plat_input_wait;          /* ms after which that is due again; ~0: never */
/* What was found goes here, also from an interrupt. vk: CE's virtual key. */
void ce_input_key(uint32_t vk, bool down);
void ce_input_mouse(int32_t dx, int32_t dy, int32_t wheel, uint32_t buttons);   /* 1 left, 2 right, 4 middle */
void ce_input_mouse_at(int32_t x, int32_t y, uint32_t buttons);
extern volatile bool ce_input_waits;            /* something is new: SysTick wakes who waits for messages */

#endif
