/*
 * pico-pxa: list views, SysListView32: icons, small icons, a list, a report with columns; also
 * those whose items the program keeps (LVS_OWNERDATA). Not there: groups, tiles, work areas, a
 * rectangle drawn around several items with the mouse.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { ICON, REPORT, SMALL, LIST, LVS_SINGLESEL = 4, LVS_SHOWSELALWAYS = 8, LVS_SORTASCENDING = 0x10, LVS_SORTDESCENDING = 0x20, LVS_SHAREIMAGELISTS = 0x40, LVS_NOLABELWRAP = 0x80,
       LVS_EDITLABELS = 0x200, LVS_OWNERDRAWFIXED = 0x400, LVS_OWNERDATA = 0x1000, LVS_NOSCROLL = 0x2000, LVS_NOCOLUMNHEADER = 0x4000, LVS_NOSORTHEADER = 0x8000 };
enum { EX_GRIDLINES = 1, EX_SUBITEMIMAGES = 2, EX_CHECKBOXES = 4, EX_FULLROW = 0x20, EX_ONECLICK = 0x40 };
enum { TEXT = 1, IMAGE = 2, PARAM = 4, STATE = 8, INDENT = 0x10, KEEP = 0x1000 };               /* LVIF_xxx */
enum { FOCUSED = 1, SELECTED = 2, CUT = 4, DROP = 8, CHECK = 0xf000, ON = 0x40, LETTERS = 260, GAP = 2 };
enum { ON_ICON = 2, ON_LABEL = 4, ON_STATE = 8, ON_ITEM = 14 };         /* LVHT_xxx */
enum { LVN_ITEMCHANGING = -100, LVN_ITEMCHANGED = -101, LVN_INSERTITEM = -102, LVN_DELETEITEM = -103, LVN_DELETEALLITEMS = -104, LVN_COLUMNCLICK = -108, LVN_BEGINDRAG = -109,
       LVN_ODCACHEHINT = -113, LVN_ITEMACTIVATE = -114, LVN_KEYDOWN = -155, LVN_BEGINLABELEDIT = -175, LVN_ENDLABELEDIT = -176, LVN_GETDISPINFO = -177, LVN_SETDISPINFO = -178, LVN_ODFINDITEM = -179 };
enum { LVM_GETBKCOLOR = 0x1000, LVM_SETBKCOLOR, LVM_GETIMAGELIST, LVM_SETIMAGELIST, LVM_GETITEMCOUNT, LVM_DELETEITEM = 0x1008, LVM_DELETEALLITEMS, LVM_GETCALLBACKMASK, LVM_SETCALLBACKMASK,
       LVM_GETNEXTITEM, LVM_GETITEMRECT = 0x100e, LVM_SETITEMPOSITION, LVM_GETITEMPOSITION, LVM_HITTEST = 0x1012, LVM_ENSUREVISIBLE, LVM_SCROLL, LVM_REDRAWITEMS, LVM_ARRANGE,
       LVM_GETEDITCONTROL = 0x1018, LVM_DELETECOLUMN = 0x101c, LVM_GETCOLUMNWIDTH, LVM_SETCOLUMNWIDTH, LVM_GETHEADER, LVM_GETVIEWRECT = 0x1022, LVM_GETTEXTCOLOR, LVM_SETTEXTCOLOR,
       LVM_GETTEXTBKCOLOR, LVM_SETTEXTBKCOLOR, LVM_GETTOPINDEX, LVM_GETCOUNTPERPAGE, LVM_GETORIGIN, LVM_UPDATE, LVM_SETITEMSTATE, LVM_GETITEMSTATE, LVM_SETITEMCOUNT = 0x102f, LVM_SORTITEMS,
       LVM_SETITEMPOSITION32, LVM_GETSELECTEDCOUNT, LVM_GETITEMSPACING, LVM_SETICONSPACING = 0x1035, LVM_SETEXTENDEDSTYLE, LVM_GETEXTENDEDSTYLE, LVM_GETSUBITEMRECT, LVM_SUBITEMHITTEST,
       LVM_SETCOLUMNORDERARRAY, LVM_GETCOLUMNORDERARRAY, LVM_APPROXIMATEVIEWRECT = 0x1040, LVM_GETSELECTIONMARK = 0x1042, LVM_SETSELECTIONMARK, LVM_GETITEM = 0x104b, LVM_SETITEM,
       LVM_INSERTITEM, LVM_SORTITEMSEX = 0x1051, LVM_FINDITEM = 0x1053, LVM_GETSTRINGWIDTH = 0x1057, LVM_GETCOLUMN = 0x105f, LVM_SETCOLUMN, LVM_INSERTCOLUMN, LVM_GETITEMTEXT = 0x1073,
       LVM_SETITEMTEXT, LVM_GETISEARCHSTRING, LVM_EDITLABEL };
#define ASK ((WCHAR *)~(uintptr_t)0)            /* LPSTR_TEXTCALLBACK */
enum { TIMER_EDIT = 1, WAIT_EDIT = 500, WAIT_FIND = 1500, NOWHERE = INT32_MIN };

typedef struct { WCHAR *text; int32_t image; } cell_t;
typedef struct { cell_t c, *more; u32 n_more, state, param; int32_t indent, x, y; } item_t;     /* more: the other columns'; x: NOWHERE: where its number puts it */
typedef struct {
    item_t **it;                                /* or, with LVS_OWNERDATA, */
    uint8_t *own;                               /* their states: FOCUSED, SELECTED */
    int32_t n;
    u32 room, header, font, images[3], ex, back, text, text_back, asks;         /* images: normal, small, state */
    int32_t top, left;                          /* a report: a line, dots; a list: a column; icons: dots */
    int32_t line, wide, sx, sy, focus, mark, view_w, view_h;                    /* wide: a column of a list; sx, sy: from icon to icon */
    u32 edit, find_at, find_n;
    int32_t edited, pressed, px, py;            /* pressed: an item under the button, or -1 */
    bool quiet, busy, was_on, slow;             /* was_on: selected before it was pressed; slow: a second click edits */
    WCHAR find[32];
} view_t;
typedef struct { u32 mask; int32_t item, sub; u32 state, state_mask, text; int32_t cap, image; u32 param; int32_t indent; } lvitem_t;   /* a LVITEM */
typedef struct { u32 mask, fmt; int32_t cx; u32 text; int32_t cap, sub, image, order; } lvcolumn_t;             /* a LVCOLUMN */
typedef struct { nmhdr_t n; int32_t item, sub; u32 now, was, changed; point_t at; u32 param; } nmlist_t;        /* a NMLISTVIEW */

static view_t *data(u32 h) { return control_data(h); }
static u32 kind(u32 h) { return window_of(h)->style & 3; }
static bool owned(u32 h) { return window_of(h)->style & LVS_OWNERDATA; }

/* ---- what an item has ---- */

static u32 state_of(const view_t *v, int32_t i) { return i < 0 || i >= v->n ? 0 : v->own ? v->own[i] : v->it[i]->state; }
static u32 param_of(const view_t *v, int32_t i) { return i < 0 || i >= v->n || v->own ? 0 : v->it[i]->param; }
static cell_t *cell(const view_t *v, int32_t i, u32 sub) { item_t *t = v->it[i]; return !sub ? &t->c : sub <= t->n_more ? &t->more[sub - 1] : NULL; }
static bool set_text(cell_t *c, const WCHAR *s) {
    WCHAR *p = !s ? NULL : s == ASK ? ASK : control_copied(s);
    if (s && !p) return false;
    if (c->text && c->text != ASK) plat_free(c->text);
    c->text = p;
    return true;
}
/* All about one: what the program keeps it is asked for. text: an address, perhaps in buf. false: the item or the list is gone */
static bool look(u32 h, int32_t i, u32 sub, u32 mask, lvitem_t *q, WCHAR *buf) {
    view_t *v = data(h);
    *q = (lvitem_t){ .mask = mask, .item = i, .sub = (int32_t)sub, .text = P(u"") };
    if (!v || i < 0 || i >= v->n) return false;
    u32 ask = v->own ? mask & (TEXT | IMAGE | INDENT) : 0;
    if (sub && !(v->ex & EX_SUBITEMIMAGES)) { ask &= ~(u32)IMAGE; mask &= ~(u32)IMAGE; }
    q->state = state_of(v, i);
    q->image = v->own ? 0 : -1;
    if (!v->own) {
        const cell_t *c = cell(v, i, sub);
        const item_t *t = v->it[i];
        q->param = t->param;
        q->indent = t->indent;
        if (c) { q->image = c->image; if (c->text == ASK) ask |= mask & TEXT; else if (c->text) q->text = P(c->text); if (c->image == -1) ask |= mask & IMAGE; }        /* I_IMAGECALLBACK */
        if (t->indent == -1) ask |= mask & INDENT;
        else if (c && !c->text && sub) q->image = c->image;
    }
    if (mask & STATE && v->asks & (v->own ? CHECK | 0xf00 : ~(u32)(FOCUSED | SELECTED)) && !sub) ask |= STATE;
    if (!ask) return true;
    struct { nmhdr_t n; lvitem_t i; } d = { .i = { ask, i, (int32_t)sub, 0, v->asks, P(buf), LETTERS, 0, q->param, 0 } };
    buf[0] = 0;
    control_tell(h, LVN_GETDISPINFO, &d.n);
    if (!(v = data(h)) || i >= v->n) return false;
    if (ask & TEXT) q->text = d.i.text ? P(G(void, d.i.text)) : P(u"");
    if (ask & IMAGE) q->image = d.i.image;
    if (ask & INDENT) q->indent = d.i.indent;
    if (ask & STATE) q->state = (q->state & ~v->asks) | (d.i.state & v->asks);
    if (d.i.mask & KEEP && !v->own) {           /* LVIF_DI_SETITEM: it is not to be asked again */
        cell_t *c = cell(v, i, sub);
        if (c && ask & TEXT && set_text(c, G(const WCHAR, q->text))) q->text = P(c->text);
        if (c && ask & IMAGE) c->image = q->image;
    }
    return true;
}
static u32 tell_item(u32 h, int32_t code, int32_t i, u32 sub, u32 now, u32 was, u32 changed) {
    const view_t *v = data(h);
    nmlist_t n = { .item = i, .sub = (int32_t)sub, .now = now, .was = was, .changed = changed, .at = { v->px, v->py }, .param = param_of(v, i) };
    return control_tell(h, code, &n.n);
}

/* ---- places ---- */

static rect_t inside(u32 h) {                   /* below the headings */
    const view_t *v = data(h);
    rect_t r = control_rect(window_of(h));
    if (v->header && kind(h) == REPORT) r.t += header_height(v->header);
    if (r.t > r.b) r.t = r.b;
    return r;
}
static int32_t lines(u32 h) { rect_t r = inside(h); int32_t n = (r.b - r.t) / data(h)->line; return n < 1 ? 1 : n; }        /* whole ones that are to be seen */
static int32_t per_row(u32 h) { const view_t *v = data(h); int32_t each = kind(h) == ICON ? v->sx : v->wide, n = control_rect(window_of(h)).r / each; return n < 1 ? 1 : n; }
static point_t corner(u32 h, int32_t i) {       /* of what belongs to it, in the window */
    const view_t *v = data(h);
    u32 k = kind(h);
    if (k == REPORT) return (point_t){ -v->left, inside(h).t + (i - v->top) * v->line };
    if (k == LIST) { int32_t n = lines(h); return (point_t){ (i / n - v->left) * v->wide, i % n * v->line }; }
    if (!v->own && v->it[i]->x != NOWHERE) return (point_t){ v->it[i]->x - v->left, v->it[i]->y - v->top };
    int32_t n = per_row(h);
    return (point_t){ i % n * (k == ICON ? v->sx : v->wide) - v->left, i / n * (k == ICON ? v->sy : v->line) - v->top };
}
static bool checks(const view_t *v) { return v->ex & EX_CHECKBOXES || v->images[2]; }
static int32_t state_width(const view_t *v) { int32_t w, hh; return images_size(v->images[2], &w, &hh) ? w : v->ex & EX_CHECKBOXES ? 15 : 0; }
typedef struct { rect_t all, icon, label, state; } parts_t;
/* The parts of an item, or of a column of it. text: measured as it is */
static parts_t parts_of(u32 h, u32 hdc, int32_t i, u32 sub, const lvitem_t *q) {
    const view_t *v = data(h);
    const WCHAR *s = G(const WCHAR, q->text);
    point_t p = corner(h, i);
    parts_t r;
    int32_t iw = 0, ih = 0;
    u32 k = kind(h);
    if (k == ICON) {
        if (!images_size(v->images[0], &iw, &ih)) iw = ih = 0;
        r.all = (rect_t){ p.x, p.y, p.x + v->sx, p.y + v->sy };
        int32_t x = p.x + (v->sx - iw) / 2, y = p.y + 2, high = gdi_text_height(gdi_dc(hdc));
        r.icon = (rect_t){ x, y, x + iw, y + ih };
        r.state = (rect_t){ x - state_width(v), y + ih - 15, x, y + ih };
        rect_t t = { 0, 0, v->sx - 6, 0 };
        if (*s) ce_DrawTextW(hdc, q->text, ~0u, P(&t), DT_CALCRECT | DT_CENTER | DT_NOPREFIX | (window_of(h)->style & LVS_NOLABELWRAP ? DT_SINGLELINE : DT_WORDBREAK));
        if (t.r > v->sx - 6) t.r = v->sx - 6;
        if (t.b > 2 * high && !(q->state & FOCUSED)) t.b = 2 * high;
        y += ih + 2;
        x = p.x + (v->sx - t.r) / 2;
        r.label = (rect_t){ x - 2, y, x + t.r + 2, y + t.b };
        return r;
    }
    images_size(v->images[1], &iw, &ih);
    r.all = (rect_t){ p.x, p.y, p.x + v->wide, p.y + v->line };
    int32_t x = p.x;
    if (k == REPORT) {
        rect_t c = v->header ? header_rect(v->header, sub) : (rect_t){ 0 };
        r.all.l = x + c.l;
        r.all.r = x + c.r;
        x = r.all.l;
        if (!sub) x += q->indent * iw;
    }
    r.state = (rect_t){ x, p.y, x, r.all.b };
    if (!sub && state_width(v)) { r.state.l += GAP; r.state.r = r.state.l + state_width(v); x = r.state.r; }
    r.icon = (rect_t){ x + GAP, p.y + (v->line - ih) / 2, x + GAP, p.y + (v->line - ih) / 2 + ih };
    if (iw && (!sub || (v->ex & EX_SUBITEMIMAGES && q->image >= 0))) { r.icon.r += iw; x = r.icon.r; }
    r.label = (rect_t){ x + (sub ? 0 : GAP), p.y, r.all.r, r.all.b };
    int32_t w = gdi_text_width(gdi_dc(hdc), s, ce_wide_length(s)) + 6;
    if ((k != REPORT || (!sub && !(v->ex & EX_FULLROW))) && r.label.l + w < r.label.r) r.label.r = r.label.l + w;
    if (r.label.r < r.label.l) r.label.r = r.label.l;
    return r;
}
static u32 dc_of(u32 h) { u32 hdc = ce_GetDC(h); const view_t *v = data(h); if (v->font) ce_SelectObject(hdc, v->font); return hdc; }
static bool parts(u32 h, int32_t i, u32 sub, parts_t *p) {
    WCHAR buf[LETTERS];
    lvitem_t q;
    if (!look(h, i, sub, TEXT | IMAGE | INDENT | STATE, &q, buf)) return false;
    u32 hdc = dc_of(h);
    *p = parts_of(h, hdc, i, sub, &q);
    ce_ReleaseDC(h, hdc);
    return true;
}
/* Everything of it, all columns */
static rect_t bounds(u32 h, int32_t i) {
    const view_t *v = data(h);
    point_t p = corner(h, i);
    u32 k = kind(h);
    int32_t w = k == ICON ? v->sx : k != REPORT ? v->wide : v->header ? header_width(v->header) : 0;
    rect_t r = { p.x, p.y, p.x + w, p.y + (k == ICON ? v->sy : v->line) };
    return r;
}
static int32_t hit(u32 h, int32_t x, int32_t y, u32 *flags, u32 *sub) {
    const view_t *v = data(h);
    rect_t all = control_rect(window_of(h)), in = inside(h);
    u32 k = kind(h);
    int32_t i = -1;
    *sub = 0;
    *flags = x < 0 ? 0x40 : x >= all.r ? 0x20 : y < 0 ? 8 : y >= all.b ? 0x10 : 1;
    if (*flags != 1 || y < in.t) return -1;
    if (k == REPORT) i = v->top + (y - in.t) / v->line;
    else if (k == LIST) { int32_t n = lines(h); if (y / v->line < n) i = (v->left + x / v->wide) * n + y / v->line; }
    else for (int32_t j = v->n; j-- && i < 0; ) { rect_t r = bounds(h, j); if (rect_has(&r, x, y)) i = j; }
    if (i < 0 || i >= v->n) return -1;
    parts_t p;
    if (k == REPORT && v->header) {
        u32 n;
        header_items(v->header, &n);
        for (u32 c = 0; c < n; c++) { rect_t r = header_rect(v->header, c); if (x + v->left >= r.l && x + v->left < r.r) *sub = c; }
    }
    if (!parts(h, i, *sub, &p)) return -1;
    if (rect_has(&p.state, x, y)) *flags = ON_STATE;
    else if (rect_has(&p.icon, x, y)) *flags = ON_ICON;
    else if (rect_has(&p.label, x, y) || (k == REPORT && data(h)->ex & EX_FULLROW && x + data(h)->left < header_width(data(h)->header))) *flags = ON_LABEL;
    else return k == REPORT ? *sub ? i : -1 : -1;
    return i;
}

/* ---- what is to be seen of it ---- */

static void redraw(u32 h, int32_t i) {
    const view_t *v = data(h);
    if (!v || v->quiet || i < 0 || i >= v->n) return;
    rect_t r = bounds(h, i), in = inside(h);
    if (kind(h) == REPORT) r.r = in.r;
    if (r.b > in.t && r.t < in.b) { if (r.t < in.t) r.t = in.t; ce_InvalidateRect(h, P(&r), 0); }
}
static void redraw_all(u32 h) { const view_t *v = data(h); if (v && !v->quiet) { rect_t r = inside(h); ce_InvalidateRect(h, P(&r), 0); } }
static void place_header(u32 h) {
    const view_t *v = data(h);
    if (!v->header) return;
    bool report = kind(h) == REPORT, on = report && !(window_of(h)->style & LVS_NOCOLUMNHEADER);
    if (on) ce_MoveWindow(v->header, -v->left, 0, control_rect(window_of(h)).r + v->left, header_height(v->header), 1);
    if (window_of(v->header) && !(window_of(v->header)->style & WS_VISIBLE) == on) ce_ShowWindow(v->header, on ? 4 : 0);
}
/* The size of it all and where it may be scrolled to; then the bars */
static void arrange(u32 h) {
    view_t *v = data(h);
    if (!v || v->busy) return;
    v->busy = true;                             /* a bar that comes or goes sends WM_SIZE */
    for (u32 pass = 0; pass < 2 && v; pass++, v = data(h)) {
        const window_t *w = window_of(h);
        rect_t in = inside(h);
        const u32 k = kind(h);
        const int32_t cw = in.r - in.l, ch = in.b - in.t, was_top = v->top, was_left = v->left;
        int32_t vm, vp, hm, hp;                 /* all, and a page of it, down and across */
        if (k == REPORT) { vm = v->n; vp = lines(h); hm = v->header ? header_width(v->header) : 0; hp = cw; }
        else if (k == LIST) { int32_t n = lines(h); vm = 0; vp = 1; hm = (v->n + n - 1) / n; hp = cw / v->wide < 1 ? 1 : cw / v->wide; }
        else {
            vm = hm = 0;
            for (int32_t i = 0; i < v->n; i++) {
                if (v->own) i = v->n - 1;
                rect_t r = bounds(h, i);
                if (r.r + v->left > hm) hm = r.r + v->left;
                if (r.b + v->top > vm) vm = r.b + v->top;
            }
            if (v->own && v->n) hm = 0;
            vp = ch; hp = cw;
        }
        v->view_w = hm;
        v->view_h = vm;
        if (v->top > vm - vp) v->top = vm - vp;
        if (v->top < 0) v->top = 0;
        if (v->left > hm - hp) v->left = hm - hp;
        if (v->left < 0) v->left = 0;
        if (v->top != was_top || v->left != was_left) redraw_all(h);
        if (w->style & LVS_NOSCROLL || v->quiet) break;
        scroll_info(h, SB_VERT, SIF_RANGE | SIF_PAGE | SIF_POS, vm - 1, vp, v->top);
        if ((v = data(h))) scroll_info(h, SB_HORZ, SIF_RANGE | SIF_PAGE | SIF_POS, hm - 1, hp, v->left);
    }
    if (!(v = data(h))) return;
    place_header(h);
    if ((v = data(h))) v->busy = false;
}
static void scroll_to(u32 h, int32_t top, int32_t left) {
    view_t *v = data(h);
    const u32 k = kind(h);
    rect_t in = inside(h), old = { 0 };         /* old: what is not painted yet, all of it or a part that belongs to the old place */
    ce_GetUpdateRect(h, P(&old), 0);
    const bool all = old.l <= in.l && old.t <= in.t && old.r >= in.r && old.b >= in.b;
    if (!v->quiet && !all) ce_UpdateWindow(h);
    if (!(v = data(h))) return;
    const int32_t was_top = v->top, was_left = v->left;
    v->top = top;
    v->left = left;
    v->busy = false;
    arrange(h);
    if (!(v = data(h)) || v->quiet) return;
    int32_t dx = (was_left - v->left) * (k == LIST ? v->wide : 1), dy = (was_top - v->top) * (k == REPORT ? v->line : 1);
    if (!dx && !dy) return;
    if (all || (dx && dy)) redraw_all(h);
    else ce_ScrollWindowEx(h, dx, dy, P(&in), P(&in), 0, 0, 2);         /* SW_INVALIDATE */
    ce_UpdateWindow(h);
}
static void into_view(u32 h, int32_t i) {
    const view_t *v = data(h);
    if (i < 0 || i >= v->n) return;
    int32_t top = v->top, left = v->left;
    u32 k = kind(h);
    if (k == REPORT) { int32_t n = lines(h); if (i < top) top = i; else if (i >= top + n) top = i - n + 1; }
    else if (k == LIST) { int32_t c = i / lines(h), n = control_rect(window_of(h)).r / v->wide; if (n < 1) n = 1; if (c < left) left = c; else if (c >= left + n) left = c - n + 1; }
    else {
        rect_t r = bounds(h, i), in = inside(h);
        if (r.b > in.b) top += r.b - in.b;
        if (r.t < 0 || r.b - r.t > in.b) top += r.b > in.b ? 0 : r.t;
        if (r.r > in.r) left += r.r - in.r;
        if (r.l < 0) left += r.l;
    }
    if (top != v->top || left != v->left) scroll_to(h, top, left);
}
static void measure(u32 h) {
    view_t *v = data(h);
    u32 hdc = dc_of(h);
    int32_t iw = 0, ih = 0, high = gdi_text_height(gdi_dc(hdc));
    ce_ReleaseDC(h, hdc);
    images_size(v->images[1], &iw, &ih);
    v->line = (high > ih ? high : ih) + 1;
    if (v->ex & EX_CHECKBOXES && v->line < 15) v->line = 15;
    if (v->wide <= 0) v->wide = 100;
    if (!images_size(v->images[0], &iw, &ih)) iw = ih = 32;
    if (v->sx <= 0) v->sx = iw + 43;
    if (v->sy <= 0) v->sy = ih + 2 * high + 8;
    if (window_of(h)->style & LVS_OWNERDRAWFIXED && kind(h) == REPORT) {
        window_t *w = window_of(h);
        measureitem_t m = { 102, w->id, 0, 0, (u32)v->line, 0 };                /* ODT_LISTVIEW */
        gwe_send(w->parent->h, WM_MEASUREITEM, w->id, P(&m));
        if ((v = data(h)) && m.h) v->line = (int32_t)m.h;
    }
}
/* A list's columns, small icons: as wide as the longest name */
static void widen(u32 h, const WCHAR *s) {
    view_t *v = data(h);
    if (!s || s == ASK || (kind(h) != LIST && kind(h) != SMALL)) return;
    int32_t iw = 0, ih;
    u32 hdc = dc_of(h);
    int32_t w = gdi_text_width(gdi_dc(hdc), s, ce_wide_length(s)) + 12, most = control_rect(window_of(h)).r;
    ce_ReleaseDC(h, hdc);
    images_size(v->images[1], &iw, &ih);
    w += iw + state_width(v) + GAP;
    if (most > 40 && w > most) w = most;
    if (w > v->wide) { v->wide = w; redraw_all(h); }
}

/* ---- painting ---- */

typedef struct { customdraw_t c; u32 text, back; int32_t sub; } look_t;         /* a NMLVCUSTOMDRAW */
static u32 state_icon(const view_t *v, u32 state) { u32 s = state >> 12 & 15; return s ? s : v->ex & EX_CHECKBOXES && !v->images[2] ? 0 : 0; }
static void draw_column(u32 h, u32 hdc, int32_t i, u32 sub, look_t *c, bool lit) {
    WCHAR buf[LETTERS];
    lvitem_t q;
    if (!look(h, i, sub, TEXT | IMAGE | INDENT | STATE, &q, buf)) return;
    const view_t *v = data(h);
    const u32 k = kind(h);
    dc_t *d = gdi_dc(hdc);
    if (!d) return;
    parts_t p = parts_of(h, hdc, i, sub, &q);
    rect_t in = inside(h);
    if (p.all.l >= in.r || p.all.r <= 0) return;
    if (p.all.l < in.l) in.l = in.l; else in.l = p.all.l;
    if (p.all.r < in.r) in.r = p.all.r;
    gdi_clip_more(d, &in);
    const bool full = v->ex & EX_FULLROW && k == REPORT;
    const bool strong = lit && (focus == window_of(h) || q.state & DROP || v->edit);
    u32 back = lit && (!sub || full) ? ce_GetSysColor(strong ? COLOR_HIGHLIGHT : COLOR_BTNFACE) : c->back, text = lit && (!sub || full) ? ce_GetSysColor(strong ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT) : c->text;
    if (sub || full) { rect_t r = p.all; if (!sub) r.l = p.state.r > p.state.l ? p.state.r : r.l; if (back != CLR_NONE) gdi_fill(d, &r, gdi_rgb(back)); }
    if (!sub) {
        u32 s = state_icon(v, q.state);
        int32_t iw, ih, over = (int32_t)(q.state >> 8 & 15) << 8;
        if (s && images_size(v->images[2], &iw, &ih)) images_draw(v->images[2], (int32_t)s - 1, hdc, p.state.l, p.state.t + (p.state.b - p.state.t - ih) / 2, ILD_TRANSPARENT);
        else if (s && v->ex & EX_CHECKBOXES) control_part(d, &p.state, DFC_BUTTON, s == 2 ? DFCS_CHECKED : 0);
        if (q.image >= 0) images_draw(v->images[k == ICON ? 0 : 1], q.image, hdc, p.icon.l, p.icon.t, ILD_TRANSPARENT | (u32)over | (lit && strong && k == ICON ? ILD_BLEND25 : q.state & CUT ? ILD_BLEND50 : 0));
        if (!full && back != CLR_NONE && (v->edit == 0 || v->edited != i)) gdi_fill(d, &p.label, gdi_rgb(back));
    } else if (v->ex & EX_SUBITEMIMAGES && q.image >= 0) images_draw(v->images[1], q.image, hdc, p.icon.l, p.icon.t, ILD_TRANSPARENT);
    if (*G(const WCHAR, q.text) && !(v->edit && v->edited == i && !sub)) {
        rect_t t = p.label;
        u32 n, how = DT_NOPREFIX | DT_END_ELLIPSIS, fmt = 0;
        const heading_t *head = k == REPORT ? header_items(v->header, &n) : NULL;
        if (head && sub && sub < n) fmt = head[sub].fmt & 3;
        if (k != ICON) { t.l += sub ? 5 : 2; t.r -= sub ? 5 : 2; how |= DT_SINGLELINE | DT_VCENTER | (fmt == 1 ? DT_RIGHT : fmt == 2 ? DT_CENTER : 0); }
        else how |= DT_CENTER | (window_of(h)->style & LVS_NOLABELWRAP ? DT_SINGLELINE : DT_WORDBREAK);
        ce_SetTextColor(hdc, text);
        if (t.l < t.r) { gdi_clip_again(d); rect_t cut; if (rect_and(&cut, &in, &p.label)) { gdi_clip_more(d, &cut); control_text(hdc, G(const WCHAR, q.text), ~0u, &t, how, false); } }
    }
    gdi_clip_again(d);
    if (!sub && !full && q.state & FOCUSED && focus == window_of(h) && !v->edit) { ce_SetTextColor(hdc, 0); ce_DrawFocusRect(hdc, P(&p.label)); }
}
static void draw_item(u32 h, u32 hdc, int32_t i, u32 how) {
    view_t *v = data(h);
    window_t *w = window_of(h);
    const u32 state = state_of(v, i), k = kind(h);
    const bool lit = (state & SELECTED && (focus == w || v->edit || w->style & LVS_SHOWSELALWAYS)) || state & DROP;
    rect_t all = bounds(h, i), in = inside(h);
    dc_t *d = gdi_dc(hdc);
    if (!d) return;
    if (k == REPORT) all.r = in.r;
    if (k == REPORT) gdi_fill(d, &all, gdi_rgb(v->back == CLR_NONE ? ce_GetSysColor(COLOR_WINDOW) : v->back));
    if (w->style & LVS_OWNERDRAWFIXED && k == REPORT) {
        rect_t r = bounds(h, i);
        drawitem_t s = { 102, w->id, (u32)i, ODA_DRAWENTIRE, (state & SELECTED ? ODS_SELECTED : 0) | (state & FOCUSED && focus == w ? ODS_FOCUS : 0), h, hdc, r, param_of(v, i) };
        gdi_clip_more(d, &in);
        gwe_send(w->parent->h, WM_DRAWITEM, w->id, P(&s));
        if ((d = gdi_dc(hdc))) gdi_clip_again(d);
        return;
    }
    look_t c = { .c = { .stage = CDDS_ITEMPREPAINT, .hdc = hdc, .rc = all, .item = (u32)i, .state = (lit ? CDIS_SELECTED : 0) | (state & FOCUSED && focus == w ? CDIS_FOCUS : 0), .param = param_of(v, i) },
                 .text = v->text == CLR_DEFAULT ? ce_GetSysColor(COLOR_WINDOWTEXT) : v->text, .back = v->text_back == CLR_DEFAULT ? v->back : v->text_back };
    if (w->style & WS_DISABLED) c.text = ce_GetSysColor(COLOR_GRAYTEXT);
    const look_t usual = c;
    const u32 font = P(d->font ? (void *)(uintptr_t)d->font->h : NULL);
    u32 say = how & CDRF_NOTIFYITEMDRAW ? control_tell(h, NM_CUSTOMDRAW, &c.c.n) : 0, n = 1;
    if (say & CDRF_SKIPDEFAULT || !(v = data(h)) || i >= v->n) return;
    if (k == REPORT && v->header) header_items(v->header, &n);
    for (u32 at = 0; at < n && (v = data(h)) && i < v->n; at++) {
        u32 sub = k == REPORT && v->header ? header_at(v->header, at) : 0;
        look_t cc = c;
        u32 r = 0;
        if (say & CDRF_NOTIFYITEMDRAW && k == REPORT) {         /* CDRF_NOTIFYSUBITEMDRAW: the same bit */
            cc.c.stage = CDDS_ITEMPREPAINT | CDDS_SUBITEM;
            cc.sub = (int32_t)sub;
            cc.c.rc = rect_moved(&(rect_t){ header_rect(v->header, sub).l, all.t, header_rect(v->header, sub).r, all.b }, -v->left, 0);
            r = control_tell(h, NM_CUSTOMDRAW, &cc.c.n);
            if (!(v = data(h)) || i >= v->n) return;
            if (r & CDRF_SKIPDEFAULT) continue;
        }
        if (cc.text == CLR_DEFAULT) cc.text = usual.text;
        if (cc.back == CLR_DEFAULT) cc.back = usual.back;
        draw_column(h, hdc, i, sub, &cc, lit);
        if (r & CDRF_NEWFONT) ce_SelectObject(hdc, font);
        if (r & CDRF_NOTIFYPOSTPAINT && data(h)) { cc.c.stage = CDDS_ITEMPOSTPAINT | CDDS_SUBITEM; control_tell(h, NM_CUSTOMDRAW, &cc.c.n); }
    }
    if (say & CDRF_NEWFONT) ce_SelectObject(hdc, font);
    if (say & CDRF_NOTIFYPOSTPAINT && data(h)) { c.c.stage = CDDS_ITEMPOSTPAINT; control_tell(h, NM_CUSTOMDRAW, &c.c.n); }
    if (!(v = data(h)) || k != REPORT || !(d = gdi_dc(hdc))) return;
    if (v->ex & EX_GRIDLINES) gdi_fill(d, &(rect_t){ all.l, all.b - 1, all.r, all.b }, gdi_system_color(COLOR_BTNFACE));
    if (v->ex & EX_FULLROW && state & FOCUSED && focus == w) {
        rect_t r = bounds(h, i);
        r.l += state_width(v) ? state_width(v) + GAP : 0;
        ce_SetTextColor(hdc, 0);
        ce_DrawFocusRect(hdc, P(&r));
    }
}
static void draw(u32 h, u32 hdc) {
    view_t *v = data(h);
    dc_t *d = gdi_dc(hdc);
    if (!v || !d) return;
    const rect_t in = inside(h);
    const u32 k = kind(h);
    rect_t part = d->painting ? rect_moved(&d->visible.box, -d->ox, -d->oy) : in;               /* what has to be drawn */
    if (part.t < in.t) part.t = in.t;
    if (v->font) ce_SelectObject(hdc, v->font);
    if (part.t >= part.b) return;
    int32_t first = 0, last = v->n;             /* the ones that are there */
    if (k == REPORT) { first = v->top + (part.t - in.t) / v->line; last = v->top + (part.b - in.t + v->line - 1) / v->line; }
    else if (k == LIST) { int32_t n = lines(h); first = v->left * n; last = (v->left + in.r / v->wide + 1) * n; }
    else if (v->own) { int32_t n = per_row(h), high = k == ICON ? v->sy : v->line; first = v->top / high * n; last = ((v->top + in.b) / high + 1) * n; }
    if (last > v->n) last = v->n;
    look_t c = { .c = { .stage = CDDS_PREPAINT, .hdc = hdc, .rc = in }, .text = v->text, .back = v->back };
    u32 how = control_tell(h, NM_CUSTOMDRAW, &c.c.n);
    if (!(v = data(h)) || how & CDRF_SKIPDEFAULT) return;
    if (v->own && first < last) { struct { nmhdr_t n; int32_t from, to; } hint = { .from = first, .to = last - 1 }; control_tell(h, LVN_ODCACHEHINT, &hint.n); if (!(v = data(h)) || !(d = gdi_dc(hdc))) return; }
    const u32 back = gdi_rgb(v->back == CLR_NONE ? ce_GetSysColor(COLOR_WINDOW) : v->back);
    if (k != REPORT) gdi_fill(d, &part, back);
    else {
        rect_t rest = { in.l, in.t + (last - v->top) * v->line, in.r, in.b };
        if (rest.t < in.t) rest.t = in.t;
        if (rest.t < rest.b) gdi_fill(d, &rest, back);
        if (v->ex & EX_GRIDLINES) for (int32_t y = rest.t + v->line - 1; y < rest.b; y += v->line) gdi_fill(d, &(rect_t){ in.l, y, in.r, y + 1 }, gdi_system_color(COLOR_BTNFACE));
    }
    for (int32_t i = first; i < last && (v = data(h)) && i < v->n; i++) {
        rect_t r = bounds(h, i);
        if (k == REPORT) r.r = in.r;
        if (rect_and(&r, &r, &part)) draw_item(h, hdc, i, how);
    }
    if (!(v = data(h)) || !(d = gdi_dc(hdc))) return;
    if (k == REPORT && v->ex & EX_GRIDLINES && v->header) {
        u32 n;
        header_items(v->header, &n);
        for (u32 i = 0; i < n; i++) { int32_t x = header_rect(v->header, i).r - v->left - 1; gdi_fill(d, &(rect_t){ x, in.t, x + 1, in.b }, gdi_system_color(COLOR_BTNFACE)); }
    }
    if (how & CDRF_NOTIFYPOSTPAINT) { c.c.stage = CDDS_POSTPAINT; control_tell(h, NM_CUSTOMDRAW, &c.c.n); }
}

/* ---- states ---- */

static bool set_state(u32 h, int32_t i, u32 now, u32 mask) {    /* false: the list is gone */
    view_t *v = data(h);
    if (!v || i < 0 || i >= v->n) return v;
    u32 was = state_of(v, i);
    if (v->own) mask &= FOCUSED | SELECTED;
    now = (was & ~mask) | (now & mask);
    if (now == was) return true;
    if (!v->own && tell_item(h, LVN_ITEMCHANGING, i, 0, now, was, STATE)) return data(h);
    if (!(v = data(h)) || i >= v->n) return v;
    if (now & ~was & SELECTED && window_of(h)->style & LVS_SINGLESEL) {
        for (int32_t k = 0; k < v->n; k++) if (k != i && state_of(v, k) & SELECTED) { if (!set_state(h, k, 0, SELECTED) || !(v = data(h))) return false; break; }
    }
    if (now & ~was & FOCUSED && v->focus != i) { int32_t old = v->focus; v->focus = i; if (!set_state(h, old, 0, FOCUSED)) return false; v = data(h); }
    if (i >= v->n) return true;
    if (was & ~now & FOCUSED && v->focus == i) v->focus = -1;
    if (v->own) v->own[i] = (uint8_t)now; else v->it[i]->state = now;
    redraw(h, i);
    tell_item(h, LVN_ITEMCHANGED, i, 0, now, was, STATE);
    return data(h);
}
static bool set_all(u32 h, u32 now, u32 mask) {
    view_t *v = data(h);
    if (v->own) {                               /* one message for all */
        u32 any = 0;
        for (int32_t i = 0; i < v->n; i++) { any |= v->own[i]; v->own[i] = (uint8_t)((v->own[i] & ~mask) | (now & mask)); }
        if (mask & FOCUSED && !(now & FOCUSED)) v->focus = -1;
        if (any & mask || now & mask) { redraw_all(h); tell_item(h, LVN_ITEMCHANGED, -1, 0, now & mask, any & mask, STATE); }
        return data(h);
    }
    for (int32_t i = 0; (v = data(h)) && i < v->n; i++) if (!set_state(h, i, now, mask)) return false;
    return v;
}
static bool only(u32 h, int32_t a, int32_t b) { /* these are selected, no other one */
    view_t *v = data(h);
    if (a > b) { int32_t x = a; a = b; b = x; }
    for (int32_t i = 0; v && i < v->n; i++) { bool on = i >= a && i <= b; if (!(state_of(v, i) & SELECTED) == on && !set_state(h, i, on ? SELECTED : 0, SELECTED)) return false; v = data(h); }
    return v;
}
static void go(u32 h, int32_t i, bool mouse) {  /* the user goes to an item */
    view_t *v = data(h);
    bool shift = gwe_key_down(VK_SHIFT), ctrl = gwe_key_down(VK_CONTROL), single = window_of(h)->style & LVS_SINGLESEL;
    if (i < 0 || i >= v->n) return;
    if (shift && !single && v->mark >= 0) { if (!only(h, v->mark, i)) return; }
    else if (ctrl && !single) { v->mark = i; if (mouse && !set_state(h, i, ~state_of(v, i), SELECTED)) return; }
    else { v->mark = i; if (!only(h, i, i)) return; }
    if (set_state(h, i, FOCUSED, FOCUSED)) into_view(h, i);
}
static void toggle_check(u32 h, int32_t i) { const view_t *v = data(h); u32 s = state_of(v, i) >> 12 & 15; set_state(h, i, s == 2 ? 0x1000 : 0x2000, CHECK); }

/* ---- items come and go ---- */

static void free_item(item_t *t) {
    set_text(&t->c, NULL);
    for (u32 k = 0; k < t->n_more; k++) set_text(&t->more[k], NULL);
    if (t->more) plat_free(t->more);
    plat_free(t);
}
static cell_t *wanted_cell(view_t *v, int32_t i, u32 sub) {     /* also one that has not been there yet */
    item_t *t = v->it[i];
    if (sub > t->n_more && sub < 256) {
        cell_t *p = plat_alloc(sub * sizeof *p, 8);
        if (!p) return NULL;
        for (u32 k = 0; k < sub; k++) p[k] = k < t->n_more ? t->more[k] : (cell_t){ NULL, -2 };
        if (t->more) plat_free(t->more);
        t->more = p;
        t->n_more = sub;
    }
    return cell(v, i, sub);
}
static int32_t compare_text(const view_t *v, int32_t i, const WCHAR *s) { const WCHAR *t = v->it[i]->c.text; return ce_wide_compare(t && t != ASK ? t : u"", s, ~0u); }
static int32_t insert(u32 h, const lvitem_t *q) {
    view_t *v = data(h);
    const u32 style = window_of(h)->style;
    const WCHAR *s = q->mask & TEXT && q->text ? q->text == ~0u ? ASK : G(const WCHAR, q->text) : NULL;
    int32_t i = q->item < 0 ? 0 : q->item > v->n ? v->n : q->item;
    if (v->own || q->sub) return -1;
    item_t **p = control_grown(v->it, (u32)v->n, &v->room, sizeof *p), *t = p ? plat_alloc(sizeof *t, 8) : NULL;
    if (p) v->it = p;
    if (!t) return -1;
    if (style & (LVS_SORTASCENDING | LVS_SORTDESCENDING) && s && s != ASK) {
        int32_t lo = 0, hi = v->n, sign = style & LVS_SORTASCENDING ? 1 : -1;
        while (lo < hi) { int32_t k = (lo + hi) / 2; if (compare_text(v, k, s) * sign <= 0) lo = k + 1; else hi = k; }
        i = lo;
    }
    *t = (item_t){ .c = { NULL, q->mask & IMAGE ? q->image : 0 }, .param = q->mask & PARAM ? q->param : 0, .indent = q->mask & INDENT ? q->indent : 0, .x = NOWHERE };
    if (v->ex & EX_CHECKBOXES) t->state = 0x1000;
    if (!set_text(&t->c, s)) { plat_free(t); return -1; }
    memmove(p + i + 1, p + i, (u32)(v->n++ - i) * sizeof *p);
    p[i] = t;
    if (v->focus >= i) v->focus++;
    if (v->mark >= i) v->mark++;
    widen(h, t->c.text);
    if (!v->quiet) {
        rect_t r = bounds(h, i), in = inside(h);
        if (kind(h) == REPORT || kind(h) == LIST) { if (r.t < in.b && kind(h) == REPORT) { r.r = in.r; r.b = in.b; if (r.t < in.t) r.t = in.t; ce_InvalidateRect(h, P(&r), 0); } else if (kind(h) == LIST) redraw_all(h); }
        else redraw_all(h);
    }
    arrange(h);
    if (!(v = data(h))) return -1;
    if (q->mask & STATE && q->state & q->state_mask) { set_state(h, i, q->state, q->state_mask & ~(u32)0); if (!(v = data(h))) return -1; }
    tell_item(h, LVN_INSERTITEM, i, 0, 0, 0, 0);
    return i;
}
static u32 delete(u32 h, int32_t i) {
    view_t *v = data(h);
    if (i < 0 || i >= v->n) return 0;
    tell_item(h, LVN_DELETEITEM, i, 0, 0, 0, 0);
    if (!(v = data(h)) || i >= v->n) return 0;
    if (v->own) memmove(v->own + i, v->own + i + 1, (u32)(v->n - i - 1));
    else { free_item(v->it[i]); memmove(v->it + i, v->it + i + 1, (u32)(v->n - i - 1) * sizeof *v->it); }
    v->n--;
    if (v->focus == i) v->focus = -1; else if (v->focus > i) v->focus--;
    if (v->mark == i) v->mark = -1; else if (v->mark > i) v->mark--;
    if (v->pressed == i) v->pressed = -1;
    redraw_all(h);
    arrange(h);
    return 1;
}
static void empty(u32 h) {
    view_t *v = data(h);
    if (!v->n) return;
    bool silent = tell_item(h, LVN_DELETEALLITEMS, -1, 0, 0, 0, 0);
    while ((v = data(h)) && v->n) {
        if (!silent && !v->own) { tell_item(h, LVN_DELETEITEM, v->n - 1, 0, 0, 0, 0); if (!(v = data(h)) || !v->n) break; }
        v->n--;
        if (v->own) v->n = 0; else free_item(v->it[v->n]);
    }
    if (!v) return;
    v->focus = v->mark = v->pressed = -1;
    v->top = v->left = 0;
    if (kind(h) != REPORT) v->wide = 100;
    redraw_all(h);
    arrange(h);
}
static u32 set_count(u32 h, int32_t n, u32 how) {
    view_t *v = data(h);
    if (n < 0) return 0;
    if (!v->own) return 1;                      /* only a word about memory */
    uint8_t *p = plat_alloc((u32)n + 1, 8);
    if (!p) return 0;
    memset(p, 0, (u32)n + 1);
    memcpy(p, v->own, (u32)(n < v->n ? n : v->n));
    plat_free(v->own);
    v->own = p;
    v->n = n;
    if (v->focus >= n) v->focus = -1;
    if (v->mark >= n) v->mark = -1;
    if (!(how & 1)) redraw_all(h);              /* LVSICF_NOINVALIDATEALL */
    else ce_InvalidateRect(h, 0, 0);
    arrange(h);
    return 1;
}
static u32 set_item(u32 h, const lvitem_t *q) {
    view_t *v = data(h);
    const int32_t i = q->item;
    if (i < 0 || i >= v->n || v->own) return 0;
    if (q->sub && q->mask & ~(u32)(TEXT | IMAGE)) { if (q->mask & STATE && !(q->mask & (TEXT | IMAGE))) return 0; }
    if (q->mask & (TEXT | IMAGE | PARAM | INDENT)) {
        cell_t *c = wanted_cell(v, i, (u32)q->sub);
        if (!c) return 0;
        if (q->mask & TEXT) { if (!set_text(c, q->text == ~0u ? ASK : q->text ? G(const WCHAR, q->text) : NULL)) return 0; if (!q->sub) widen(h, c->text); }
        if (q->mask & IMAGE) c->image = q->image;
        if (q->mask & PARAM && !q->sub) v->it[i]->param = q->param;
        if (q->mask & INDENT) v->it[i]->indent = q->indent;
        redraw(h, i);
    }
    if (q->mask & STATE) set_state(h, i, q->state, q->state_mask);
    return 1;
}
static u32 text_to(const WCHAR *s, u32 to, int32_t cap) {
    u32 n = ce_wide_length(s);
    if (!to || cap <= 0) return 0;
    if (n > (u32)cap - 1) n = (u32)cap - 1;
    memmove(G(WCHAR, to), s, n * 2);
    G(WCHAR, to)[n] = 0;
    return n;
}
static u32 get_item(u32 h, u32 to) {
    WCHAR buf[LETTERS];
    lvitem_t *q = G(lvitem_t, to), got;
    const view_t *v = data(h);
    if (q->item < 0 || q->item >= v->n || !look(h, q->item, (u32)q->sub, q->mask & 0x1f, &got, buf)) return 0;
    if (q->mask & TEXT) {
        const cell_t *c = data(h)->own || q->mask & 0x800 ? NULL : cell(data(h), q->item, (u32)q->sub);         /* LVIF_NORECOMPUTE */
        if (c && !c->text && !q->text) q->text = 0; else text_to(G(const WCHAR, got.text), q->text, q->cap);
    }
    if (q->mask & IMAGE) q->image = got.image == -2 ? 0 : got.image;
    if (q->mask & PARAM) q->param = got.param;
    if (q->mask & INDENT) q->indent = got.indent;
    if (q->mask & STATE) q->state = got.state & q->state_mask;
    return 1;
}

/* ---- sorting ---- */

/* Merging, from pairs on. at: indexes; the program compares two items' data, or their indexes */
static void merge(u32 *at, u32 *help, u32 n, const u32 *key, u32 arg, u32 fn) {
    for (u32 w = 1; w < n; w *= 2) {
        for (u32 lo = 0; lo < n; lo += 2 * w) {
            u32 a = lo, b = lo + w < n ? lo + w : n, mid = b, hi = lo + 2 * w < n ? lo + 2 * w : n, k = lo;
            while (a < mid && b < hi) help[k++] = (int32_t)xlat_call(key ? key[at[a]] : at[a], key ? key[at[b]] : at[b], arg, 0, fn) <= 0 ? at[a++] : at[b++];
            while (a < mid) help[k++] = at[a++];
            while (b < hi) help[k++] = at[b++];
        }
        memcpy(at, help, n * sizeof *at);
    }
}
static u32 sort(u32 h, u32 arg, u32 fn, bool by_index) {
    view_t *v = data(h);
    const u32 n = (u32)v->n;
    if (v->own || !fn) return 0;
    u32 *m = plat_alloc(n * 12 + 4, 8);
    if (!m) return 0;
    for (u32 i = 0; i < n; i++) { m[i] = i; m[2 * n + i] = v->it[i]->param; }
    merge(m, m + n, n, by_index ? NULL : m + 2 * n, arg, fn);
    if ((v = data(h)) && (u32)v->n == n) {
        item_t **new = (item_t **)(void *)(m + n);
        for (u32 i = 0; i < n; i++) new[i] = v->it[m[i]];
        memcpy(v->it, new, n * sizeof *new);
        v->focus = v->mark = -1;
        for (u32 i = 0; i < n; i++) { if (v->it[i]->state & FOCUSED) v->focus = v->mark = (int32_t)i; v->it[i]->x = NOWHERE; }
        redraw_all(h);
    }
    plat_free(m);
    return 1;
}

/* ---- looking for one ---- */

typedef struct { u32 flags, text, param; point_t at; u32 key; } find_t;         /* a LVFINDINFO */
static int32_t find(u32 h, int32_t from, const find_t *f) {
    view_t *v = data(h);
    enum { BY_PARAM = 1, BY_STRING = 2, PARTIAL = 8, WRAP = 0x20 };
    if (v->own) {
        struct { nmhdr_t n; int32_t start; find_t f; } d = { .start = from + 1, .f = *f };
        return (int32_t)control_tell(h, LVN_ODFINDITEM, &d.n);
    }
    const WCHAR *s = f->flags & (BY_STRING | PARTIAL) && f->text ? G(const WCHAR, f->text) : NULL;
    const u32 n = s && f->flags & PARTIAL ? ce_wide_length(s) : ~0u;
    int32_t start = from < -1 ? 0 : from + 1, all = f->flags & WRAP ? v->n : v->n - start;
    for (int32_t k = 0; k < all && (v = data(h)); k++) {
        int32_t i = (start + k) % v->n;
        if (f->flags & BY_PARAM) { if (v->it[i]->param == f->param) return i; continue; }
        WCHAR buf[LETTERS];
        lvitem_t q;
        if (!s || !look(h, i, 0, TEXT, &q, buf)) return -1;
        if (!ce_wide_compare(G(const WCHAR, q.text), s, n)) return i;
    }
    return -1;
}
static int32_t next(u32 h, int32_t from, u32 how) {
    enum { ABOVE = 0x100, BELOW = 0x200, TOLEFT = 0x400, TORIGHT = 0x800 };
    const view_t *v = data(h);
    const u32 want = how & 15, k = kind(h);
    int32_t step = 1;
    if (how & (ABOVE | BELOW)) step = k == ICON || k == SMALL ? per_row(h) : 1;
    else if (how & (TOLEFT | TORIGHT)) step = k == LIST ? lines(h) : k == REPORT ? v->n + 1 : 1;
    if (how & (ABOVE | TOLEFT)) step = -step;
    for (int32_t i = from < -1 ? step : from + step; i >= 0 && i < v->n; i += step) if ((state_of(v, i) & want) == want) return i;
    return -1;
}
static void letter(u32 h, u32 c) {              /* the letters of a name, typed one after the other */
    view_t *v = data(h);
    u32 t = plat_ticks();
    if (t - v->find_at > WAIT_FIND) v->find_n = 0;
    if (c < ' ' || (c == ' ' && !v->find_n) || !v->n) return;
    v->find_at = t;
    if (v->find_n < 31) v->find[v->find_n++] = (WCHAR)c;
    v->find[v->find_n] = 0;
    bool same = true;
    for (u32 k = 1; k < v->find_n; k++) same &= v->find[k] == v->find[0];
    if (same) v->find[1] = 0;                   /* the same letter again: the next one with it */
    find_t f = { .flags = 2 | 8 | 0x20, .text = P(v->find) };
    int32_t i = find(h, same ? v->focus : v->focus - 1, &f);
    if ((v = data(h))) { if (same) v->find[1] = (WCHAR)c; if (i >= 0) go(h, i, false); }
}

/* ---- a name is edited ---- */

static u32 edit(u32 h, int32_t i) {
    view_t *v = data(h);
    WCHAR buf[LETTERS];
    struct { nmhdr_t n; lvitem_t i; } d;
    ce_KillTimer(h, TIMER_EDIT);
    if (i < 0 || i >= v->n || !(window_of(h)->style & LVS_EDITLABELS)) return 0;
    into_view(h, i);
    if (!look(h, i, 0, TEXT | IMAGE | STATE | INDENT, &d.i, buf)) return 0;
    u32 hdc = dc_of(h);
    parts_t p = parts_of(h, hdc, i, 0, &d.i);
    ce_ReleaseDC(h, hdc);
    rect_t r = { p.label.l, p.label.t, p.label.r + 24, p.label.b }, in = inside(h);
    if (kind(h) != ICON) { r.t--; r.b++; }
    if (r.r > in.r) r.r = in.r;
    if (r.r < r.l + 40) r.r = r.l + 40;
    v = data(h);
    v->edited = i;
    u32 e = label_edit(h, &r, G(const WCHAR, d.i.text), v->font);
    if (!(v = data(h)) || !e) return 0;
    v->edit = e;
    if (control_tell(h, LVN_BEGINLABELEDIT, &d.n)) { if (data(h)) data(h)->edit = 0; if (gwe_get(e, OBJ_WINDOW)) ce_DestroyWindow(e); return 0; }
    redraw(h, i);
    return gwe_get(e, OBJ_WINDOW) ? e : 0;
}
static void edited(u32 h, bool good) {
    view_t *v = data(h);
    const u32 e = v->edit;
    const int32_t i = v->edited;
    WCHAR s[LETTERS];
    if (!e) return;
    ce_GetWindowTextW(e, P(s), LETTERS);
    v->edit = 0;
    struct { nmhdr_t n; lvitem_t i; } d = { .i = { TEXT, i, 0, 0, 0, good ? P(s) : 0, LETTERS, 0, param_of(v, i), 0 } };
    bool had = focus && focus->h == e;
    u32 r = control_tell(h, LVN_ENDLABELEDIT, &d.n);
    if ((v = data(h)) && good && r && i < v->n && !v->own) {
        if (v->it[i]->c.text == ASK) { d.i.text = P(s); control_tell(h, LVN_SETDISPINFO, &d.n); } else { set_text(&v->it[i]->c, s); widen(h, s); }
    }
    if (gwe_get(e, OBJ_WINDOW)) ce_DestroyWindow(e);
    if (!data(h)) return;
    if (had) ce_SetFocus(h);
    redraw(h, i);
}

/* ---- columns ---- */

static bool need_header(u32 h) {
    view_t *v = data(h);
    if (v->header) return true;
    const window_t *w = window_of(h);
    u32 e = ce_CreateWindowExW(0, P(u"SysHeader32"), 0, WS_CHILD | (w->style & LVS_NOSORTHEADER ? 0 : 2) | (w->style & LVS_NOCOLUMNHEADER ? 8 : 0), 0, 0, 0, 0, h, 0, 0, 0);
    if (!(v = data(h)) || !e) return false;
    v->header = e;
    if (v->font) gwe_send(e, WM_SETFONT, v->font, 0);
    if (v->images[1]) gwe_send(e, HDM_SETIMAGELIST, 0, v->images[1]);
    place_header(h);
    return data(h);
}
typedef struct { u32 mask; int32_t cx; u32 text, bitmap; int32_t cap; u32 fmt, param; int32_t image, order; } hditem_t;
static hditem_t as_heading(const lvcolumn_t *c) {
    hditem_t q = { .cx = c->cx, .text = c->text, .cap = c->cap, .fmt = c->fmt | (c->mask & 4 ? 0x4000 : 0), .image = c->image, .order = c->order, .param = (u32)c->sub };
    q.mask = (c->mask & 2 ? 1 : 0) | (c->mask & 4 ? 2 : 0) | (c->mask & 1 ? 4 : 0) | (c->mask & 8 ? 8 : 0) | (c->mask & 0x10 ? 0x20 : 0) | (c->mask & 0x20 ? 0x80 : 0);
    if (c->mask & 0x10) q.fmt |= 0x800;         /* HDF_IMAGE */
    return q;
}
static u32 insert_column(u32 h, u32 at, const lvcolumn_t *c) {
    if (!need_header(h)) return ~0u;
    hditem_t q = as_heading(c);
    view_t *v = data(h);
    if (!(c->mask & 2)) { q.mask |= 1; q.cx = 10; }
    u32 i = gwe_send(v->header, HDM_INSERTITEM, at, P(&q)), n;
    if (!(v = data(h)) || i == ~0u) return i;
    header_items(v->header, &n);
    if (i + 1 < n && !v->own) for (int32_t k = 0; k < v->n; k++) {              /* what stood there moves on */
        item_t *t = v->it[k];
        if (i > t->n_more) continue;
        if (!wanted_cell(v, k, t->n_more + 1)) break;
        if (i) { memmove(t->more + i, t->more + i - 1, (t->n_more - i) * sizeof *t->more); t->more[i - 1] = (cell_t){ NULL, -2 }; }
        else { memmove(t->more + 1, t->more, (t->n_more - 1) * sizeof *t->more); t->more[0] = t->c; t->c = (cell_t){ NULL, 0 }; }
    }
    redraw_all(h);
    arrange(h);
    return i;
}
static u32 delete_column(u32 h, u32 i) {
    view_t *v = data(h);
    if (!v->header || !gwe_send(v->header, HDM_DELETEITEM, i, 0)) return 0;
    if (!v->own) for (int32_t k = 0; k < v->n; k++) {
        item_t *t = v->it[k];
        if (i > t->n_more) continue;
        set_text(i ? &t->more[i - 1] : &t->c, NULL);
        if (!i) t->c = t->n_more ? t->more[0] : (cell_t){ NULL, 0 };
        if (t->n_more) { u32 at = i ? i - 1 : 0; memmove(t->more + at, t->more + at + 1, (t->n_more - at - 1) * sizeof *t->more); t->n_more--; }
    }
    redraw_all(h);
    arrange(h);
    return 1;
}
static u32 set_width(u32 h, u32 i, int32_t cx) {
    view_t *v = data(h);
    u32 n = 0;
    if (kind(h) != REPORT) { if (cx <= 0) return 0; v->wide = cx; redraw_all(h); arrange(h); return 1; }
    const heading_t *it = v->header ? header_items(v->header, &n) : NULL;
    if (i >= n) return 0;
    if (cx < 0) {                               /* LVSCW_AUTOSIZE, and with the heading */
        const bool head = cx == -2;
        u32 hdc = dc_of(h);
        cx = head ? control_width(hdc, it[i].text) + 16 : 0;
        for (int32_t k = 0; k < v->n && k < 1000; k++) {
            WCHAR buf[LETTERS];
            lvitem_t q;
            if (!look(h, k, i, TEXT | IMAGE | INDENT, &q, buf)) break;
            parts_t p = parts_of(h, hdc, k, i, &q);
            const WCHAR *s = G(const WCHAR, q.text);
            int32_t w = p.label.l - p.all.l + gdi_text_width(gdi_dc(hdc), s, ce_wide_length(s)) + 12;
            if (w > cx) cx = w;
        }
        if (!data(h)) return 0;
        ce_ReleaseDC(h, hdc);
        if (head && i + 1 == n) { int32_t rest = inside(h).r - header_rect(data(h)->header, i).l; if (rest > cx) cx = rest; }           /* the last one takes the rest */
    }
    hditem_t q = { .mask = 1, .cx = cx };
    gwe_send(data(h)->header, HDM_SETITEM, i, P(&q));
    return data(h) != NULL;                     /* HDN_ITEMCHANGED has done the rest */
}
static u32 headed(u32 h, u32 l) {               /* the headings' own messages: the program hears them too */
    const struct { nmhdr_t n; int32_t item, button; } *n = G(const __typeof__(*n), l);
    view_t *v = data(h);
    const int32_t code = n->n.code, i = n->item;
    window_t *w = window_of(h);
    if (n->n.from != v->header) return 0;
    if (code == -325) set_width(h, (u32)i, -1); /* HDN_DIVIDERDBLCLICK */
    else if (code == -321) { rect_t r = inside(h); r.l = header_rect(v->header, (u32)i).l - v->left; if (!v->quiet) ce_InvalidateRect(h, P(&r), 0); arrange(h); }              /* ITEMCHANGED */
    else if (code == -322) { v->px = v->py = 0; tell_item(h, LVN_COLUMNCLICK, -1, (u32)i, 0, 0, 0); }
    if (!data(h)) return 0;
    return w->parent && w->parent != desktop ? gwe_send(w->parent->h, WM_NOTIFY, n->n.id, l) : 0;
}

/* ---- keys and mouse ---- */

static void activate(u32 h, int32_t i) { if (i >= 0) tell_item(h, LVN_ITEMACTIVATE, i, 0, 0, 0, 0); }
static void key(u32 h, u32 vk) {
    struct { nmhdr_t n; u32 vk, flags; } k = { .vk = vk };
    control_tell(h, LVN_KEYDOWN, &k.n);
    view_t *v = data(h);
    if (!v) return;
    const u32 kd = kind(h);
    const int32_t last = v->n - 1, row = kd == LIST ? lines(h) : kd == REPORT ? 0 : per_row(h);
    int32_t i = v->focus, page = lines(h) - 1;
    if (kd == ICON) page = (inside(h).b / v->sy) * row; else if (kd == SMALL) page *= row;
    if (page < 1) page = 1;
    switch (vk) {
    case VK_UP: i -= kd == ICON || kd == SMALL ? row : 1; if (i < 0) i = v->focus; break;
    case VK_DOWN: i += kd == ICON || kd == SMALL ? row : 1; if (i > last) i = kd == ICON || kd == SMALL ? v->focus : last; break;
    case VK_LEFT: if (kd == REPORT) { scroll_to(h, v->top, v->left - 16); return; } i -= kd == LIST ? row : 1; if (i < 0) i = v->focus; break;
    case VK_RIGHT: if (kd == REPORT) { scroll_to(h, v->top, v->left + 16); return; } i += kd == LIST ? row : 1; if (i > last) i = kd == LIST && v->focus / row < last / row ? last : v->focus; break;
    case VK_PRIOR: i = kd == REPORT && i > v->top ? v->top : i - page; break;
    case VK_NEXT: i = kd == REPORT && i < v->top + page ? v->top + page : i + page; break;
    case VK_HOME: i = 0; break;
    case VK_END: i = last; break;
    case VK_SPACE:
        if (i < 0) return;
        if (gwe_key_down(VK_CONTROL)) set_state(h, i, ~state_of(v, i), SELECTED);
        else if (checks(v) && v->ex & EX_CHECKBOXES) toggle_check(h, i);
        else set_state(h, i, SELECTED, SELECTED);
        return;
    case VK_RETURN: if (!control_tell(h, NM_RETURN, NULL) && data(h)) activate(h, data(h)->focus); return;
    case 0x71: edit(h, i); return;              /* F2 */
    default: return;
    }
    if (!v->n) return;
    i = i < 0 ? 0 : i > last ? last : i;
    if (i != v->focus || !(state_of(v, i) & SELECTED)) go(h, i, false);
}
static u32 tell_click(u32 h, int32_t code, int32_t i, u32 sub, int32_t x, int32_t y) { view_t *v = data(h); v->px = x; v->py = y; return tell_item(h, code, i, sub, 0, 0, 0); }
static void press(u32 h, u32 message, int32_t x, int32_t y) {
    u32 flags, sub, ce_SHRecognizeGesture(u32 info);
    view_t *v = data(h);
    const bool right = message == WM_RBUTTONDOWN;
    if (v->edit) { edited(h, true); if (!(v = data(h))) return; }
    ce_KillTimer(h, TIMER_EDIT);
    const bool had = focus && focus->h == h;
    int32_t i = hit(h, x, y, &flags, &sub);
    if (!data(h)) return;
    if (!had) { ce_SetFocus(h); if (!(v = data(h))) return; }
    v = data(h);
    v->px = x;
    v->py = y;
    v->pressed = -1;
    v->slow = false;
    if (i < 0 || !(flags & ON_ITEM)) { if (!gwe_key_down(VK_CONTROL) && !gwe_key_down(VK_SHIFT) && !set_all(h, 0, SELECTED)) return; }
    else if (flags == ON_STATE && v->ex & EX_CHECKBOXES && !right) { toggle_check(h, i); return; }
    else {
        v->was_on = state_of(v, i) & SELECTED;
        v->slow = v->was_on && had && v->focus == i && flags == ON_LABEL && !sub;
        if (!v->was_on || gwe_key_down(VK_CONTROL) || gwe_key_down(VK_SHIFT)) { v->was_on = false; go(h, i, true); }           /* else it may be dragged, or the others go off later */
        else set_state(h, i, FOCUSED, FOCUSED);
    }
    if (!(v = data(h))) return;
    v->pressed = i;
    if (shell_bar && !right) {                  /* a Pocket PC's: held for a moment, it is the right button */
        struct { u32 size, h; point_t at; u32 flags; } g = { 20, h, { x, y }, 2 };
        if (ce_SHRecognizeGesture(P(&g))) { if (data(h)) data(h)->pressed = -1; return; }
        if (!data(h)) return;
    }
    ce_SetCapture(h);
}
static void release(u32 h, bool right, int32_t x, int32_t y) {
    view_t *v = data(h);
    const int32_t i = v->pressed;
    const bool was = capture && capture->h == h;
    u32 flags, sub;
    if (!was) return;
    v->pressed = -1;
    ce_ReleaseCapture();
    if (!data(h)) return;
    int32_t at = hit(h, x, y, &flags, &sub);
    if (!(v = data(h))) return;
    if (i >= 0 && at == i && v->was_on && !right && !only(h, i, i)) return;     /* it is the only one now */
    if (right) {
        if (!tell_click(h, NM_RCLICK, at, sub, x, y) && (v = data(h))) gwe_send(h, 0x7b, h, two_words(window_of(h)->client.l + x, window_of(h)->client.t + y));      /* WM_CONTEXTMENU */
        return;
    }
    tell_click(h, NM_CLICK, at, sub, x, y);
    if (!(v = data(h)) || at < 0 || at != i) return;
    if (v->ex & EX_ONECLICK) activate(h, i);
    else if (v->slow && window_of(h)->style & LVS_EDITLABELS) ce_SetTimer(h, TIMER_EDIT, WAIT_EDIT, 0);
}
static void drag(u32 h, int32_t x, int32_t y) {
    view_t *v = data(h);
    if (v->pressed < 0 || (x - v->px) * (x - v->px) + (y - v->py) * (y - v->py) < 25) return;
    int32_t i = v->pressed;
    v->pressed = -1;
    v->was_on = false;
    ce_ReleaseCapture();
    if (data(h)) tell_item(h, LVN_BEGINDRAG, i, 0, 0, 0, 0);    /* where it was pressed is in px, py */
}
static void wheel(u32 h, u32 bar, u32 code) {   /* WM_VSCROLL, WM_HSCROLL */
    const view_t *v = data(h);
    const u32 k = kind(h);
    int32_t pos = bar == SB_VERT ? v->top : v->left, line = k == REPORT ? bar == SB_VERT ? 1 : 16 : k == LIST ? 1 : 16;
    scrollinfo_t s = { sizeof s, SIF_ALL, 0, 0, 0, 0, 0 };
    ce_GetScrollInfo(h, bar, P(&s));
    switch (code & 0xffff) {
    case SB_LINEUP: pos -= line; break;
    case SB_LINEDOWN: pos += line; break;
    case SB_PAGEUP: pos -= (int32_t)s.page > 1 ? (int32_t)s.page : 1; break;
    case SB_PAGEDOWN: pos += (int32_t)s.page > 1 ? (int32_t)s.page : 1; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: pos = s.track; break;
    case SB_TOP: pos = 0; break;
    case SB_BOTTOM: pos = s.max; break;
    default: return;
    }
    if (bar == SB_VERT) scroll_to(h, pos, v->left); else scroll_to(h, v->top, pos);
}

/* ---- the window procedure ---- */

static void new_view(u32 h) {                   /* its style has changed */
    view_t *v = data(h);
    v->top = v->left = 0;
    if (kind(h) == REPORT && !need_header(h)) return;
    measure(h);
    if (!data(h)) return;
    place_header(h);
    control_redraw(h);
    arrange(h);
    if ((v = data(h)) && v->focus >= 0) into_view(h, v->focus);
}
static u32 rect_part(u32 h, int32_t i, u32 sub, u32 what, rect_t *to) {
    parts_t p;
    if (!parts(h, i, sub, &p)) return 0;
    *to = what == 1 ? p.icon : what == 2 ? p.label : sub ? p.all : bounds(h, i);
    if (kind(h) == ICON && !sub && what != 1 && what != 2) rect_or(to, &p.icon, &p.label);
    else if (what == 3 && kind(h) != ICON) { to->l = p.icon.l; to->r = p.label.r; }             /* LVIR_SELECTBOUNDS */
    else if (what == 0 && !sub && kind(h) != REPORT) to->r = p.label.r;
    return 1;
}
u32 listview_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    view_t *v = data(h);
    if (!v && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t i = (int32_t)wparam, x = (int16_t)lparam, y = (int16_t)(lparam >> 16);
    u32 was, sub, flags;
    switch (message) {
    case WM_CREATE:
        if (!(v = control_new(h, sizeof *v))) return ~0u;
        v->focus = v->mark = v->pressed = -1;
        v->back = ce_GetSysColor(COLOR_WINDOW);
        v->text = v->text_back = CLR_DEFAULT;
        if (owned(h)) { if (!(v->own = plat_alloc(8, 8))) return ~0u; }
        if (kind(h) == REPORT) need_header(h);
        measure(h);
        return data(h) ? 0 : ~0u;
    case WM_DESTROY: v->quiet = true; empty(h); return 0;
    case WM_NCDESTROY:
        if (v->it) plat_free(v->it);
        if (v->own) plat_free(v->own);
        if (!(window_of(h)->style & LVS_SHAREIMAGELISTS)) for (u32 k = 0; k < 3; k++) if (v->images[k] && images_size(v->images[k], (int32_t[1]){ 0 }, (int32_t[1]){ 0 })) ce_ImageList_Destroy(v->images[k]);
        control_free(h);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, draw); return 0;
    case WM_SIZE:
        if (v->busy) return 0;
        place_header(h);
        if (kind(h) != REPORT) redraw_all(h);
        arrange(h);
        return 0;
    case WM_STYLECHANGED: { const u32 *s = G(const u32, lparam); if (wparam == (u32)-16 && (s[0] ^ s[1]) & (3 | LVS_NOCOLUMNHEADER)) new_view(h); return 0; }    /* GWL_STYLE */
    case WM_SETFONT: v->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; v->sy = 0; if (v->header) gwe_send(v->header, WM_SETFONT, wparam, 0); measure(h); place_header(h); arrange(h); redraw_all(h); return 0;
    case WM_GETFONT: return control_font(v->font);
    case WM_SETREDRAW: v->quiet = !wparam; if (wparam) { redraw_all(h); arrange(h); } return 0;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        if (message == WM_KILLFOCUS) ce_KillTimer(h, TIMER_EDIT);
        if (v->own || v->n) for (int32_t k = 0, n = v->n; k < n; k++) if (state_of(v, k) & (SELECTED | FOCUSED)) redraw(h, k);
        control_tell(h, message == WM_SETFOCUS ? NM_SETFOCUS : NM_KILLFOCUS, NULL);
        return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_KEYDOWN: key(h, wparam); return 0;
    case WM_CHAR: if (wparam != ' ' || v->find_n) letter(h, wparam); return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: press(h, message, x, y); return 0;
    case WM_LBUTTONUP: release(h, false, x, y); return 0;
    case WM_RBUTTONUP: release(h, true, x, y); return 0;
    case WM_LBUTTONDBLCLK: {
        int32_t at = hit(h, x, y, &flags, &sub);
        ce_KillTimer(h, TIMER_EDIT);
        if (!data(h)) return 0;
        if (flags == ON_STATE && v->ex & EX_CHECKBOXES) { toggle_check(h, at); return 0; }
        tell_click(h, NM_DBLCLK, at, sub, x, y);
        if (at >= 0 && data(h) && !(data(h)->ex & EX_ONECLICK)) activate(h, at);
        return 0;
    }
    case WM_MOUSEMOVE: if (capture && capture->h == h) drag(h, x, y); return 0;
    case WM_CAPTURECHANGED: v->pressed = -1; return 0;
    case WM_MOUSEWHEEL: { int32_t n = (int16_t)(wparam >> 16) / 120; if (kind(h) == LIST) scroll_to(h, v->top, v->left - n); else scroll_to(h, v->top - n * (kind(h) == REPORT ? 3 : 32), v->left); return 0; }
    case WM_VSCROLL: wheel(h, SB_VERT, wparam); return 0;
    case WM_HSCROLL: wheel(h, SB_HORZ, wparam); return 0;
    case WM_TIMER: if (wparam == TIMER_EDIT) { ce_KillTimer(h, TIMER_EDIT); edit(h, v->focus); } return 0;
    case WM_NOTIFY: return headed(h, lparam);
    case LABEL_DONE: edited(h, wparam); return 0;
    case WM_COMMAND: return window_of(h)->parent != desktop && lparam == v->edit ? gwe_send(window_of(h)->parent->h, message, wparam, lparam) : 0;

    case LVM_GETBKCOLOR: return v->back;
    case LVM_SETBKCOLOR: v->back = lparam; redraw_all(h); return 1;
    case LVM_GETTEXTCOLOR: return v->text == CLR_DEFAULT ? ce_GetSysColor(COLOR_WINDOWTEXT) : v->text;
    case LVM_SETTEXTCOLOR: v->text = lparam; redraw_all(h); return 1;
    case LVM_GETTEXTBKCOLOR: return v->text_back == CLR_DEFAULT ? v->back : v->text_back;
    case LVM_SETTEXTBKCOLOR: v->text_back = lparam; redraw_all(h); return 1;
    case LVM_GETIMAGELIST: return wparam < 3 ? v->images[wparam] : 0;
    case LVM_SETIMAGELIST:
        if (wparam > 2) return 0;
        was = v->images[wparam];
        v->images[wparam] = lparam;
        if (!wparam) v->sx = v->sy = 0;
        if (wparam == 1 && v->header) gwe_send(v->header, HDM_SETIMAGELIST, 0, lparam);
        measure(h);
        redraw_all(h);
        arrange(h);
        return was;
    case LVM_GETITEMCOUNT: return (u32)v->n;
    case LVM_SETITEMCOUNT: return set_count(h, i, lparam);
    case LVM_INSERTITEM: return (u32)insert(h, G(const lvitem_t, lparam));
    case LVM_DELETEITEM: return delete(h, i);
    case LVM_DELETEALLITEMS: empty(h); return 1;
    case LVM_GETITEM: return get_item(h, lparam);
    case LVM_SETITEM: return set_item(h, G(const lvitem_t, lparam));
    case LVM_GETITEMTEXT: {
        lvitem_t *q = G(lvitem_t, lparam), got;
        WCHAR buf[LETTERS];
        return look(h, i, (u32)q->sub, TEXT, &got, buf) ? text_to(G(const WCHAR, got.text), q->text, q->cap) : 0;
    }
    case LVM_SETITEMTEXT: { lvitem_t q = *G(const lvitem_t, lparam); q.mask = TEXT; q.item = i; return set_item(h, &q); }
    case LVM_GETITEMSTATE: { lvitem_t q; WCHAR buf[LETTERS]; return look(h, i, 0, STATE, &q, buf) ? q.state & lparam : 0; }
    case LVM_SETITEMSTATE: { const lvitem_t q = *G(const lvitem_t, lparam); return i == -1 ? set_all(h, q.state, q.state_mask) : set_state(h, i, q.state, q.state_mask); }
    case LVM_GETCALLBACKMASK: return v->asks;
    case LVM_SETCALLBACKMASK: v->asks = wparam; return 1;
    case LVM_GETNEXTITEM: return (u32)next(h, i, lparam);
    case LVM_FINDITEM: { const find_t f = *G(const find_t, lparam); return (u32)find(h, i, &f); }
    case LVM_GETITEMRECT: { rect_t *r = G(rect_t, lparam); return rect_part(h, i, 0, (u32)r->l, r); }
    case LVM_GETSUBITEMRECT: { rect_t *r = G(rect_t, lparam); return kind(h) == REPORT ? rect_part(h, i, (u32)r->t, (u32)r->l, r) : 0; }
    case LVM_GETITEMPOSITION: { parts_t p; if (!parts(h, i, 0, &p)) return 0; *G(point_t, lparam) = kind(h) == ICON ? (point_t){ p.icon.l, p.icon.t } : (point_t){ p.state.l, p.all.t }; return 1; }
    case LVM_SETITEMPOSITION: case LVM_SETITEMPOSITION32:
        if (i < 0 || i >= v->n || v->own || kind(h) == REPORT || kind(h) == LIST) return 0;
        if (message == LVM_SETITEMPOSITION32) { const point_t p = *G(const point_t, lparam); v->it[i]->x = p.x; v->it[i]->y = p.y; } else { v->it[i]->x = x; v->it[i]->y = y; }
        if (kind(h) == ICON) { int32_t iw = 32, ih; images_size(v->images[0], &iw, &ih); v->it[i]->x -= (v->sx - iw) / 2; v->it[i]->y -= 2; }          /* the icon's place */
        redraw_all(h);
        arrange(h);
        return 1;
    case LVM_ARRANGE: if (!v->own) for (int32_t k = 0; k < v->n; k++) v->it[k]->x = NOWHERE; redraw_all(h); arrange(h); return 1;
    case LVM_HITTEST: case LVM_SUBITEMHITTEST: {
        struct { point_t at; u32 flags; int32_t item, sub; } *q = G(void, lparam);
        int32_t at = hit(h, q->at.x, q->at.y, &flags, &sub);
        if (message == LVM_HITTEST && sub && data(h) && !(data(h)->ex & EX_FULLROW)) { at = -1; flags = 1; }
        q->flags = flags;
        q->item = at;
        if (message == LVM_SUBITEMHITTEST) q->sub = (int32_t)sub;
        return (u32)at;
    }
    case LVM_ENSUREVISIBLE: if (i < 0 || i >= v->n) return 0; into_view(h, i); return 1;
    case LVM_SCROLL: { int32_t dx = i, dy = (int32_t)lparam; if (kind(h) == REPORT) dy /= v->line; else if (kind(h) == LIST) { dx = dx / v->wide; dy = 0; } scroll_to(h, v->top + dy, v->left + dx); return 1; }
    case LVM_REDRAWITEMS: for (int32_t k = i < 0 ? 0 : i; k <= (int32_t)lparam && k < v->n; k++) redraw(h, k); return 1;
    case LVM_UPDATE: redraw(h, i); arrange(h); return 1;
    case LVM_EDITLABEL: if (i == -1) { if (v->edit) edited(h, false); return 0; } ce_SetFocus(h); return edit(h, i);
    case LVM_GETEDITCONTROL: return v->edit;
    case LVM_GETHEADER: return v->header;
    case LVM_INSERTCOLUMN: { const lvcolumn_t c = *G(const lvcolumn_t, lparam); return insert_column(h, wparam, &c); }
    case LVM_DELETECOLUMN: return delete_column(h, wparam);
    case LVM_GETCOLUMN: case LVM_SETCOLUMN: {
        lvcolumn_t *c = G(lvcolumn_t, lparam);
        if (!v->header) return 0;
        hditem_t q = as_heading(c);
        if (message == LVM_SETCOLUMN) {
            u32 n;
            const heading_t *it = header_items(v->header, &n);
            if (c->mask & 1 && wparam < n && it[wparam].text) q.fmt |= 0x4000;
            u32 r = gwe_send(v->header, HDM_SETITEM, wparam, P(&q));
            redraw_all(h);
            return r;
        }
        if (!gwe_send(v->header, HDM_GETITEM, wparam, P(&q))) return 0;
        if (c->mask & 1) c->fmt = q.fmt & ~0x4000u;
        if (c->mask & 2) c->cx = q.cx;
        if (c->mask & 8) c->sub = (int32_t)q.param;
        if (c->mask & 0x10) c->image = q.image;
        if (c->mask & 0x20) c->order = q.order;
        return 1;
    }
    case LVM_GETCOLUMNWIDTH: { u32 n = 0; const heading_t *it = v->header ? header_items(v->header, &n) : NULL; return kind(h) != REPORT ? (u32)v->wide : wparam < n ? (u32)it[wparam].cx : 0; }
    case LVM_SETCOLUMNWIDTH: return set_width(h, wparam, (int16_t)lparam);
    case LVM_SETCOLUMNORDERARRAY: case LVM_GETCOLUMNORDERARRAY: { u32 r = v->header ? gwe_send(v->header, message == LVM_SETCOLUMNORDERARRAY ? HDM_SETORDERARRAY : HDM_GETORDERARRAY, wparam, lparam) : 0; redraw_all(h); return r; }
    case LVM_GETVIEWRECT: *G(rect_t, lparam) = kind(h) == REPORT ? (rect_t){ -v->left, inside(h).t, v->view_w - v->left, inside(h).t + v->n * v->line } : (rect_t){ -v->left, -v->top, v->view_w - v->left, v->view_h - v->top }; return 1;
    case LVM_GETTOPINDEX: return kind(h) == REPORT ? (u32)v->top : kind(h) == LIST ? (u32)(v->left * lines(h)) : 0;
    case LVM_GETCOUNTPERPAGE: return kind(h) == REPORT ? (u32)lines(h) : kind(h) == LIST ? (u32)(lines(h) * (inside(h).r / v->wide < 1 ? 1 : inside(h).r / v->wide)) : (u32)v->n;
    case LVM_GETORIGIN: if (kind(h) == REPORT || kind(h) == LIST) return 0; *G(point_t, lparam) = (point_t){ v->left, v->top }; return 1;
    case LVM_SORTITEMS: return sort(h, wparam, lparam, false);
    case LVM_SORTITEMSEX: return sort(h, wparam, lparam, true);
    case LVM_GETSELECTEDCOUNT: { u32 n = 0; for (int32_t k = 0; k < v->n; k++) n += (state_of(v, k) & SELECTED) != 0; return n; }
    case LVM_GETSELECTIONMARK: return (u32)v->mark;
    case LVM_SETSELECTIONMARK: was = (u32)v->mark; v->mark = (int32_t)lparam < v->n ? (int32_t)lparam : -1; return was;
    case LVM_GETITEMSPACING: return wparam ? two_words(v->wide, v->line) : two_words(v->sx, v->sy);
    case LVM_SETICONSPACING: was = two_words(v->sx, v->sy); if (x > 0) v->sx = x; if (y > 0) v->sy = y; if (x < 0 || y < 0) v->sx = v->sy = 0; measure(h); redraw_all(h); arrange(h); return was;
    case LVM_SETEXTENDEDSTYLE:
        was = v->ex;
        v->ex = wparam ? (was & ~wparam) | (lparam & wparam) : lparam;
        if (~was & v->ex & EX_CHECKBOXES && !v->own) for (int32_t k = 0; k < v->n; k++) if (!(v->it[k]->state & CHECK)) v->it[k]->state |= 0x1000;
        if (was & ~v->ex & EX_CHECKBOXES && !v->own) for (int32_t k = 0; k < v->n; k++) v->it[k]->state &= ~(u32)CHECK;
        measure(h);
        redraw_all(h);
        arrange(h);
        return was;
    case LVM_GETEXTENDEDSTYLE: return v->ex;
    case LVM_GETSTRINGWIDTH: { u32 hdc = dc_of(h); const WCHAR *s = G(const WCHAR, lparam); u32 n = (u32)gdi_text_width(gdi_dc(hdc), s, ce_wide_length(s)); ce_ReleaseDC(h, hdc); return n; }
    case LVM_GETISEARCHSTRING: { u32 n = plat_ticks() - v->find_at > WAIT_FIND ? 0 : v->find_n; if (lparam && n) text_to(v->find, lparam, (int32_t)n + 1); return n; }
    case LVM_APPROXIMATEVIEWRECT: {
        int32_t n = i < 0 ? v->n : i, w = 0, hh = 0;
        if (kind(h) == REPORT) { w = v->view_w; hh = inside(h).t + n * v->line; } else if (kind(h) == LIST) { int32_t k = lines(h); w = (n + k - 1) / k * v->wide; hh = k * v->line; }
        else { int32_t k = per_row(h), cx = kind(h) == ICON ? v->sx : v->wide, cy = kind(h) == ICON ? v->sy : v->line; w = (n < k ? n : k) * cx; hh = (n + k - 1) / k * cy; }
        return two_words(w, hh);
    }
    default: return common_proc(h, message, wparam, lparam);
    }
}
