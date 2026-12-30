/*
 * pico-pxa: tree views, SysTreeView32. An item's handle is its address.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { TVS_HASBUTTONS = 1, TVS_HASLINES = 2, TVS_LINESATROOT = 4, TVS_EDITLABELS = 8, TVS_DISABLEDRAGDROP = 0x10, TVS_SHOWSELALWAYS = 0x20, TVS_CHECKBOXES = 0x100, TVS_SINGLEEXPAND = 0x400,
       TVS_FULLROW = 0x1000, TVS_NOSCROLL = 0x2000, TVS_NOHSCROLL = 0x8000 };
enum { TEXT = 1, IMAGE = 2, PARAM = 4, STATE = 8, HANDLE = 0x10, IMAGE2 = 0x20, CHILDREN = 0x40, KEEP = 0x1000 };              /* TVIF_xxx */
enum { SELECTED = 2, CUT = 4, DROP = 8, BOLD = 0x10, OPEN = 0x20, ONCE = 0x40, CHECK = 0xf000 };       /* TVIS_xxx */
enum { ON_ICON = 2, ON_LABEL = 4, ON_INDENT = 8, ON_BUTTON = 0x10, ON_RIGHT = 0x20, ON_STATE = 0x40 }; /* TVHT_xxx */
enum { ROOT, NEXT, PREVIOUS, PARENT, CHILD, FIRSTVISIBLE, NEXTVISIBLE, PREVIOUSVISIBLE, DROPHILITE, CARET, LASTVISIBLE };      /* TVGN_xxx */
enum { TVN_SELCHANGING = -450, TVN_SELCHANGED = -451, TVN_GETDISPINFO = -452, TVN_SETDISPINFO = -453, TVN_ITEMEXPANDING = -454, TVN_ITEMEXPANDED = -455, TVN_BEGINDRAG = -456, TVN_BEGINRDRAG = -457,
       TVN_DELETEITEM = -458, TVN_BEGINLABELEDIT = -459, TVN_ENDLABELEDIT = -460, TVN_KEYDOWN = -412 };
enum { TVM_DELETEITEM = 0x1101, TVM_EXPAND, TVM_GETITEMRECT = 0x1104, TVM_GETCOUNT, TVM_GETINDENT, TVM_SETINDENT, TVM_GETIMAGELIST, TVM_SETIMAGELIST, TVM_GETNEXTITEM, TVM_SELECTITEM,
       TVM_GETEDITCONTROL = 0x110f, TVM_GETVISIBLECOUNT, TVM_HITTEST, TVM_SORTCHILDREN = 0x1113, TVM_ENSUREVISIBLE, TVM_SORTCHILDRENCB, TVM_ENDEDITLABELNOW, TVM_SETITEMHEIGHT = 0x111b,
       TVM_GETITEMHEIGHT, TVM_SETBKCOLOR, TVM_SETTEXTCOLOR, TVM_GETBKCOLOR, TVM_GETTEXTCOLOR, TVM_GETITEMSTATE = 0x1127, TVM_SETLINECOLOR, TVM_GETLINECOLOR, TVM_INSERTITEM = 0x1132,
       TVM_GETITEM = 0x113e, TVM_SETITEM, TVM_GETISEARCHSTRING, TVM_EDITLABEL };
#define ASK ((WCHAR *)~(uintptr_t)0)            /* LPSTR_TEXTCALLBACK */
enum { TVI_ROOT = 0xffff0000u, TVI_FIRST, TVI_LAST, TVI_SORT, TIMER_EDIT = 1, WAIT_EDIT = 500, WAIT_FIND = 1500, LETTERS = 260, BUTTON = 9 };

typedef struct node { struct node *up, *down, *next, *prev; WCHAR *text; u32 mark, state, param; int32_t image, image2, children; } node_t;   /* mark: that it is one */
typedef struct {
    node_t top, *sel, *drop, *first;            /* first: the one at the upper edge */
    u32 n, font, images[2], edit, back, text, lines, find_at, find_n;
    int32_t line, indent, left, wide;           /* wide: of all that is open */
    node_t *edited, *pressed;
    int32_t px, py;
    bool quiet, busy, slow, high;               /* high: the program has set the height */
    WCHAR find[32];
} tree_t;
typedef struct { u32 mask, item, state, state_mask, text; int32_t cap, image, image2, children; u32 param; } tvitem_t;         /* a TVITEM */
typedef struct { nmhdr_t n; u32 action; tvitem_t was, now; point_t at; } nmtree_t;              /* a NMTREEVIEW */
typedef struct { nmhdr_t n; tvitem_t i; } dispinfo_t;

enum { MARK = 0x54564954 };
static tree_t *data(u32 h) { return control_data(h); }
static node_t *node_of(u32 p) { node_t *n = p && p < TVI_ROOT ? G(node_t, p) : NULL; return n && !(P(n) & 7) && n->mark == MARK ? n : NULL; }
static u32 style(u32 h) { return window_of(h)->style; }

/* ---- the order in which they stand ---- */

static bool is_open(const tree_t *t, const node_t *n) { return n == &t->top || n->state & OPEN; }
static node_t *below(const tree_t *t, node_t *n) {              /* the next line; NULL: none */
    if (n->down && is_open(t, n)) return n->down;
    for (; n && n != &t->top; n = n->up) if (n->next) return n->next;
    return NULL;
}
static node_t *above(const tree_t *t, node_t *n) {
    if (!n->prev) return n->up == &t->top ? NULL : n->up;
    n = n->prev;
    while (n->down && is_open(t, n)) { n = n->down; while (n->next) n = n->next; }
    return n;
}
static bool shown(const tree_t *t, const node_t *n) { for (n = n->up; n; n = n->up) if (!is_open(t, n)) return false; return true; }
static bool inside(const node_t *n, const node_t *of) { while (n && n != of) n = n->up; return n; }
static int32_t level(const tree_t *t, const node_t *n) { int32_t k = 0; for (n = n->up; n && n != &t->top; n = n->up) k++; return k; }
static int32_t lines_to(const tree_t *t, const node_t *n) { int32_t k = 0; for (node_t *i = t->top.down; i && i != n; i = below(t, i)) k++; return k; }
static int32_t page(u32 h) { int32_t n = control_rect(window_of(h)).b / data(h)->line; return n < 1 ? 1 : n; }
/* Its line's upper edge; INT32_MAX: it is not to be seen */
static int32_t line_at(u32 h, const node_t *n) {
    const tree_t *t = data(h);
    int32_t y = 0, end = control_rect(window_of(h)).b;
    for (node_t *i = t->first; i && y < end; i = below(t, i), y += t->line) if (i == n) return y;
    return INT32_MAX;
}

/* ---- what one has ---- */

static bool set_text(node_t *n, u32 s) {
    WCHAR *p = !s ? NULL : s == ~0u ? ASK : control_copied(G(const WCHAR, s));
    if (s && !p) return false;
    if (n->text && n->text != ASK) plat_free(n->text);
    n->text = p;
    return true;
}
static u32 tell(u32 h, int32_t code, u32 action, node_t *was, node_t *now) {
    const tree_t *t = data(h);
    nmtree_t m = { .action = action, .at = { t->px, t->py } };
    if (was && was != &t->top) m.was = (tvitem_t){ .mask = HANDLE | STATE | PARAM, .item = P(was), .state = was->state, .state_mask = ~0u, .param = was->param, .image = was->image, .image2 = was->image2, .children = was->children };
    if (now && now != &t->top) m.now = (tvitem_t){ .mask = HANDLE | STATE | PARAM, .item = P(now), .state = now->state, .state_mask = ~0u, .param = now->param, .image = now->image, .image2 = now->image2, .children = now->children };
    return control_tell(h, code, &m.n);
}
/* false: it is gone, or the tree */
static bool look(u32 h, node_t *n, u32 mask, tvitem_t *q, WCHAR *buf) {
    u32 ask = (n->text == ASK ? mask & TEXT : 0) | (n->image == -1 ? mask & IMAGE : 0) | (n->image2 == -1 ? mask & IMAGE2 : 0) | (n->children == -1 ? mask & CHILDREN : 0);
    *q = (tvitem_t){ mask, P(n), n->state, ~0u, n->text && n->text != ASK ? P(n->text) : P(u""), LETTERS, n->image, n->image2, n->children, n->param };
    if (!ask) return true;
    dispinfo_t d = { .i = { ask, P(n), n->state, ~0u, P(buf), LETTERS, 0, 0, 0, n->param } };
    buf[0] = 0;
    control_tell(h, TVN_GETDISPINFO, &d.n);
    if (!data(h) || n->mark != MARK) return false;
    if (ask & TEXT) q->text = d.i.text ? P(G(void, d.i.text)) : P(u"");
    if (ask & IMAGE) q->image = d.i.image;
    if (ask & IMAGE2) q->image2 = d.i.image2;
    if (ask & CHILDREN) q->children = d.i.children;
    if (d.i.mask & KEEP) {
        if (ask & TEXT && set_text(n, q->text)) q->text = P(n->text);
        if (ask & IMAGE) n->image = q->image;
        if (ask & IMAGE2) n->image2 = q->image2;
        if (ask & CHILDREN) n->children = q->children;
    }
    return true;
}
typedef struct { rect_t all, button, state, icon, label; } parts_t;
static u32 font_for(u32 h, const node_t *n) {   /* 0: as it is; else a bold one, to be deleted */
    logfont_t f;
    if (!(n->state & BOLD) || !ce_GetObjectW(data(h)->font ? data(h)->font : ce_GetStockObject(13), sizeof f, P(&f))) return 0;             /* SYSTEM_FONT */
    f.weight = 700;
    return ce_CreateFontIndirectW(P(&f));
}
static parts_t parts_of(u32 h, u32 hdc, const node_t *n, int32_t y, const WCHAR *s) {
    const tree_t *t = data(h);
    const u32 st = style(h);
    parts_t p;
    int32_t iw = 0, ih = 0, x = -t->left + 1, mid = y + t->line / 2, k = level(t, n);
    p.all = (rect_t){ 0, y, control_rect(window_of(h)).r, y + t->line };
    if (st & TVS_LINESATROOT && st & (TVS_HASLINES | TVS_HASBUTTONS)) k++;
    x += k * t->indent;
    p.button = (rect_t){ x - t->indent / 2 - BUTTON / 2, mid - BUTTON / 2, x - t->indent / 2 + BUTTON / 2 + 1, mid + BUTTON / 2 + 1 };
    if (!k) p.button.r = p.button.l;
    p.state = (rect_t){ x, y, x, y + t->line };
    if (n->state & CHECK || st & TVS_CHECKBOXES) { int32_t w; p.state.r += images_size(t->images[1], &w, &ih) ? w : 15; }
    x = p.state.r;
    p.icon = (rect_t){ x, y, x, y };
    if (images_size(t->images[0], &iw, &ih)) { p.icon = (rect_t){ x, mid - ih / 2, x + iw, mid - ih / 2 + ih }; x += iw + 2; }
    p.label = (rect_t){ x, y, x + gdi_text_width(gdi_dc(hdc), s, ce_wide_length(s)) + 5, y + t->line };
    return p;
}
static u32 dc_of(u32 h, u32 bold) { u32 hdc = ce_GetDC(h); if (bold || data(h)->font) ce_SelectObject(hdc, bold ? bold : data(h)->font); return hdc; }
static bool parts(u32 h, node_t *n, int32_t y, parts_t *p) {
    WCHAR buf[LETTERS];
    tvitem_t q;
    if (!look(h, n, TEXT, &q, buf)) return false;
    u32 bold = font_for(h, n), hdc = dc_of(h, bold);
    *p = parts_of(h, hdc, n, y, G(const WCHAR, q.text));
    ce_ReleaseDC(h, hdc);
    if (bold) ce_DeleteObject(bold);
    return true;
}
static node_t *hit(u32 h, int32_t x, int32_t y, u32 *flags) {
    const tree_t *t = data(h);
    rect_t all = control_rect(window_of(h));
    parts_t p;
    *flags = (y < 0 ? 0x100 : y >= all.b ? 0x200 : 0) | (x < 0 ? 0x800 : x >= all.r ? 0x400 : 0);
    if (*flags) return NULL;
    *flags = 1;
    node_t *n = t->first;
    int32_t top = 0;
    for (; n && y >= top + t->line; top += t->line) n = below(t, n);
    if (!n || !parts(h, n, top, &p)) return NULL;
    const bool button = style(h) & TVS_HASBUTTONS && (n->down || n->children);
    *flags = button && x >= p.button.l - 3 && x < p.button.r + 3 ? ON_BUTTON : x < p.state.l ? ON_INDENT : x < p.state.r ? ON_STATE : x < p.icon.r ? ON_ICON : x < p.label.r ? ON_LABEL : ON_RIGHT;
    return n;
}

/* ---- what is to be seen ---- */

static void redraw(u32 h, const node_t *n) {
    const tree_t *t = data(h);
    int32_t y = t && n && !t->quiet ? line_at(h, n) : INT32_MAX;
    if (y != INT32_MAX) ce_InvalidateRect(h, P(&((rect_t){ 0, y, control_rect(window_of(h)).r, y + t->line })), 0);
}
static void redraw_all(u32 h) { const tree_t *t = data(h); if (t && !t->quiet) ce_InvalidateRect(h, 0, 0); }
static void bars(u32 h) {
    tree_t *t = data(h);
    if (!t || t->busy || t->quiet) return;
    t->busy = true;
    for (u32 pass = 0; pass < 2 && t; pass++, t = data(h)) {
        int32_t n = lines_to(t, NULL), at = t->first ? lines_to(t, t->first) : 0, p = page(h), cw = control_rect(window_of(h)).r;
        if (at > n - p) at = n - p;
        if (at < 0) at = 0;
        node_t *f = t->top.down;
        for (int32_t k = at; k-- && f; ) f = below(t, f);
        if (f != t->first) { t->first = f; redraw_all(h); }
        if (t->left > t->wide - cw && t->left) { t->left = t->wide > cw ? t->wide - cw : 0; redraw_all(h); }
        if (style(h) & TVS_NOSCROLL) break;
        scroll_info(h, SB_VERT, SIF_RANGE | SIF_PAGE | SIF_POS, n - 1, p, at);
        if ((t = data(h)) && !(style(h) & TVS_NOHSCROLL)) scroll_info(h, SB_HORZ, SIF_RANGE | SIF_PAGE | SIF_POS, t->wide - 1, cw, t->left);
    }
    if (t) t->busy = false;
}
/* How wide all that is open is; the program is not asked for names here */
static void measure_all(u32 h) {
    tree_t *t = data(h);
    if (t->quiet) return;
    u32 hdc = dc_of(h, 0);
    int32_t most = 0, seen = 0;
    for (node_t *n = t->top.down; n && seen < 4000; n = below(t, n), seen++) {
        parts_t p = parts_of(h, hdc, n, 0, n->text && n->text != ASK ? n->text : u"");
        if (p.label.r + t->left > most) most = p.label.r + t->left;
    }
    ce_ReleaseDC(h, hdc);
    t->wide = most;
}
static void changed(u32 h) { if (data(h)) { measure_all(h); redraw_all(h); bars(h); } }
static void scroll_to(u32 h, int32_t line, int32_t left) {
    tree_t *t = data(h);
    int32_t n = lines_to(t, NULL), p = page(h), was = t->first ? lines_to(t, t->first) : 0, was_left = t->left, cw = control_rect(window_of(h)).r;
    if (line > n - p) line = n - p;
    if (line < 0) line = 0;
    if (left > t->wide - cw) left = t->wide - cw;
    if (left < 0) left = 0;
    if (line == was && left == was_left) return;
    node_t *f = t->top.down;
    for (int32_t k = line; k-- && f; ) f = below(t, f);
    if (!t->quiet) ce_UpdateWindow(h);
    if (!(t = data(h)) || (f && f->mark != MARK)) return;
    t->first = f;
    t->left = left;
    if (t->quiet) return;
    if (line != was && left != was_left) redraw_all(h); else ce_ScrollWindowEx(h, was_left - left, (was - line) * t->line, 0, 0, 0, 0, 2);        /* SW_INVALIDATE */
    bars(h);
    if (data(h)) ce_UpdateWindow(h);
}
static bool expand(u32 h, node_t *n, u32 how);
static void into_view(u32 h, node_t *n) {
    for (node_t *u = n->up; u && data(h) && u != &data(h)->top; u = u->up) if (!(u->state & OPEN)) { expand(h, u, 2); if (!data(h) || n->mark != MARK) return; }
    tree_t *t = data(h);
    if (!t) return;
    int32_t at = lines_to(t, n), top = t->first ? lines_to(t, t->first) : 0, p = page(h);
    if (at < top) scroll_to(h, at, t->left); else if (at >= top + p) scroll_to(h, at - p + 1, t->left);
}

/* ---- painting ---- */

static void dots(dc_t *d, int32_t x, int32_t y, int32_t x2, int32_t y2, u32 rgb) {              /* every second one, down or across */
    if (x == x2) for (y += (x + y) & 1; y < y2; y += 2) gdi_fill(d, &(rect_t){ x, y, x + 1, y + 1 }, rgb);
    else for (x += (x + y) & 1; x < x2; x += 2) gdi_fill(d, &(rect_t){ x, y, x + 1, y + 1 }, rgb);
}
static void draw_lines(u32 h, dc_t *d, const node_t *n, const parts_t *p, bool children) {
    const tree_t *t = data(h);
    const u32 st = style(h), rgb = t->lines == CLR_DEFAULT ? 0x808080 : gdi_rgb(t->lines);
    const int32_t x = (p->button.l + p->button.r) / 2, y = (p->button.t + p->button.b) / 2;
    if (p->button.l == p->button.r) return;     /* the first level, with nothing before it */
    const bool top = n->up == &t->top;
    if (st & TVS_HASLINES) {
        if (n->prev || !top) dots(d, x, p->all.t, x, y, rgb);
        if (n->next) dots(d, x, y, x, p->all.b, rgb);
        dots(d, x, y, p->state.l, y, rgb);
        int32_t at = x - t->indent;
        for (const node_t *u = n->up; u != &t->top && (u->up != &t->top || st & TVS_LINESATROOT); u = u->up, at -= t->indent) if (u->next) dots(d, at, p->all.t, at, p->all.b, rgb);
    }
    if (!(st & TVS_HASBUTTONS) || !children) return;
    gdi_fill(d, &p->button, rgb);
    gdi_fill(d, &(rect_t){ p->button.l + 1, p->button.t + 1, p->button.r - 1, p->button.b - 1 }, 0xffffff);
    gdi_fill(d, &(rect_t){ x - 2, y, x + 3, y + 1 }, 0);
    if (!(n->state & OPEN)) gdi_fill(d, &(rect_t){ x, y - 2, x + 1, y + 3 }, 0);
}
typedef struct { customdraw_t c; u32 text, back; int32_t level; } look_t;       /* a NMTVCUSTOMDRAW */
static void draw_node(u32 h, u32 hdc, node_t *n, int32_t y, u32 how) {
    WCHAR buf[LETTERS];
    tvitem_t q;
    const tree_t *t = data(h);
    const window_t *w = window_of(h);
    const u32 back = t->back == CLR_DEFAULT ? ce_GetSysColor(COLOR_WINDOW) : t->back;
    const bool strong = focus == w || t->edit, sel = t->drop ? t->drop == n : t->sel == n, lit = (sel && (strong || t->drop || w->style & TVS_SHOWSELALWAYS));
    look_t c = { .c = { .stage = CDDS_ITEMPREPAINT, .hdc = hdc, .rc = { 0, y, control_rect(w).r, y + t->line }, .item = P(n), .state = (sel ? CDIS_SELECTED : 0) | (sel && focus == w ? CDIS_FOCUS : 0), .param = n->param },
                 .text = lit ? ce_GetSysColor(strong || t->drop ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT) : w->style & WS_DISABLED ? ce_GetSysColor(COLOR_GRAYTEXT) : t->text == CLR_DEFAULT ? ce_GetSysColor(COLOR_WINDOWTEXT) : t->text,
                 .back = lit ? ce_GetSysColor(strong || t->drop ? COLOR_HIGHLIGHT : COLOR_BTNFACE) : back, .level = level(t, n) };
    dc_t *d = gdi_dc(hdc);
    if (!d) return;
    const u32 font = d->font ? d->font->h : 0;
    u32 say = how & CDRF_NOTIFYITEMDRAW ? control_tell(h, NM_CUSTOMDRAW, &c.c.n) : 0;
    if (say & CDRF_SKIPDEFAULT || !data(h) || n->mark != MARK || !look(h, n, TEXT | IMAGE | IMAGE2 | CHILDREN, &q, buf)) return;
    t = data(h);
    if (!(d = gdi_dc(hdc))) return;
    u32 bold = say & CDRF_NEWFONT ? 0 : font_for(h, n);
    if (bold) ce_SelectObject(hdc, bold);
    const WCHAR *s = G(const WCHAR, q.text);
    parts_t p = parts_of(h, hdc, n, y, s);
    gdi_fill(d, &p.all, gdi_rgb(w->style & TVS_FULLROW && lit ? c.back : back));
    draw_lines(h, d, n, &p, q.children || n->down);
    int32_t iw, ih;
    if (p.state.r > p.state.l) {
        u32 k = n->state >> 12 & 15;
        if (images_size(t->images[1], &iw, &ih)) { if (k) images_draw(t->images[1], (int32_t)k, hdc, p.state.l, y + (t->line - ih) / 2, ILD_TRANSPARENT); }
        else if (k) control_part(d, &p.state, DFC_BUTTON, k == 2 ? DFCS_CHECKED : 0);
    }
    if (p.icon.r > p.icon.l) images_draw(t->images[0], t->sel == n ? q.image2 : q.image, hdc, p.icon.l, p.icon.t, ILD_TRANSPARENT | (n->state & 0xf00) | (n->state & CUT ? ILD_BLEND50 : 0));
    if (!(t->edit && t->edited == n)) {
        gdi_fill(d, &p.label, gdi_rgb(c.back));
        gdi_text(d, p.label.l + 2, y + (t->line - gdi_text_height(d)) / 2, s, ce_wide_length(s), gdi_rgb(c.text));
        if (sel && focus == w && !t->drop) { ce_SetTextColor(hdc, 0); ce_DrawFocusRect(hdc, P(&p.label)); }
    }
    if (bold || say & CDRF_NEWFONT) ce_SelectObject(hdc, font);
    if (bold) ce_DeleteObject(bold);
    if (say & CDRF_NOTIFYPOSTPAINT) { c.c.stage = CDDS_ITEMPOSTPAINT; control_tell(h, NM_CUSTOMDRAW, &c.c.n); }
    if ((t = data(h)) && p.label.r + t->left > t->wide) data(h)->wide = p.label.r + t->left;
}
static void draw(u32 h, u32 hdc) {
    const tree_t *t = data(h);
    dc_t *d = gdi_dc(hdc);
    if (!t || !d) return;
    rect_t all = control_rect(window_of(h)), part = d->painting ? rect_moved(&d->visible.box, -d->ox, -d->oy) : all;
    look_t c = { .c = { .stage = CDDS_PREPAINT, .hdc = hdc, .rc = all } };
    if (t->font) ce_SelectObject(hdc, t->font);
    u32 how = control_tell(h, NM_CUSTOMDRAW, &c.c.n);
    if (!(t = data(h)) || how & CDRF_SKIPDEFAULT) return;
    int32_t y = 0, was = t->wide;
    for (node_t *n = t->first; n && y < all.b; ) {
        if (y + t->line > part.t && y < part.b) draw_node(h, hdc, n, y, how);
        if (!(t = data(h)) || n->mark != MARK) return;
        y += t->line;
        n = below(t, n);
    }
    if (!(d = gdi_dc(hdc))) return;
    all.t = y;
    if (all.t < all.b) gdi_fill(d, &all, gdi_rgb(t->back == CLR_DEFAULT ? ce_GetSysColor(COLOR_WINDOW) : t->back));
    if (how & CDRF_NOTIFYPOSTPAINT) { c.c.stage = CDDS_POSTPAINT; control_tell(h, NM_CUSTOMDRAW, &c.c.n); }
    if ((t = data(h)) && t->wide != was) bars(h);
}

/* ---- items ---- */

static bool select_node(u32 h, node_t *n, u32 how) {            /* how: TVC_xxx; false: the program does not want it, or the tree is gone */
    tree_t *t = data(h);
    node_t *was = t->sel;
    if (n == was) return true;
    if (tell(h, TVN_SELCHANGING, how, was, n) || !(t = data(h)) || (n && n->mark != MARK)) return false;
    was = t->sel;
    if (was) { was->state &= ~(u32)SELECTED; redraw(h, was); }
    t->sel = n;
    if (n) { n->state |= SELECTED; into_view(h, n); if (!data(h) || n->mark != MARK) return false; redraw(h, n); }
    tell(h, TVN_SELCHANGED, how, was, n);
    if (n && data(h) && n->mark == MARK && style(h) & TVS_SINGLEEXPAND && how) { if (was && was->mark == MARK && was != n->up && !inside(n, was)) expand(h, was, 1); if (data(h) && n->mark == MARK) expand(h, n, 2); }
    return data(h);
}
static bool free_node(u32 h, node_t *n) {       /* and what is below it; the program is told of each. false: the tree is gone */
    while (n->down) if (!free_node(h, n->down)) return false;
    tell(h, TVN_DELETEITEM, 0, n, NULL);
    tree_t *t = data(h);
    if (!t) return false;
    if (n->mark != MARK) return true;
    if (t->first == n) t->first = n->next ? n->next : above(t, n);
    if (n->prev) n->prev->next = n->next; else n->up->down = n->next;
    if (n->next) n->next->prev = n->prev;
    if (t->sel == n) t->sel = NULL;
    if (t->drop == n) t->drop = NULL;
    if (t->pressed == n) t->pressed = NULL;
    if (t->edited == n) t->edited = NULL;
    t->n--;
    n->mark = 0;
    set_text(n, 0);
    plat_free(n);
    return true;
}
static u32 delete(u32 h, u32 which) {
    tree_t *t = data(h);
    node_t *n = node_of(which);
    if (!which || which == TVI_ROOT) { while (t->top.down) if (!free_node(h, t->top.down)) return 1; changed(h); return 1; }
    if (!n) return 0;
    if (t->sel && inside(t->sel, n)) {          /* another one is chosen first */
        node_t *to = n->next ? n->next : n->prev ? n->prev : n->up == &t->top ? NULL : n->up;
        select_node(h, to, 0);
        if (!data(h) || n->mark != MARK) return 1;
    }
    if (free_node(h, n)) changed(h);
    return 1;
}
static bool expand(u32 h, node_t *n, u32 how) { /* TVE_xxx: 1 closes, 2 opens, 3 the other way; 0x8000: and forgets what is in it */
    tree_t *t = data(h);
    const bool was = n->state & OPEN, on = (how & 3) == 3 ? !was : (how & 3) == 2;
    if (!on && how & 0x8000 && n->down) {
        while (n->down) if (!free_node(h, n->down)) return false;
        n->state &= ~(u32)(OPEN | ONCE);
        changed(h);
        return true;
    }
    if (on == was || (!n->down && !n->children)) return false;
    const bool say = !(n->state & ONCE) || how & 0x10000;       /* the program's own TVM_EXPAND says it only once */
    if (say && (tell(h, TVN_ITEMEXPANDING, on ? 2 : 1, NULL, n) || !data(h) || n->mark != MARK)) return false;
    t = data(h);
    if (on && !n->down) return false;
    if (!on && t->sel && t->sel != n && inside(t->sel, n)) { select_node(h, n, 0); if (!data(h) || n->mark != MARK) return false; }
    if (!on && data(h)->first && data(h)->first != n && inside(data(h)->first, n)) data(h)->first = n;
    n->state = on ? n->state | OPEN | ONCE : n->state & ~(u32)OPEN;
    changed(h);
    if (say && data(h) && n->mark == MARK) tell(h, TVN_ITEMEXPANDED, on ? 2 : 1, NULL, n);
    if (on && how & 0x10000 && (t = data(h)) && n->mark == MARK) {              /* what is in it comes into view */
        int32_t k = 0;
        for (node_t *c = n->down; c; c = c->next) k++;
        int32_t at = lines_to(t, n), top = t->first ? lines_to(t, t->first) : 0, p = page(h);
        if (at + k >= top + p) scroll_to(h, at + k - p + 1 > at ? at : at + k - p + 1, t->left);
    }
    return data(h);
}
static u32 insert(u32 h, u32 parent, u32 after, const tvitem_t *q) {
    tree_t *t = data(h);
    node_t *up = !parent || parent == TVI_ROOT ? &t->top : node_of(parent), *prev = NULL;
    if (!up) return 0;
    node_t *n = plat_alloc(sizeof *n, 8);
    if (!n) return 0;
    *n = (node_t){ .up = up, .mark = MARK, .state = q->mask & STATE ? q->state & q->state_mask & ~(u32)SELECTED : 0, .param = q->mask & PARAM ? q->param : 0,
                   .image = q->mask & IMAGE ? q->image : 0, .image2 = q->mask & IMAGE2 ? q->image2 : 0, .children = q->mask & CHILDREN ? q->children : 0 };
    if (style(h) & TVS_CHECKBOXES && !(n->state & CHECK)) n->state |= 0x1000;
    if (q->mask & TEXT) set_text(n, q->text);
    if (after == TVI_SORT) for (node_t *c = up->down; c && ce_wide_compare(c->text && c->text != ASK ? c->text : u"", n->text && n->text != ASK ? n->text : u"", ~0u) <= 0; c = c->next) prev = c;
    else if (after == TVI_FIRST) prev = NULL;
    else if ((prev = node_of(after)) && prev->up != up) prev = NULL;
    else if (!prev) for (prev = up->down; prev && prev->next; ) prev = prev->next;
    n->prev = prev;
    n->next = prev ? prev->next : up->down;
    if (n->next) n->next->prev = n;
    if (prev) prev->next = n; else up->down = n;
    if (!t->first || (t->first == n->next && !lines_to(t, n))) t->first = t->top.down;
    t->n++;
    if (t->quiet) return P(n);
    if (shown(t, n)) {                          /* only what is seen of it is new */
        u32 hdc = dc_of(h, 0);
        parts_t p = parts_of(h, hdc, n, 0, n->text && n->text != ASK ? n->text : u"");
        ce_ReleaseDC(h, hdc);
        if (p.label.r + t->left > t->wide) t->wide = p.label.r + t->left;
        redraw_all(h);
        bars(h);
    } else redraw(h, up);
    return P(n);
}
static u32 set_item(u32 h, const tvitem_t *q) {
    node_t *n = node_of(q->item);
    if (!n) return 0;
    if (q->mask & TEXT && !set_text(n, q->text)) return 0;
    if (q->mask & IMAGE) n->image = q->image;
    if (q->mask & IMAGE2) n->image2 = q->image2;
    if (q->mask & PARAM) n->param = q->param;
    if (q->mask & CHILDREN) n->children = q->children;
    if (q->mask & STATE) n->state = (n->state & ~q->state_mask) | (q->state & q->state_mask);
    redraw(h, n);
    return 1;
}
static u32 get_item(u32 h, u32 to) {
    tvitem_t *q = G(tvitem_t, to), got;
    WCHAR buf[LETTERS];
    node_t *n = node_of(q->item);
    if (!n || !look(h, n, q->mask, &got, buf)) return 0;
    if (q->mask & TEXT && q->text && q->cap > 0) {
        const WCHAR *s = G(const WCHAR, got.text);
        u32 k = ce_wide_length(s);
        if (k > (u32)q->cap - 1) k = (u32)q->cap - 1;
        memmove(G(WCHAR, q->text), s, k * 2);
        G(WCHAR, q->text)[k] = 0;
    }
    q->state = got.state;
    q->param = got.param;
    if (q->mask & IMAGE) q->image = got.image;
    if (q->mask & IMAGE2) q->image2 = got.image2;
    if (q->mask & CHILDREN) q->children = got.children > 0 || n->down;
    return 1;
}
/* By merging halves; fn 0: by the names */
static int32_t order(const node_t *a, const node_t *b, u32 fn, u32 arg) {
    return fn ? (int32_t)xlat_call(a->param, b->param, arg, 0, fn) : ce_wide_compare(a->text && a->text != ASK ? a->text : u"", b->text && b->text != ASK ? b->text : u"", ~0u);
}
static node_t *sorted(node_t *a, u32 fn, u32 arg) {
    node_t *half = a, head, *end = &head;
    if (!a || !a->next) return a;
    for (node_t *e = a->next; e && e->next; e = e->next->next) half = half->next;
    node_t *b = half->next;
    half->next = NULL;
    a = sorted(a, fn, arg);
    b = sorted(b, fn, arg);
    while (a && b) { node_t **from = order(a, b, fn, arg) <= 0 ? &a : &b; end = end->next = *from; *from = end->next; }
    end->next = a ? a : b;
    return head.next;
}
static u32 sort(u32 h, u32 parent, u32 fn, u32 arg) {
    tree_t *t = data(h);
    node_t *up = !parent || parent == TVI_ROOT ? &t->top : node_of(parent), *was = NULL;
    if (!up) return 0;
    int32_t line = t->first ? lines_to(t, t->first) : 0;
    up->down = sorted(up->down, fn, arg);
    for (node_t *c = up->down; c; was = c, c = c->next) c->prev = was;
    if (!(t = data(h))) return 1;
    t->first = t->top.down;
    for (int32_t k = line; k-- && t->first; ) t->first = below(t, t->first);
    redraw_all(h);
    return 1;
}
static node_t *next(u32 h, u32 which, node_t *n) {
    tree_t *t = data(h);
    switch (which) {
    case ROOT: return t->top.down;
    case FIRSTVISIBLE: return t->first;
    case DROPHILITE: return t->drop;
    case CARET: return t->sel;
    case LASTVISIBLE: { node_t *l = t->first; for (node_t *i = l; i; i = below(t, i)) l = i; return l; }
    case CHILD: return n ? n->down : t->top.down;
    default: break;
    }
    if (!n) return NULL;
    switch (which) {
    case NEXT: return n->next;
    case PREVIOUS: return n->prev;
    case PARENT: return n->up == &t->top ? NULL : n->up;
    case NEXTVISIBLE: return below(t, n);
    case PREVIOUSVISIBLE: return above(t, n);
    default: return NULL;
    }
}

/* ---- a name is edited ---- */

static u32 edit(u32 h, node_t *n) {
    tree_t *t = data(h);
    WCHAR buf[LETTERS];
    dispinfo_t d = { 0 };
    parts_t p;
    ce_KillTimer(h, TIMER_EDIT);
    if (!n || !(style(h) & TVS_EDITLABELS)) return 0;
    into_view(h, n);
    if (!data(h) || n->mark != MARK || !look(h, n, TEXT | STATE | PARAM | HANDLE, &d.i, buf) || !parts(h, n, line_at(h, n), &p)) return 0;
    rect_t r = { p.label.l, p.label.t, p.label.r + 24, p.label.b };
    t = data(h);
    t->edited = n;
    u32 e = label_edit(h, &r, G(const WCHAR, d.i.text), t->font);
    if (!(t = data(h)) || !e) return 0;
    t->edit = e;
    if (control_tell(h, TVN_BEGINLABELEDIT, &d.n)) { if (data(h)) data(h)->edit = 0; if (gwe_get(e, OBJ_WINDOW)) ce_DestroyWindow(e); return 0; }
    redraw(h, n);
    return gwe_get(e, OBJ_WINDOW) ? e : 0;
}
static void edited(u32 h, bool good) {
    tree_t *t = data(h);
    const u32 e = t->edit;
    node_t *n = t->edited;
    WCHAR s[LETTERS];
    if (!e) return;
    ce_GetWindowTextW(e, P(s), LETTERS);
    t->edit = 0;
    bool had = focus && focus->h == e;
    if (n) {
        dispinfo_t d = { .i = { TEXT | HANDLE | PARAM, P(n), n->state, ~0u, good ? P(s) : 0, LETTERS, n->image, n->image2, n->children, n->param } };
        u32 r = control_tell(h, TVN_ENDLABELEDIT, &d.n);
        if (data(h) && good && r && n->mark == MARK) { if (n->text == ASK) { d.i.text = P(s); control_tell(h, TVN_SETDISPINFO, &d.n); } else set_text(n, P(s)); }
    }
    if (gwe_get(e, OBJ_WINDOW)) ce_DestroyWindow(e);
    if (!data(h)) return;
    if (had) ce_SetFocus(h);
    changed(h);
}

/* ---- keys and mouse ---- */

static void letter(u32 h, u32 c) {
    tree_t *t = data(h);
    u32 now = plat_ticks();
    if (now - t->find_at > WAIT_FIND) t->find_n = 0;
    if (c < ' ' || (c == ' ' && !t->find_n) || !t->top.down) return;
    t->find_at = now;
    if (t->find_n < 31) t->find[t->find_n++] = (WCHAR)c;
    t->find[t->find_n] = 0;
    node_t *from = t->sel ? t->sel : t->top.down, *n = t->find_n == 1 && t->sel ? below(t, from) : from;
    for (u32 pass = 0; pass < 2; pass++, n = t->top.down) for (; n; n = below(t, n)) if (n->text && n->text != ASK && !ce_wide_compare(n->text, t->find, t->find_n)) { select_node(h, n, 2); return; }
}
static void key(u32 h, u32 vk) {
    struct { nmhdr_t n; u32 vk, flags; } k = { .vk = vk };
    control_tell(h, TVN_KEYDOWN, &k.n);
    tree_t *t = data(h);
    if (!t) return;
    node_t *n = t->sel, *to = NULL;
    int32_t p = page(h) - 1;
    switch (vk) {
    case VK_UP: to = n ? above(t, n) : t->top.down; break;
    case VK_DOWN: to = n ? below(t, n) : t->top.down; break;
    case VK_LEFT: if (n && n->state & OPEN && n->down) { expand(h, n, 1 | 0x10000); return; } to = n && n->up != &t->top ? n->up : NULL; break;
    case VK_RIGHT: if (n && !(n->state & OPEN) && (n->down || n->children)) { expand(h, n, 2 | 0x10000); return; } to = n ? n->down : NULL; break;
    case VK_HOME: to = t->top.down; break;
    case VK_END: to = next(h, LASTVISIBLE, NULL); break;
    case VK_PRIOR: for (to = n; p-- > 0 && to && above(t, to); ) to = above(t, to); break;
    case VK_NEXT: for (to = n; p-- > 0 && to && below(t, to); ) to = below(t, to); break;
    case VK_BACK: to = n && n->up != &t->top ? n->up : NULL; break;
    case VK_SPACE: if (n && style(h) & TVS_CHECKBOXES) { n->state ^= 0x3000; redraw(h, n); } return;
    case VK_RETURN: control_tell(h, NM_RETURN, NULL); return;
    case 0x6b: case 0xbb: if (n) expand(h, n, 2 | 0x10000); return;             /* + and - */
    case 0x6d: case 0xbd: if (n) expand(h, n, 1 | 0x10000); return;
    case 0x71: edit(h, n); return;              /* F2 */
    default: return;
    }
    if (to) select_node(h, to, 2);
}
static void press(u32 h, bool right, int32_t x, int32_t y) {
    u32 flags, ce_SHRecognizeGesture(u32 info);
    tree_t *t = data(h);
    if (t->edit) { edited(h, true); if (!data(h)) return; }
    ce_KillTimer(h, TIMER_EDIT);
    const bool had = focus && focus->h == h;
    if (!had) { ce_SetFocus(h); if (!data(h)) return; }
    node_t *n = hit(h, x, y, &flags);
    if (!(t = data(h))) return;
    t->px = x;
    t->py = y;
    t->pressed = NULL;
    t->slow = false;
    if (n && flags == ON_BUTTON && !right) { expand(h, n, 3 | 0x10000); return; }
    if (n && flags == ON_STATE && style(h) & TVS_CHECKBOXES && !right) {
        if (!control_tell(h, NM_CLICK, NULL) && data(h) && n->mark == MARK) { n->state ^= 0x3000; redraw(h, n); }
        return;
    }
    const bool on = n && (flags & (ON_ICON | ON_LABEL | ON_STATE) || style(h) & TVS_FULLROW);
    t->slow = on && had && t->sel == n && flags == ON_LABEL && !right;
    t->pressed = on ? n : NULL;
    if (shell_bar && !right && on) {            /* a Pocket PC's: held for a moment, it is the right button */
        struct { u32 size, h; point_t at; u32 flags; } g = { 20, h, { x, y }, 2 };
        t->drop = n;                            /* it looks chosen so long */
        redraw_all(h);
        ce_UpdateWindow(h);
        bool held = data(h) && ce_SHRecognizeGesture(P(&g));
        if (!(t = data(h))) return;
        t->drop = NULL;
        redraw_all(h);
        if (held) { t->pressed = NULL; return; }
        if (n->mark != MARK) return;
    }
    ce_SetCapture(h);
    if (data(h) && on && !right && style(h) & TVS_DISABLEDRAGDROP) select_node(h, n, 1);         /* else when the button is up: it may be dragged */
}
static void release(u32 h, bool right) {
    tree_t *t = data(h);
    if (!capture || capture->h != h) return;
    node_t *n = t->pressed;
    t->pressed = NULL;
    ce_ReleaseCapture();
    if (!data(h)) return;
    if (right) {
        if (!control_tell(h, NM_RCLICK, NULL) && data(h)) gwe_send(h, 0x7b, h, two_words(window_of(h)->client.l + t->px, window_of(h)->client.t + t->py));               /* WM_CONTEXTMENU */
        return;
    }
    if (control_tell(h, NM_CLICK, NULL) || !(t = data(h)) || !n || n->mark != MARK) return;
    if (t->sel != n) select_node(h, n, 1);
    else if (t->slow && style(h) & TVS_EDITLABELS) ce_SetTimer(h, TIMER_EDIT, WAIT_EDIT, 0);
}
static void drag(u32 h, int32_t x, int32_t y) {
    tree_t *t = data(h);
    node_t *n = t->pressed;
    if (!n || style(h) & TVS_DISABLEDRAGDROP || (x - t->px) * (x - t->px) + (y - t->py) * (y - t->py) < 25) return;
    t->pressed = NULL;
    ce_ReleaseCapture();
    if (data(h) && n->mark == MARK) tell(h, TVN_BEGINDRAG, 0, NULL, n);
}
static void wheel(u32 h, u32 bar, u32 code) {
    const tree_t *t = data(h);
    int32_t line = t->first ? lines_to(t, t->first) : 0, left = t->left, *pos = bar == SB_VERT ? &line : &left, one = bar == SB_VERT ? 1 : 16;
    scrollinfo_t s = { sizeof s, SIF_ALL, 0, 0, 0, 0, 0 };
    ce_GetScrollInfo(h, bar, P(&s));
    switch (code & 0xffff) {
    case SB_LINEUP: *pos -= one; break;
    case SB_LINEDOWN: *pos += one; break;
    case SB_PAGEUP: *pos -= (int32_t)s.page > 1 ? (int32_t)s.page : 1; break;
    case SB_PAGEDOWN: *pos += (int32_t)s.page > 1 ? (int32_t)s.page : 1; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: *pos = s.track; break;
    case SB_TOP: *pos = 0; break;
    case SB_BOTTOM: *pos = s.max; break;
    default: return;
    }
    scroll_to(h, line, left);
}

/* ---- the window procedure ---- */

static void measure(u32 h) {
    tree_t *t = data(h);
    int32_t iw = 0, ih = 0;
    if (t->high) return;
    u32 hdc = dc_of(h, 0);
    t->line = gdi_text_height(gdi_dc(hdc)) + 3;
    ce_ReleaseDC(h, hdc);
    if (images_size(t->images[0], &iw, &ih) && ih > t->line) t->line = ih;
}
u32 tree_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    tree_t *t = data(h);
    if (!t && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t x = (int16_t)lparam, y = (int16_t)(lparam >> 16);
    node_t *n;
    u32 was;
    switch (message) {
    case WM_CREATE:
        if (!(t = control_new(h, sizeof *t))) return ~0u;
        t->top.mark = MARK;
        t->top.state = OPEN;
        t->back = t->text = t->lines = CLR_DEFAULT;
        t->indent = 19;
        measure(h);
        return 0;
    case WM_DESTROY: t->quiet = true; while (t->top.down) if (!free_node(h, t->top.down)) break; return 0;
    case WM_NCDESTROY: control_free(h); return 0;               /* the lists of images are the program's */
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, draw); return 0;
    case WM_SIZE: if (!t->busy) { redraw_all(h); bars(h); } return 0;
    case WM_STYLECHANGED: control_redraw(h); return 0;
    case WM_SETFONT: t->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; measure(h); changed(h); return 0;
    case WM_GETFONT: return control_font(t->font);
    case WM_SETREDRAW: t->quiet = !wparam; if (wparam) changed(h); return 0;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        if (message == WM_KILLFOCUS) ce_KillTimer(h, TIMER_EDIT);
        if (message == WM_SETFOCUS && !t->sel && t->first) select_node(h, t->first, 0);
        if (!data(h)) return 0;
        redraw(h, t->sel);
        control_tell(h, message == WM_SETFOCUS ? NM_SETFOCUS : NM_KILLFOCUS, NULL);
        return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_KEYDOWN: key(h, wparam); return 0;
    case WM_CHAR: letter(h, wparam); return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: press(h, message == WM_RBUTTONDOWN, x, y); return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: release(h, message == WM_RBUTTONUP); return 0;
    case WM_LBUTTONDBLCLK: {
        u32 flags;
        ce_KillTimer(h, TIMER_EDIT);
        n = hit(h, x, y, &flags);
        if (!data(h)) return 0;
        if (n && flags == ON_BUTTON) { expand(h, n, 3 | 0x10000); return 0; }
        if (control_tell(h, NM_DBLCLK, NULL) || !data(h)) return 0;
        if (n && n->mark == MARK && flags & (ON_ICON | ON_LABEL)) expand(h, n, 3 | 0x10000);
        return 0;
    }
    case WM_MOUSEMOVE: if (capture && capture->h == h) drag(h, x, y); return 0;
    case WM_CAPTURECHANGED: t->pressed = NULL; return 0;
    case WM_MOUSEWHEEL: scroll_to(h, (t->first ? lines_to(t, t->first) : 0) - (int16_t)(wparam >> 16) / 120 * 3, t->left); return 0;
    case WM_VSCROLL: wheel(h, SB_VERT, wparam); return 0;
    case WM_HSCROLL: wheel(h, SB_HORZ, wparam); return 0;
    case WM_TIMER: if (wparam == TIMER_EDIT) edit(h, t->sel); return 0;
    case LABEL_DONE: edited(h, wparam); return 0;
    case WM_COMMAND: return window_of(h)->parent != desktop && lparam == t->edit ? gwe_send(window_of(h)->parent->h, message, wparam, lparam) : 0;

    case TVM_INSERTITEM: { const struct { u32 parent, after; tvitem_t i; } *q = G(const __typeof__(*q), lparam); return insert(h, q->parent, q->after, &q->i); }
    case TVM_DELETEITEM: return delete(h, lparam);
    case TVM_EXPAND: return (n = node_of(lparam)) && expand(h, n, wparam);
    case TVM_GETITEM: return get_item(h, lparam);
    case TVM_SETITEM: return set_item(h, G(const tvitem_t, lparam));
    case TVM_GETITEMSTATE: return (n = node_of(wparam)) ? n->state & lparam : 0;
    case TVM_GETITEMRECT: {
        rect_t *r = G(rect_t, lparam);
        u32 which;
        parts_t p;
        memcpy(&which, r, 4);
        if (!(n = node_of(which)) || !shown(t, n)) return 0;
        int32_t at = line_at(h, n);
        if (at == INT32_MAX || !parts(h, n, at, &p)) return 0;
        *r = wparam ? p.label : p.all;
        return 1;
    }
    case TVM_GETCOUNT: return t->n;
    case TVM_GETINDENT: return (u32)t->indent;
    case TVM_SETINDENT: t->indent = (int32_t)wparam < 5 ? 5 : (int32_t)wparam; changed(h); return 0;
    case TVM_GETIMAGELIST: return t->images[wparam == 2];
    case TVM_SETIMAGELIST: was = t->images[wparam == 2]; t->images[wparam == 2] = lparam; measure(h); changed(h); return was;
    case TVM_GETNEXTITEM: return P(next(h, wparam, node_of(lparam)));
    case TVM_SELECTITEM:
        n = node_of(lparam);
        if (lparam && !n) return 0;
        if (wparam == CARET) return select_node(h, n, 0);
        if (wparam == DROPHILITE) { node_t *old = t->drop; t->drop = n; redraw(h, old); redraw(h, n); redraw(h, t->sel); return 1; }
        if (wparam == FIRSTVISIBLE && n) { into_view(h, n); if (data(h)) scroll_to(h, lines_to(t, n), t->left); return 1; }
        return 0;
    case TVM_GETVISIBLECOUNT: return (u32)page(h);
    case TVM_HITTEST: { struct { point_t at; u32 flags, item; } *q = G(void, lparam); q->item = P(hit(h, q->at.x, q->at.y, &q->flags)); return q->item; }
    case TVM_SORTCHILDREN: return sort(h, lparam, 0, 0);
    case TVM_SORTCHILDRENCB: { const struct { u32 parent, fn, arg; } q = *G(const __typeof__(q), lparam); return sort(h, q.parent, q.fn, q.arg); }
    case TVM_ENSUREVISIBLE: if (!(n = node_of(lparam))) return 0; into_view(h, n); return 1;
    case TVM_EDITLABEL: ce_SetFocus(h); return edit(h, node_of(lparam));
    case TVM_GETEDITCONTROL: return t->edit;
    case TVM_ENDEDITLABELNOW: edited(h, !wparam); return 1;
    case TVM_SETITEMHEIGHT: was = (u32)t->line; t->high = (int32_t)wparam > 0; if (t->high) t->line = (int32_t)wparam; else measure(h); changed(h); return was;
    case TVM_GETITEMHEIGHT: return (u32)t->line;
    case TVM_SETBKCOLOR: was = t->back; t->back = lparam == ~0u ? CLR_DEFAULT : lparam; redraw_all(h); return was == CLR_DEFAULT ? ~0u : was;
    case TVM_SETTEXTCOLOR: was = t->text; t->text = lparam == ~0u ? CLR_DEFAULT : lparam; redraw_all(h); return was == CLR_DEFAULT ? ~0u : was;
    case TVM_GETBKCOLOR: return t->back == CLR_DEFAULT ? ~0u : t->back;
    case TVM_GETTEXTCOLOR: return t->text == CLR_DEFAULT ? ~0u : t->text;
    case TVM_SETLINECOLOR: was = t->lines; t->lines = lparam; redraw_all(h); return was;
    case TVM_GETLINECOLOR: return t->lines;
    case TVM_GETISEARCHSTRING: { u32 k = plat_ticks() - t->find_at > WAIT_FIND ? 0 : t->find_n; if (lparam) { memcpy(G(WCHAR, lparam), t->find, k * 2); G(WCHAR, lparam)[k] = 0; } return k; }
    default: return common_proc(h, message, wparam, lparam);
    }
}
