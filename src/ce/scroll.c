/*
 * pico-pxa: scroll bars, in a window's frame and as a control; to scroll what a window shows.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

enum { TIMER = 0x7fff0001, FIRST = 300, NEXT = 50, NOWHERE = -1 };
static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* A window's two bars are there when they are first needed; a control has only the first one */
static bar_t *bar_of(window_t *w, u32 which) {
    if (!w->bars) {
        if (!(w->bars = plat_alloc(2 * sizeof *w->bars, 8))) { fail(8); return NULL; }
        w->bars[0] = w->bars[1] = (bar_t){ .max = 100 };
    }
    return &w->bars[which & 1];
}
static bool is_control(const window_t *w) { return w->cls->proc == P(scrollbar_proc); }
static int32_t last(const bar_t *b) { int32_t l = b->max - (b->page ? b->page - 1 : 0); return l < b->min ? b->min : l; }     /* the largest position */
static int32_t limited(const bar_t *b, int32_t pos) { return pos > last(b) ? last(b) : pos < b->min ? b->min : pos; }

/* ---- where its parts are ---- */

typedef struct { rect_t r; bool vertical; int32_t length, arrow, thumb, size; } place_t;        /* along the bar; size 0: no thumb */
static place_t measure(const rect_t *r, bool vertical, const bar_t *b) {
    place_t p = { *r, vertical, vertical ? r->b - r->t : r->r - r->l, 0, 0, 0 };
    p.arrow = p.length >= 2 * SCROLL_SIZE ? SCROLL_SIZE : p.length / 2;
    int32_t way = p.length - 2 * p.arrow, range = b->max - b->min + 1, room = last(b) - b->min;
    int32_t size = b->page > 0 && range > 0 ? (int32_t)((int64_t)way * b->page / range) : SCROLL_SIZE;
    if (size < 8) size = 8;
    if (b->off || size > way) return p;
    p.size = size;
    p.thumb = p.arrow + (room > 0 ? (int32_t)((int64_t)(way - size) * ((b->dragged ? b->track : b->pos) - b->min) / room) : 0);
    return p;
}
/* On the screen */
static place_t place(const window_t *w, u32 which, const bar_t *b) {
    if (is_control(w)) return measure(&w->client, w->style & 1, b);
    rect_t in = window_frame_rect(w);
    return measure(which ? &(rect_t){ w->client.r, in.t, in.r, w->client.b } : &(rect_t){ in.l, w->client.b, w->client.r, in.b }, which, b);
}
static int32_t part_at(const place_t *p, int32_t x, int32_t y) {
    if (!rect_has(&p->r, x, y)) return NOWHERE;
    int32_t at = p->vertical ? y - p->r.t : x - p->r.l;
    if (at < p->arrow) return SB_LINEUP;
    if (at >= p->length - p->arrow) return SB_LINEDOWN;
    if (!p->size) return NOWHERE;
    return at < p->thumb ? SB_PAGEUP : at < p->thumb + p->size ? SB_THUMBTRACK : SB_PAGEDOWN;
}

static void draw(dc_t *d, const place_t *p, const bar_t *b, int32_t pressed) {
    rect_t r = p->r;
    bool v = p->vertical;
    u32 off = b->off ? DFCS_INACTIVE : 0;
    rect_t up = v ? (rect_t){ r.l, r.t, r.r, r.t + p->arrow } : (rect_t){ r.l, r.t, r.l + p->arrow, r.b };
    rect_t down = v ? (rect_t){ r.l, r.b - p->arrow, r.r, r.b } : (rect_t){ r.r - p->arrow, r.t, r.r, r.b };
    control_part(d, &up, DFC_SCROLL, (v ? 0 : 2) | off | (pressed == SB_LINEUP ? DFCS_PUSHED : 0));
    control_part(d, &down, DFC_SCROLL, (v ? 1 : 3) | off | (pressed == SB_LINEDOWN ? DFCS_PUSHED : 0));
    if (v) { r.t += p->arrow; r.b -= p->arrow; } else { r.l += p->arrow; r.r -= p->arrow; }
    rect_t before = r, thumb = r, after = r;
    if (p->size) {
        if (v) { thumb.t = p->r.t + p->thumb; thumb.b = thumb.t + p->size; before.b = thumb.t; after.t = thumb.b; }
        else { thumb.l = p->r.l + p->thumb; thumb.r = thumb.l + p->size; before.r = thumb.l; after.l = thumb.r; }
        gdi_fill(d, &after, pressed == SB_PAGEDOWN ? 0x404040 : 0xe0e0e0);
        ce_DrawEdge(d->h, P(&thumb), EDGE_RAISED, BF_RECT | BF_MIDDLE);
    }
    gdi_fill(d, &before, pressed == SB_PAGEUP ? 0x404040 : 0xe0e0e0);
}
void scroll_draw(const window_t *w, dc_t *d) {  /* d: the whole window's */
    static const bar_t none = { .off = true };
    for (u32 i = 0; i < 2; i++) {
        if (!(w->style & (i ? WS_VSCROLL : WS_HSCROLL))) continue;
        const bar_t *b = w->bars ? &w->bars[i] : &none;
        place_t p = place(w, i, b);
        p.r = rect_moved(&p.r, -w->rc.l, -w->rc.t);
        draw(d, &p, b, NOWHERE);
    }
    if ((w->style & (WS_VSCROLL | WS_HSCROLL)) != (WS_VSCROLL | WS_HSCROLL)) return;
    rect_t in = window_frame_rect(w), c = { w->client.r - w->rc.l, w->client.b - w->rc.t, in.r - w->rc.l, in.b - w->rc.t };
    gdi_fill(d, &c, gdi_system_color(COLOR_BTNFACE));
}
static void draw_now(window_t *w, u32 which, int32_t pressed) {
    if (!window_shown(w) || !w->bars) return;
    dc_t *d = gdi_dc_new(w, true);
    if (!d || !gdi_dc(d->h)) return;
    const bar_t *b = &w->bars[which & 1];
    place_t p = place(w, which, b);
    p.r = rect_moved(&p.r, -w->rc.l, -w->rc.t);
    draw(d, &p, b, pressed);
    gdi_dc_free(d);
}

/* ---- held with the mouse ---- */

static void tell(u32 h, bool control, bool vertical, u32 what, int32_t pos) {
    window_t *w = window_of(h);
    if (w) gwe_send(control ? w->parent->h : h, vertical ? WM_VSCROLL : WM_HSCROLL, two_words((int32_t)what, pos), control ? h : 0);
}
void scroll_track(u32 h, u32 which, int32_t x, int32_t y) {
    window_t *w = window_of(h);
    bar_t *b = w ? bar_of(w, which) : NULL;
    if (!b || b->off) return;
    bool control = is_control(w);
    place_t p = place(w, which, b);
    int32_t part = part_at(&p, x, y), grip = (p.vertical ? y : x) - p.thumb;
    if (part == NOWHERE) return;
    ce_SetCapture(h);
    b->track = b->pos;
    b->dragged = part == SB_THUMBTRACK;
    draw_now(w, which, part);
    if (!b->dragged) { tell(h, control, p.vertical, (u32)part, 0); ce_SetTimer(h, TIMER, FIRST, 0); }
    while ((w = window_of(h)) && capture == w) {
        msg_t m;
        if (!ce_GetMessageW(P(&m), 0, 0, 0)) { ce_PostQuitMessage(m.wparam); break; }
        if (m.message == WM_LBUTTONUP) break;
        if (!(w = window_of(h))) return;
        b = &w->bars[which & 1];
        if (m.message == WM_MOUSEMOVE && b->dragged) {
            p = place(w, which, b);
            int32_t way = p.length - 2 * p.arrow - p.size, at = (p.vertical ? m.pt.y : m.pt.x) - grip - p.arrow, room = last(b) - b->min;
            int32_t to = way > 0 ? limited(b, b->min + (int32_t)(((int64_t)(at < 0 ? 0 : at) * room + way / 2) / way)) : b->min;
            if (to == b->track) continue;
            b->track = to;
            draw_now(w, which, part);
            tell(h, control, p.vertical, SB_THUMBTRACK, to);
        } else if (m.message == WM_TIMER && m.hwnd == h && m.wparam == TIMER) {
            p = place(w, which, b);
            if (part_at(&p, gwe_mouse.x, gwe_mouse.y) == part) tell(h, control, p.vertical, (u32)part, 0);
            if (window_of(h)) { ce_SetTimer(h, TIMER, NEXT, 0); draw_now(window_of(h), which, part); }
        } else if (m.message != WM_MOUSEMOVE) ce_DispatchMessageW(P(&m));
    }
    if (!(w = window_of(h))) return;
    ce_KillTimer(h, TIMER);
    if (capture == w) ce_ReleaseCapture();
    if (!(w = window_of(h))) return;
    b = &w->bars[which & 1];
    if (b->dragged) tell(h, control, p.vertical, SB_THUMBPOSITION, b->track);
    tell(h, control, p.vertical, SB_ENDSCROLL, 0);
    if (!(w = window_of(h))) return;
    w->bars[which & 1].dragged = false;
    draw_now(w, which, NOWHERE);
}

/* ---- what a program sets and asks ---- */

static u32 set(u32 h, u32 which, const scrollinfo_t *s, bool redraw) {
    window_t *w = window_of(h);
    bar_t *b = w ? bar_of(w, which) : NULL;
    if (!b) return 0;
    bar_t was = *b;
    if (s->mask & SIF_RANGE) { b->min = s->min; b->max = s->max < s->min ? s->min : s->max; }
    if (s->mask & SIF_PAGE) b->page = (int32_t)s->page;
    if (b->page > b->max - b->min + 1) b->page = b->max - b->min + 1;
    b->pos = limited(b, s->mask & SIF_POS ? s->pos : b->pos);
    if (s->mask & (SIF_RANGE | SIF_PAGE)) b->off = b->max - b->min <= (b->page ? b->page - 1 : 0);
    u32 bit = which ? WS_VSCROLL : WS_HSCROLL;
    int32_t pos = b->pos;
    if (!is_control(w)) {
        bool there = w->style & bit, wanted = s->mask & (SIF_RANGE | SIF_PAGE) ? !b->off || s->mask & SIF_DISABLENOSCROLL : there;
        if (there != wanted) {
            w->style ^= bit;
            ce_SetWindowPos(h, 0, 0, 0, 0, 0, 0x37);            /* NOSIZE, NOMOVE, NOZORDER, NOACTIVATE, FRAMECHANGED */
            if ((w = window_of(h))) gwe_send(h, 5, 0, two_words(w->client.r - w->client.l, w->client.b - w->client.t));     /* WM_SIZE */
            return (u32)pos;
        }
        if (!there) return (u32)pos;
    }
    if (redraw && !b->dragged && (was.min != b->min || was.max != b->max || was.page != b->page || was.pos != b->pos || was.off != b->off)) draw_now(w, which, NOWHERE);
    return (u32)pos;
}
static u32 get(u32 h, u32 which, scrollinfo_t *s) {
    window_t *w = window_of(h);
    const bar_t *b = w ? bar_of(w, which) : NULL;
    if (!b) return 0;
    if (s->mask & SIF_RANGE) { s->min = b->min; s->max = b->max; }
    if (s->mask & SIF_PAGE) s->page = (u32)b->page;
    if (s->mask & SIF_POS) s->pos = b->pos;
    if (s->mask & SIF_TRACKPOS) s->track = b->dragged ? b->track : b->pos;
    return 1;
}
void scroll_info(u32 h, u32 which, u32 mask, int32_t max, int32_t page, int32_t pos) {
    set(h, which, &(scrollinfo_t){ sizeof(scrollinfo_t), mask, 0, max, (u32)page, pos, 0 }, true);
}
u32 ce_SetScrollInfo(u32 h, u32 which, u32 info, u32 redraw) { return which == SB_CTL ? gwe_send(h, SBM_SETSCROLLINFO, redraw, info) : set(h, which, G(const scrollinfo_t, info), redraw); }
u32 ce_GetScrollInfo(u32 h, u32 which, u32 info) { return which == SB_CTL ? gwe_send(h, SBM_GETSCROLLINFO, 0, info) : get(h, which, G(scrollinfo_t, info)); }
u32 ce_SetScrollPos(u32 h, u32 which, int32_t pos, u32 redraw) {
    window_t *w = window_of(h);
    if (which == SB_CTL) return gwe_send(h, SBM_SETPOS, (u32)pos, redraw);
    bar_t *b = w ? bar_of(w, which) : NULL;
    u32 was = b ? (u32)b->pos : 0;
    if (b) set(h, which, &(scrollinfo_t){ .mask = SIF_POS, .pos = pos }, redraw);
    return was;
}
u32 ce_SetScrollRange(u32 h, u32 which, int32_t min, int32_t max, u32 redraw) {
    if (which == SB_CTL) gwe_send(h, redraw ? SBM_SETRANGEREDRAW : SBM_SETRANGE, (u32)min, (u32)max);
    else set(h, which, &(scrollinfo_t){ .mask = SIF_RANGE, .min = min, .max = max }, redraw);
    return window_of(h) != NULL;
}

/* ---- the control ---- */

u32 scrollbar_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    switch (message) {
    case WM_CREATE: { bar_t *b = bar_of(w, 0); if (!b) return ~0u; b->max = 0; b->off = true; return 0; }
    case SBM_SETSCROLLINFO: return set(h, 0, G(const scrollinfo_t, lparam), wparam);
    case SBM_GETSCROLLINFO: return get(h, 0, G(scrollinfo_t, lparam));
    case SBM_SETPOS: { u32 was = (u32)w->bars[0].pos; set(h, 0, &(scrollinfo_t){ .mask = SIF_POS, .pos = (int32_t)wparam }, lparam); return was; }
    case SBM_GETPOS: return (u32)w->bars[0].pos;
    case SBM_SETRANGE: case SBM_SETRANGEREDRAW: {
        u32 was = (u32)w->bars[0].pos;
        set(h, 0, &(scrollinfo_t){ .mask = SIF_RANGE, .min = (int32_t)wparam, .max = (int32_t)lparam }, message == SBM_SETRANGEREDRAW);
        return (u32)w->bars[0].pos != was ? was : 0;
    }
    case SBM_GETRANGE: *G(int32_t, wparam) = w->bars[0].min; *G(int32_t, lparam) = w->bars[0].max; return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_ENABLE: w->bars[0].off = !wparam || w->bars[0].max <= w->bars[0].min; control_redraw(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        paint_t ps;
        dc_t *d = gdi_dc(ce_BeginPaint(h, P(&ps)));
        rect_t r = control_rect(w);
        if (d) { place_t p = measure(&r, w->style & 1, &w->bars[0]); draw(d, &p, &w->bars[0], NOWHERE); }
        ce_EndPaint(h, P(&ps));
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (w->style & WS_TABSTOP) ce_SetFocus(h);
        if ((w = window_of(h))) scroll_track(h, 0, w->client.l + (int16_t)lparam, w->client.t + (int16_t)(lparam >> 16));
        return 0;
    case WM_KEYDOWN: {
        static const uint8_t keys[8] = { SB_PAGEUP, SB_PAGEDOWN, SB_BOTTOM, SB_TOP, SB_LINEUP, SB_LINEUP, SB_LINEDOWN, SB_LINEDOWN };   /* VK_PRIOR on */
        if (wparam - VK_PRIOR < 8 && !w->bars[0].off) { tell(h, true, w->style & 1, keys[wparam - VK_PRIOR], 0); tell(h, true, w->style & 1, SB_ENDSCROLL, 0); }
        return 0;
    }
    default: return ce_DefWindowProcW(h, message, wparam, lparam);
    }
}

/* ---- to scroll ---- */

/* What is in `area` goes along by dx, dy, but does not leave `clip`, both on the screen; what is
 * uncovered comes into `open` */
static void shift(window_t *w, const rect_t *area, const rect_t *clip, int32_t dx, int32_t dy, region_t *open) {
    region_t seen = { 0 }, to = { 0 }, dirty = { 0 };
    window_visible(w, false, &seen);
    region_rect(&seen, clip, RGN_AND);
    region_copy(&to, &seen);                    /* only what is there and to be seen can be moved */
    region_rect(&to, area, RGN_AND);
    region_copy(open, &to);
    region_combine(&dirty, &w->update, &to, RGN_AND);
    region_combine(&to, &to, &dirty, RGN_DIFF);
    region_move(&to, dx, dy);
    region_combine(&to, &to, &seen, RGN_AND);
    caret_off();
    gdi_screen_move(&to, dx, dy);
    caret_on();
    rect_t target = rect_moved(area, dx, dy);
    region_copy(&dirty, &seen);                 /* where it could have come to is covered or not painted yet */
    region_rect(&dirty, &target, RGN_AND);
    region_combine(open, open, &dirty, RGN_OR);
    region_combine(open, open, &to, RGN_DIFF);
    region_free(&seen);
    region_free(&to);
    region_free(&dirty);
}
u32 ce_ScrollWindowEx(u32 h, int32_t dx, int32_t dy, u32 scroll, u32 clip, u32 rgn, u32 rect, u32 flags) {
    enum { CHILDREN = 1, INVALIDATE = 2, ERASE = 4 };
    window_t *w = window_of(h);
    region_t open = { 0 };
    if (!w) return 0;
    rect_t all = w->client, area = all, limit = all;
    if (scroll) { area = rect_moved(G(rect_t, scroll), all.l, all.t); rect_and(&area, &area, &all); }
    if (clip) { limit = rect_moved(G(rect_t, clip), all.l, all.t); rect_and(&limit, &limit, &all); }
    shift(w, &area, &limit, dx, dy, &open);
    if (flags & CHILDREN) {
        u32 kids[64], n = 0;
        for (window_t *c = w->child; c && n < 64; c = c->next) { rect_t x; if (!scroll || rect_and(&x, &c->rc, &area)) kids[n++] = c->h; }
        for (u32 i = 0; i < n; i++) {           /* against the direction, so that none covers another one's place */
            window_t *c = window_of(kids[dx + dy > 0 ? n - 1 - i : i]);
            if (c && (w = window_of(h))) ce_SetWindowPos(c->h, 0, c->rc.l - w->client.l + dx, c->rc.t - w->client.t + dy, 0, 0, 0x15);     /* NOSIZE, NOZORDER, NOACTIVATE */
        }
        if (!(w = window_of(h))) { region_free(&open); return 0; }
    }
    region_t back = { 0 };
    region_copy(&back, &open);
    region_move(&back, -w->client.l, -w->client.t);
    u32 kind = region_kind(&back);
    if (rect) *G(rect_t, rect) = back.n ? back.box : (rect_t){ 0 };
    hrgn_t *g = rgn ? gwe_get(rgn, OBJ_REGION) : NULL;
    if (g) region_copy(&g->g, &back);
    if (flags & INVALIDATE) for (u32 i = 0; i < back.n; i++) ce_InvalidateRect(h, P(&back.r[i]), flags & ERASE);
    region_free(&open);
    region_free(&back);
    return kind;
}
u32 ce_BitBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, u32 rop);
u32 ce_ScrollDC(u32 hdc, int32_t dx, int32_t dy, u32 scroll, u32 clip, u32 rgn, u32 rect) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    rect_t all = d->clip.n ? rect_moved(&d->clip.box, -d->ox - d->viewport.x, -d->oy - d->viewport.y) : (rect_t){ 0 };
    rect_t from = scroll ? *G(rect_t, scroll) : all, limit = clip ? *G(rect_t, clip) : all, to = rect_moved(&from, dx, dy), open;
    rect_and(&to, &to, &limit);
    ce_BitBlt(hdc, to.l, to.t, to.r - to.l, to.b - to.t, hdc, to.l - dx, to.t - dy, 0xcc0020);
    rect_and(&open, &from, &limit);
    region_t g = { 0 };
    region_set(&g, &open);
    region_rect(&g, &to, RGN_DIFF);
    if (rect) *G(rect_t, rect) = g.n ? g.box : (rect_t){ 0 };
    hrgn_t *r = rgn ? gwe_get(rgn, OBJ_REGION) : NULL;
    if (r) region_copy(&r->g, &g);
    region_free(&g);
    return 1;
}
