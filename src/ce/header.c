/*
 * pico-pxa: the headings of columns, SysHeader32: a control of its own, and the top of a list view
 * (listview.c), which looks here for its columns' widths.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { HDS_BUTTONS = 2, HDS_HIDDEN = 8, HDN_ITEMCHANGING = -320, HDN_ITEMCHANGED = -321, HDN_ITEMCLICK = -322, HDN_ITEMDBLCLICK = -323, HDN_DIVIDERDBLCLICK = -325, HDN_BEGINTRACK = -326, HDN_ENDTRACK = -327 };
enum { HHT_NOWHERE = 1, HHT_ONHEADER = 2, HHT_ONDIVIDER = 4, HHT_ONDIVOPEN = 8, NEAR = 4, GAP = 5 };
typedef struct { heading_t *it; u32 n, room, font, images; int32_t held, track, from, was; bool in; } header_t;     /* held: a button; track: an edge that moves */
typedef struct { u32 mask; int32_t cx; u32 text, bitmap; int32_t cap; u32 fmt, param; int32_t image, order; } hditem_t;    /* a HDITEM */
typedef struct { nmhdr_t n; int32_t item, button; u32 what; } nmheader_t;

heading_t *header_items(u32 h, u32 *n) { header_t *d = control_data(h); *n = d ? d->n : 0; return d ? d->it : NULL; }
u32 header_at(u32 h, u32 place) {
    const header_t *d = control_data(h);
    for (u32 i = 0; d && i < d->n; i++) if (d->it[i].pos == place) return i;
    return 0;
}
rect_t header_rect(u32 h, u32 i) {
    const header_t *d = control_data(h);
    if (!d) return (rect_t){ 0 };               /* the program took it away */
    rect_t r = control_rect(window_of(h));
    if (i < d->n) for (u32 k = 0; k < d->n; k++) if (d->it[k].pos < d->it[i].pos) r.l += d->it[k].cx;
    r.r = r.l + (i < d->n ? d->it[i].cx : 0);
    return r;
}
int32_t header_width(u32 h) { const header_t *d = control_data(h); int32_t n = 0; for (u32 i = 0; d && i < d->n; i++) n += d->it[i].cx; return n; }
int32_t header_height(u32 h) {
    const header_t *d = control_data(h);
    if (!d || window_of(h)->style & HDS_HIDDEN) return 0;
    u32 hdc = ce_GetDC(h);
    if (d->font) ce_SelectObject(hdc, d->font);
    int32_t n = gdi_text_height(gdi_dc(hdc)) + 5;
    ce_ReleaseDC(h, hdc);
    return n;
}

static u32 tell(u32 h, int32_t code, int32_t i, u32 mask) {
    const header_t *d = control_data(h);
    hditem_t it = { .mask = mask };
    if (i >= 0 && i < (int32_t)d->n) it = (hditem_t){ .mask = mask, .cx = d->it[i].cx, .text = P(d->it[i].text), .fmt = d->it[i].fmt, .param = d->it[i].param, .image = d->it[i].image, .order = (int32_t)d->it[i].pos };
    nmheader_t n = { .item = i, .button = 0, .what = P(&it) };
    return control_tell(h, code, &n.n);
}
static void order(header_t *d, u32 i, u32 pos) {                /* the others make room */
    u32 was = d->it[i].pos;
    if (pos >= d->n) pos = d->n - 1;
    for (u32 k = 0; k < d->n; k++) {
        u32 *p = &d->it[k].pos;
        if (*p > was && *p <= pos) --*p; else if (*p < was && *p >= pos) ++*p;
    }
    d->it[i].pos = pos;
}
static void take(header_t *d, u32 i, const hditem_t *q) {
    heading_t *it = &d->it[i];
    if (q->mask & 1) it->cx = q->cx < 0 ? 0 : q->cx;
    if (q->mask & 2) { if (it->text) plat_free(it->text); it->text = q->text ? control_copied(G(const WCHAR, q->text)) : NULL; }
    if (q->mask & 4) it->fmt = q->fmt;
    if (q->mask & 8) it->param = q->param;
    if (q->mask & 0x10) it->bitmap = q->bitmap;
    if (q->mask & 0x20) it->image = q->image;
    if (q->mask & 0x80) order(d, i, (u32)q->order);
}
static int32_t hit(u32 h, int32_t x, int32_t y, u32 *flags) {
    const header_t *d = control_data(h);
    rect_t all = control_rect(window_of(h));
    *flags = y < 0 ? 0x100 : y >= all.b ? 0x200 : x < 0 ? 0x800 : x >= all.r ? 0x400 : HHT_NOWHERE;
    if (*flags != HHT_NOWHERE) return -1;
    for (u32 k = d->n; k--; ) {
        u32 i = header_at(h, k);
        rect_t r = header_rect(h, i);
        int32_t near = r.r - r.l < 3 * NEAR ? (r.r - r.l) / 3 : NEAR;
        if (x >= r.r - near && x < r.r + (k == d->n - 1 ? NEAR : 0)) { *flags = d->it[i].cx ? HHT_ONDIVIDER : HHT_ONDIVOPEN; return (int32_t)i; }
        if (k && x >= r.l && x < r.l + near) {  /* right of the line: the one before, also if it has no width */
            i = header_at(h, k - 1);
            *flags = d->it[i].cx ? HHT_ONDIVIDER : HHT_ONDIVOPEN;
            return (int32_t)i;
        }
        if (x >= r.l && x < r.r) { *flags = HHT_ONHEADER; return (int32_t)i; }
    }
    return -1;
}

static void draw(u32 h, u32 hdc) {
    const header_t *d = control_data(h);
    const window_t *w = window_of(h);
    dc_t *c = gdi_dc(hdc);
    if (!d || !c) return;
    rect_t all = control_rect(w), rest = all;
    bool buttons = w->style & HDS_BUTTONS;
    if (d->font) ce_SelectObject(hdc, d->font);
    for (u32 i = 0; (d = control_data(h)) && i < d->n; i++) {
        rect_t r = header_rect(h, i);
        const heading_t *it = &d->it[i];
        if (r.r > rest.l) rest.l = r.r;
        if (r.r <= r.l) continue;
        bool down = d->held == (int32_t)i && d->in;
        gdi_fill(c, &r, gdi_system_color(COLOR_BTNFACE));
        ce_DrawEdge(hdc, P(&r), down ? BDR_SUNKENOUTER : buttons ? EDGE_RAISED : 4, BF_RECT);   /* 4: BDR_RAISEDINNER */
        rect_t in = { r.l + GAP, r.t + 1, r.r - GAP, r.b - 1 };
        if (down) in = rect_moved(&in, 1, 1);
        if (it->fmt & 0x8000) {                 /* HDF_OWNERDRAW */
            drawitem_t s = { 100, w->id, i, ODA_DRAWENTIRE, down ? ODS_SELECTED : 0, h, hdc, r, it->param };
            gwe_send(w->parent->h, WM_DRAWITEM, w->id, P(&s));
            if (!control_data(h) || !(c = gdi_dc(hdc))) return;
            continue;
        }
        gdi_clip_more(c, &(rect_t){ r.l + 2, r.t + 1, r.r - 2, r.b - 1 });
        int32_t iw, ih, width = control_width(hdc, it->text), x = in.l, at = (it->fmt & 3) == 1 ? in.r - width : (it->fmt & 3) == 2 ? (in.l + in.r - width) / 2 : in.l;
        const bitmap_t *b = it->fmt & 0x2000 ? gwe_get(it->bitmap, OBJ_BITMAP) : NULL;
        bool image = it->fmt & 0x800 && images_size(d->images, &iw, &ih);
        if (b) { iw = b->s.w; ih = b->s.h; }
        if (at < in.l) at = in.l;
        if (image || b) {                       /* before the text, or behind it */
            bool behind = it->fmt & 0x1000;
            if (behind) { if (at + width + GAP + iw > in.r && at > in.l) at = in.r - iw - GAP - width; x = at + width + GAP; }
            else { if ((it->fmt & 3) == 0) at += iw + GAP; x = at - iw - GAP; }
            if (image) images_draw(d->images, it->image, hdc, x, in.t + (in.b - in.t - ih) / 2, ILD_TRANSPARENT);
            else gdi_copy(c, x, in.t + (in.b - in.t - ih) / 2, iw, ih, &b->s, 0, 0);
        }
        if (it->text) {
            ce_SetTextColor(hdc, ce_GetSysColor(COLOR_BTNTEXT));
            control_text(hdc, it->text, ~0u, &(rect_t){ at, in.t, in.r, in.b }, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS, false);
        }
        gdi_clip_again(c);
    }
    if (rest.l < rest.r) { gdi_fill(c, &rest, gdi_system_color(COLOR_BTNFACE)); if (buttons) ce_DrawEdge(hdc, P(&rest), EDGE_RAISED, BF_RECT); }
}

static bool widen(u32 h, int32_t i, int32_t cx) {
    header_t *d = control_data(h);
    if (cx < 0) cx = 0;
    if (d->it[i].cx == cx) return true;
    int32_t was = d->it[i].cx;
    d->it[i].cx = cx;                           /* the owner is told the new width, and may say no */
    bool no = tell(h, HDN_ITEMCHANGING, i, 1);
    if (!(d = control_data(h)) || i >= (int32_t)d->n) return false;
    if (no) { d->it[i].cx = was; return true; }
    rect_t r = control_rect(window_of(h));
    r.l = header_rect(h, (u32)i).l;
    ce_InvalidateRect(h, P(&r), 0);
    tell(h, HDN_ITEMCHANGED, i, 1);
    return control_data(h);
}

u32 header_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    header_t *d = control_data(h);
    if (!d && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t x = (int16_t)lparam, y = (int16_t)(lparam >> 16);
    u32 flags;
    switch (message) {
    case WM_CREATE: if (!(d = control_new(h, sizeof *d))) return ~0u; d->held = d->track = -1; return 0;
    case WM_NCDESTROY:
        for (u32 i = 0; i < d->n; i++) if (d->it[i].text) plat_free(d->it[i].text);
        if (d->it) plat_free(d->it);
        control_free(h);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, draw); return 0;
    case WM_SETFONT: d->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; ce_InvalidateRect(h, 0, 0); return 0;
    case WM_GETFONT: return d->font;
    case WM_SETCURSOR: return ce_DefWindowProcW(h, message, wparam, lparam);
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        int32_t i = hit(h, x, y, &flags);
        if (i < 0) return 0;
        if (flags & (HHT_ONDIVIDER | HHT_ONDIVOPEN)) {
            if (message == WM_LBUTTONDBLCLK) { tell(h, HDN_DIVIDERDBLCLICK, i, 0); return 0; }
            if (tell(h, HDN_BEGINTRACK, i, 1) || !(d = control_data(h))) return 0;
            d->track = i;
            d->from = x;
            d->was = d->it[i].cx;
        } else {
            if (!(window_of(h)->style & HDS_BUTTONS)) return 0;
            d->held = i;
            d->in = true;
            ce_InvalidateRect(h, P(&((rect_t){ header_rect(h, (u32)i).l, 0, header_rect(h, (u32)i).r, 999 })), 0);
            if (message == WM_LBUTTONDBLCLK) { tell(h, HDN_ITEMDBLCLICK, i, 0); if (!control_data(h)) return 0; }
        }
        ce_SetCapture(h);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (d->track >= 0) widen(h, d->track, d->was + x - d->from);
        else if (d->held >= 0) {
            rect_t r = header_rect(h, (u32)d->held);
            bool in = rect_has(&r, x, y);
            if (in != d->in) { d->in = in; ce_InvalidateRect(h, P(&r), 0); }
        }
        return 0;
    case WM_LBUTTONUP: {
        int32_t held = d->held, track = d->track;
        bool in = d->in;
        d->held = d->track = -1;
        if (capture && capture->h == h) ce_ReleaseCapture();
        if (track >= 0 && control_data(h)) tell(h, HDN_ENDTRACK, track, 1);
        if (held >= 0 && control_data(h)) { ce_InvalidateRect(h, 0, 0); if (in) tell(h, HDN_ITEMCLICK, held, 0); }
        return 0;
    }
    case WM_CAPTURECHANGED: case WM_CANCELMODE: if (d->held >= 0) ce_InvalidateRect(h, 0, 0); d->held = d->track = -1; return 0;
    case WM_NCHITTEST: return window_of(h)->style & WS_DISABLED ? 0 : HTCLIENT;
    case HDM_GETITEMCOUNT: return d->n;
    case HDM_INSERTITEM: {
        const hditem_t *q = G(const hditem_t, lparam);
        u32 i = wparam > d->n ? d->n : wparam;
        heading_t *p = control_grown(d->it, d->n, &d->room, sizeof *p);
        if (!p) return ~0u;
        d->it = p;
        memmove(p + i + 1, p + i, (d->n++ - i) * sizeof *p);
        for (u32 k = 0; k < d->n; k++) if (k != i && p[k].pos >= i) p[k].pos++;
        p[i] = (heading_t){ .pos = i, .cx = 0 };
        take(d, i, q);
        if (p[i].text && !(q->mask & 4)) p[i].fmt = 0x4000;                     /* HDF_STRING */
        ce_InvalidateRect(h, 0, 0);
        return i;
    }
    case HDM_DELETEITEM: {
        if (wparam >= d->n) return 0;
        u32 pos = d->it[wparam].pos;
        if (d->it[wparam].text) plat_free(d->it[wparam].text);
        memmove(d->it + wparam, d->it + wparam + 1, (--d->n - wparam) * sizeof *d->it);
        for (u32 k = 0; k < d->n; k++) if (d->it[k].pos > pos) d->it[k].pos--;
        ce_InvalidateRect(h, 0, 0);
        return 1;
    }
    case HDM_GETITEM: {
        hditem_t *q = G(hditem_t, lparam);
        if (wparam >= d->n) return 0;
        const heading_t *it = &d->it[wparam];
        if (q->mask & 1) q->cx = it->cx;
        if (q->mask & 2 && q->text && q->cap > 0) {
            u32 n = it->text ? ce_wide_length(it->text) : 0;
            if (n > (u32)q->cap - 1) n = (u32)q->cap - 1;
            if (n) memcpy(G(WCHAR, q->text), it->text, n * 2);
            G(WCHAR, q->text)[n] = 0;
        }
        if (q->mask & 4) q->fmt = it->fmt;
        if (q->mask & 8) q->param = it->param;
        if (q->mask & 0x10) q->bitmap = it->bitmap;
        if (q->mask & 0x20) q->image = it->image;
        if (q->mask & 0x80) q->order = (int32_t)it->pos;
        return 1;
    }
    case HDM_SETITEM:
        if (wparam >= d->n) return 0;
        if (tell(h, HDN_ITEMCHANGING, (int32_t)wparam, G(const hditem_t, lparam)->mask) || !(d = control_data(h)) || wparam >= d->n) return 0;
        take(d, wparam, G(const hditem_t, lparam));
        ce_InvalidateRect(h, 0, 0);
        tell(h, HDN_ITEMCHANGED, (int32_t)wparam, G(const hditem_t, lparam)->mask);
        return 1;
    case HDM_LAYOUT: {
        struct { u32 area, pos; } *q = G(void, lparam);
        struct { u32 h, after; int32_t x, y, cx, cy; u32 flags; } *p = G(void, q->pos);
        rect_t *r = G(rect_t, q->area);
        int32_t high = header_height(h);
        p->h = h; p->after = 0; p->flags = 0;
        p->x = r->l; p->y = r->t; p->cx = r->r - r->l; p->cy = high;
        r->t += high;
        return 1;
    }
    case HDM_HITTEST: { struct { int32_t x, y; u32 flags; int32_t item; } *q = G(void, lparam); q->item = hit(h, q->x, q->y, &q->flags); return (u32)q->item; }
    case HDM_GETITEMRECT: if (wparam >= d->n) return 0; *G(rect_t, lparam) = header_rect(h, wparam); return 1;
    case HDM_SETIMAGELIST: { u32 was = d->images; d->images = lparam; ce_InvalidateRect(h, 0, 0); return was; }
    case HDM_GETIMAGELIST: return d->images;
    case HDM_ORDERTOINDEX: return header_at(h, wparam);
    case HDM_GETORDERARRAY: for (u32 k = 0; k < wparam && k < d->n; k++) G(u32, lparam)[k] = header_at(h, k); return 1;
    case HDM_SETORDERARRAY:
        if (wparam != d->n) return 0;
        for (u32 k = 0; k < wparam; k++) if (G(const u32, lparam)[k] < d->n) order(d, G(const u32, lparam)[k], k);
        ce_InvalidateRect(h, 0, 0);
        return 1;
    default: return common_proc(h, message, wparam, lparam);
    }
}
