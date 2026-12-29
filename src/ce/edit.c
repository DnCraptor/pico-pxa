/*
 * pico-pxa: the control EDIT, with one line or many.
 * SPDX-License-Identifier: MIT
 *
 * The text is one piece in PSRAM, and so is the list of where its lines begin, which is made
 * again when the text changes. Lines end with CR LF, or with LF alone. Everything is drawn in
 * WM_PAINT, so the caret needs no care here.
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

enum { ES_CENTER = 1, ES_RIGHT = 2, ES_MULTILINE = 4, ES_UPPERCASE = 8, ES_LOWERCASE = 0x10, ES_PASSWORD = 0x20, ES_AUTOHSCROLL = 0x80, ES_NOHIDESEL = 0x100,
       ES_READONLY = 0x800, ES_WANTRETURN = 0x1000, ES_NUMBER = 0x2000 };
enum { EM_GETRECT = 0xb2, EM_SETRECT, EM_SETRECTNP, EM_SCROLL, EM_LINESCROLL, EM_SCROLLCARET, EM_GETMODIFY, EM_SETMODIFY, EM_GETLINECOUNT, EM_LINEINDEX,
       EM_LINELENGTH = 0xc1, EM_GETLINE = 0xc4, EM_CANUNDO = 0xc6, EM_UNDO, EM_FMTLINES, EM_LINEFROMCHAR, EM_SETTABSTOPS = 0xcb, EM_SETPASSWORDCHAR, EM_EMPTYUNDOBUFFER,
       EM_GETFIRSTVISIBLELINE, EM_SETREADONLY, EM_GETPASSWORDCHAR = 0xd2, EM_SETMARGINS, EM_GETMARGINS, EM_GETLIMITTEXT, EM_POSFROMCHAR, EM_CHARFROMPOS };
enum { EN_SETFOCUS = 0x100, EN_KILLFOCUS = 0x200, EN_CHANGE = 0x300, EN_UPDATE = 0x400, EN_ERRSPACE = 0x500, EN_MAXTEXT, EN_HSCROLL = 0x601, EN_VSCROLL };
enum { TIMER = 1, CF_UNICODETEXT = 13 };

typedef struct {
    WCHAR *s, *cut;                             /* the text, with a 0 at its end; what undo brings back */
    u32 n, room, limit, anchor, caret;          /* the selection is between those two */
    u32 *line, lines, line_room;                /* where each begins */
    u32 font, cut_n, undo_at, undo_n;           /* undo: undo_n characters at undo_at are to become `cut` */
    int32_t high, tab, left_margin, right_margin, top, left, widest, wish;      /* top: a line; left: dots; wish: where Up and Down want to go, or -1 */
    rect_t box;                                 /* where the text is; EM_SETRECT's if `fixed` */
    WCHAR password;
    bool fixed, modified, dragged, typing, can_undo;
    uint8_t wide[256];                          /* each character's width: U+0000 to 7F, then U+0400 to 47F */
} edit_t;

static edit_t *data(const window_t *w) { return (edit_t *)(uintptr_t)w->extra[0]; }
static bool multi(const window_t *w) { return w->style & ES_MULTILINE; }
static bool wraps(const window_t *w) { return multi(w) && !(w->style & (ES_AUTOHSCROLL | WS_HSCROLL)); }
static u32 from(const edit_t *e) { return e->anchor < e->caret ? e->anchor : e->caret; }
static u32 to(const edit_t *e) { return e->anchor > e->caret ? e->anchor : e->caret; }
static dc_t *open(u32 h, const edit_t *e) { u32 hdc = ce_GetDC(h); if (e->font) ce_SelectObject(hdc, e->font); return gdi_dc(hdc); }
static void done(u32 h, dc_t *d) { if (d) ce_ReleaseDC(h, d->h); }

/* ---- lines ---- */

static int32_t advance(const edit_t *e, dc_t *d, WCHAR c, int32_t x) {
    if (c == '\t') return (x / e->tab + 1) * e->tab;
    if (e->password) c = e->password;
    u32 i = c < 0x80 ? c : c - 0x400u + 0x80;
    return x + (i < 256 ? e->wide[i] : gdi_text_width(d, &c, 1));
}
static int32_t width(const edit_t *e, dc_t *d, u32 a, u32 b) {
    if (e->password) return (int32_t)(b - a) * gdi_text_width(d, &e->password, 1);
    int32_t x = 0;
    for (; a < b; a++) x = advance(e, d, e->s[a], x);
    return x;
}
static u32 line_of(const edit_t *e, u32 at) {
    u32 lo = 0, hi = e->lines;
    while (hi - lo > 1) { u32 k = (lo + hi) / 2; if (e->line[k] <= at) lo = k; else hi = k; }
    return lo;
}
static u32 line_end(const edit_t *e, u32 k) {   /* without its CR LF */
    if (k + 1 >= e->lines) return e->n;
    u32 end = e->line[k + 1];
    if (end > e->line[k] && e->s[end - 1] == '\n') { end--; if (end > e->line[k] && e->s[end - 1] == '\r') end--; }
    return end;
}
static void begin_line(edit_t *e, u32 at) {
    if (e->lines == e->line_room) {
        u32 *p = plat_alloc((e->line_room * 2 + 16) * sizeof *p, 8);
        if (!p) return;
        if (e->line) { memcpy(p, e->line, e->lines * sizeof *p); plat_free(e->line); }
        e->line = p;
        e->line_room = e->line_room * 2 + 16;
    }
    e->line[e->lines++] = at;
}
static void find_lines(window_t *w, edit_t *e, dc_t *d) {
    int32_t most = e->box.r - e->box.l, x = 0;
    bool wrap = wraps(w);
    u32 start = 0, space = 0;                   /* space: after the last one of the line */
    e->lines = 0;
    e->widest = 0;
    begin_line(e, 0);
    if (!multi(w)) { e->widest = width(e, d, 0, e->n); return; }
    for (u32 i = 0; i < e->n; i++) {
        WCHAR c = e->s[i];
        if (c == '\n') { begin_line(e, i + 1); start = space = i + 1; x = 0; continue; }
        if (c == '\r' && e->s[i + 1] == '\n') continue;
        int32_t next = advance(e, d, c, x);
        if (wrap && next > most && c != ' ' && i > start) {
            u32 at = space > start ? space : i;
            begin_line(e, at);
            x = width(e, d, at, i);
            start = space = at;
            next = advance(e, d, c, x);
        }
        x = next;
        if (x > e->widest) e->widest = x;
        if (c == ' ' || c == '\t') space = i + 1;
    }
}
static int32_t shown(const edit_t *e) { int32_t n = (e->box.b - e->box.t) / e->high; return n > 0 ? n : 1; }           /* lines */

/* ---- places ---- */

static int32_t line_x(const window_t *w, const edit_t *e, dc_t *d, u32 k) {     /* where line k begins */
    int32_t room = w->style & (ES_CENTER | ES_RIGHT) ? e->box.r - e->box.l - 1 - width(e, d, e->line[k], line_end(e, k)) : 0;
    return e->box.l - e->left + (room <= 0 ? 0 : w->style & ES_CENTER ? room / 2 : room);
}
static point_t place_of(const window_t *w, const edit_t *e, dc_t *d, u32 at) {
    u32 k = line_of(e, at);
    return (point_t){ line_x(w, e, d, k) + width(e, d, e->line[k], at), e->box.t + ((int32_t)k - e->top) * e->high };
}
static u32 at_place(const window_t *w, const edit_t *e, dc_t *d, int32_t x, int32_t y) {
    int32_t k = y < e->box.t ? e->top - 1 : e->top + (y - e->box.t) / e->high;
    if (k >= (int32_t)e->lines) k = (int32_t)e->lines - 1;
    if (k < 0) k = 0;
    u32 i = e->line[k], end = line_end(e, (u32)k);
    int32_t at = line_x(w, e, d, (u32)k), start = at;
    for (; i < end; i++) {
        int32_t next = start + advance(e, d, e->s[i], at - start);
        if (x < (at + next) / 2) break;
        at = next;
    }
    if (i == end && i > e->line[k] && k + 1 < (int32_t)e->lines && end == e->line[k + 1]) i--;     /* the next line begins there */
    return i;
}
static void place_box(window_t *w, edit_t *e) {
    if (e->fixed) return;
    rect_t r = control_rect(w);
    int32_t edge = w->style & WS_BORDER || w->ex & WS_EX_CLIENTEDGE ? 1 : 0, room = r.b - e->high;
    int32_t y = multi(w) ? edge : room / 2 > 4 ? 4 : room > 0 ? room / 2 : 0;
    e->box = (rect_t){ r.l + edge + e->left_margin, y, r.r - edge - e->right_margin, multi(w) ? r.b - edge : y + e->high };
    if (e->box.r <= e->box.l) e->box.r = e->box.l + 1;
}

/* ---- after a change ---- */

static void show_bars(u32 h) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    if (!multi(w)) return;
    if (w->style & WS_VSCROLL) scroll_info(h, SB_VERT, SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL, (int32_t)e->lines - 1, shown(e), e->top);
    if ((w = window_of(h)) && w->style & WS_HSCROLL) scroll_info(h, SB_HORZ, SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL, e->widest, e->box.r - e->box.l, e->left);
}
static void scroll_to(u32 h, int32_t top, int32_t left) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    int32_t last = (int32_t)e->lines - shown(e), right = e->widest - (e->box.r - e->box.l) / 2;
    if (top > last) top = last;
    if (top < 0) top = 0;
    if (left > right) left = right;
    if (left < 0) left = 0;
    if (top == e->top && left == e->left) return;
    e->top = top;
    e->left = left;
    ce_InvalidateRect(h, 0, 0);
    show_bars(h);
}
/* The caret to its place; into_view: scrolls there */
static void show_caret(u32 h, bool into_view) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    dc_t *d = open(h, e);
    if (!d) return;
    if (into_view) {
        int32_t k = (int32_t)line_of(e, e->caret), n = shown(e), top = e->top, left = e->left, room = e->box.r - e->box.l;
        int32_t x = width(e, d, e->line[k], e->caret);
        if (k < top) top = k; else if (k >= top + n) top = k - n + 1;
        if (!(w->style & (ES_CENTER | ES_RIGHT)) || e->widest >= room) { if (x < left) left = x - room / 4; else if (x >= left + room) left = x - room * 3 / 4; }
        if (wraps(w)) left = 0;
        scroll_to(h, top, left);
    }
    if (focus == window_of(h)) { point_t p = place_of(w, e, d, e->caret); ce_SetCaretPos(p.x, p.y); }
    done(h, d);
}
/* Lines from a on are to be painted again; until: to that one */
static void redraw(u32 h, const edit_t *e, u32 a, u32 until) {
    rect_t r = control_rect(window_of(h));
    r.t = e->box.t + ((int32_t)a - e->top) * e->high;
    if (until != ~0u) r.b = e->box.t + ((int32_t)until - e->top + 1) * e->high;
    if (r.b > r.t) ce_InvalidateRect(h, P(&r), 0);
}
static void select_text(u32 h, u32 anchor, u32 caret, bool into_view) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    u32 a = from(e), b = to(e);
    if (anchor > e->n) anchor = e->n;
    if (caret > e->n) caret = e->n;
    bool any = a != b || anchor != caret;
    e->anchor = anchor;
    e->caret = caret;
    e->typing = false;
    if (any) { if (from(e) < a) a = from(e); if (to(e) > b) b = to(e); redraw(h, e, line_of(e, a), line_of(e, b)); }
    show_caret(h, into_view);
}
static void move(u32 h, u32 at, bool extend) { edit_t *e = data(window_of(h)); select_text(h, extend ? e->anchor : at, at, true); }

/* All of it anew: another size, font or text */
static void lay_out(u32 h) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    dc_t *d = open(h, e);
    if (!d) return;
    e->high = gdi_text_height(d);
    for (u32 i = 0; i < 256; i++) e->wide[i] = (uint8_t)gdi_text_width(d, &(WCHAR){ (WCHAR)(i < 0x80 ? i : i - 0x80 + 0x400) }, 1);
    place_box(w, e);
    find_lines(w, e, d);
    done(h, d);
    if (e->top >= (int32_t)e->lines) e->top = (int32_t)e->lines - 1;
    control_redraw(h);
    show_bars(h);
}

/* ---- to change the text ---- */

/* From a to b there comes s. false: no memory */
static bool replace(u32 h, u32 a, u32 b, const WCHAR *s, u32 n, bool undo) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    u32 size = e->n - (b - a) + n, was_lines = e->lines, first = line_of(e, a);
    bool one = line_of(e, b) == first && !wraps(w);             /* only this line changes */
    WCHAR *cut = NULL;
    if (undo && b > a) { if ((cut = plat_alloc((b - a) * 2, 8))) memcpy(cut, e->s + a, (b - a) * 2); }
    if (size + 1 > e->room) {
        u32 room = size + size / 4 + 32;
        WCHAR *p = plat_alloc(room * 2, 8);
        if (!p) { if (cut) plat_free(cut); control_notify(h, EN_ERRSPACE); return false; }
        memcpy(p, e->s, (e->n + 1) * 2);
        plat_free(e->s);
        e->s = p;
        e->room = room;
    }
    memmove(e->s + a + n, e->s + b, (e->n - b + 1) * 2);
    if (n) memcpy(e->s + a, s, n * 2);
    e->n = size;
    if (undo) {
        if (e->typing && e->can_undo && a == b && a == e->undo_at + e->undo_n) e->undo_n += n;  /* what is typed goes back at once */
        else {
            if (e->cut) plat_free(e->cut);
            e->cut = cut;
            e->cut_n = cut ? b - a : 0;
            e->undo_at = a;
            e->undo_n = n;
        }
        e->can_undo = true;
        e->modified = true;
    }
    e->anchor = e->caret = a + n;
    dc_t *d = open(h, e);
    if (d) find_lines(w, e, d);
    done(h, d);
    if (first && wraps(w)) first--;             /* a word may have gone up */
    if (multi(w)) redraw(h, e, first, one && e->lines == was_lines ? first : ~0u); else ce_InvalidateRect(h, 0, 0);
    show_bars(h);
    show_caret(h, true);
    return true;
}
static void changed(u32 h) { control_notify(h, EN_UPDATE); if (window_of(h)) control_notify(h, EN_CHANGE); }
/* The selection becomes s, as far as there is room for it */
static void put(u32 h, const WCHAR *s, u32 n, bool typed) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    u32 a = from(e), b = to(e), room = e->limit - (e->n - (b - a));
    bool full = e->n - (b - a) + n > e->limit;
    if (e->n - (b - a) >= e->limit) room = 0;
    if (!multi(w)) {                            /* one line, and it may have to fit */
        for (u32 i = 0; i < n; i++) if (s[i] == '\r' || s[i] == '\n') n = i;
        dc_t *d = w->style & ES_AUTOHSCROLL || !typed ? NULL : open(h, e);
        if (d) { full |= e->widest - width(e, d, a, b) + gdi_text_width(d, s, n) > e->box.r - e->box.l; if (full) room = 0; done(h, d); }
    }
    if (full && n > room) n = room;
    bool was = e->typing;
    if (n || a != b) {
        e->typing = typed && was;
        if (replace(h, a, b, s, n, true) && window_of(h)) { data(window_of(h))->typing = typed; changed(h); }
    }
    if (full && window_of(h)) control_notify(h, EN_MAXTEXT);
}
static bool writable(const window_t *w) { return !(w->style & ES_READONLY); }
static void set_text(u32 h, const WCHAR *s) {
    edit_t *e = data(window_of(h));
    if (!replace(h, 0, e->n, s, s ? ce_wide_length(s) : 0, false)) return;
    e->can_undo = e->modified = e->typing = false;
    e->top = e->left = 0;
    e->anchor = e->caret = 0;
    ce_InvalidateRect(h, 0, 0);
    show_bars(h);
    show_caret(h, false);
}
static bool undo(u32 h) {
    edit_t *e = data(window_of(h));
    if (!e->can_undo) return false;
    WCHAR *cut = e->cut;                        /* what is there now is the next undo's */
    u32 n = e->cut_n, at = e->undo_at;
    e->cut = NULL;
    e->typing = false;
    replace(h, at, at + e->undo_n, cut, n, true);
    if (cut) plat_free(cut);
    if (window_of(h)) { select_text(h, at, at + n, true); changed(h); }
    return true;
}

/* ---- the clipboard ---- */

static bool copy(u32 h) {
    const edit_t *e = data(window_of(h));
    u32 a = from(e), n = to(e) - a;
    if (!n || e->password || !ce_OpenClipboard(h)) return false;
    ce_EmptyClipboard();
    u32 p = ce_LocalAlloc(0, (n + 1) * 2);
    if (p) { memcpy(G(WCHAR, p), e->s + a, n * 2); G(WCHAR, p)[n] = 0; ce_SetClipboardData(CF_UNICODETEXT, p); }
    ce_CloseClipboard();
    return p != 0;
}
static void paste(u32 h) {
    if (!writable(window_of(h)) || !ce_OpenClipboard(h)) return;
    u32 p = ce_GetClipboardData(CF_UNICODETEXT);
    if (p && window_of(h)) put(h, G(const WCHAR, p), ce_wide_length(G(const WCHAR, p)), false);
    ce_CloseClipboard();
}

/* ---- the keys ---- */

static u32 before(const edit_t *e, u32 at) { return !at ? 0 : at > 1 && e->s[at - 1] == '\n' && e->s[at - 2] == '\r' ? at - 2 : at - 1; }
static u32 behind(const edit_t *e, u32 at) { return at >= e->n ? e->n : e->s[at] == '\r' && e->s[at + 1] == '\n' ? at + 2 : at + 1; }
static bool gap(WCHAR c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static u32 word_before(const edit_t *e, u32 at) { while (at && gap(e->s[at - 1])) at--; while (at && !gap(e->s[at - 1])) at--; return at; }
static u32 word_behind(const edit_t *e, u32 at) { while (at < e->n && !gap(e->s[at])) at++; while (at < e->n && gap(e->s[at])) at++; return at; }

static void up_down(u32 h, int32_t by, bool extend) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    int32_t k = (int32_t)line_of(e, e->caret) + by;
    dc_t *d = open(h, e);
    if (!d) return;
    int32_t x = e->wish >= 0 ? e->wish : place_of(w, e, d, e->caret).x + e->left;
    if (k < 0) k = 0;
    if (k >= (int32_t)e->lines) k = (int32_t)e->lines - 1;
    u32 at = at_place(w, e, d, x - e->left, e->box.t + (k - e->top) * e->high);
    if (k < e->top) { int32_t top = e->top; e->top = k; at = at_place(w, e, d, x - e->left, e->box.t); e->top = top; }     /* above there is no place */
    done(h, d);
    move(h, at, extend);
    e->wish = x;
}
static bool key(u32 h, u32 vk) {                /* false: not ours */
    window_t *w = window_of(h);
    edit_t *e = data(w);
    bool shift = gwe_key_down(VK_SHIFT), ctrl = gwe_key_down(VK_CONTROL);
    u32 k = line_of(e, e->caret);
    if (gwe_key_down(VK_MENU)) return false;
    if (vk != VK_UP && vk != VK_DOWN && vk != VK_PRIOR && vk != VK_NEXT) e->wish = -1;
    switch (vk) {
    case VK_LEFT: move(h, !shift && e->anchor != e->caret ? from(e) : ctrl ? word_before(e, e->caret) : before(e, e->caret), shift); return true;
    case VK_RIGHT: move(h, !shift && e->anchor != e->caret ? to(e) : ctrl ? word_behind(e, e->caret) : behind(e, e->caret), shift); return true;
    case VK_UP: if (!multi(w)) return key(h, VK_LEFT); up_down(h, -1, shift); return true;
    case VK_DOWN: if (!multi(w)) return key(h, VK_RIGHT); up_down(h, 1, shift); return true;
    case VK_PRIOR: if (multi(w)) up_down(h, -shown(e), shift); return true;
    case VK_NEXT: if (multi(w)) up_down(h, shown(e), shift); return true;
    case VK_HOME: move(h, ctrl ? 0 : e->line[k], shift); return true;
    case VK_END: {
        u32 end = ctrl ? e->n : line_end(e, k);
        if (!ctrl && k + 1 < e->lines && end == e->line[k + 1] && end > e->line[k]) end--;      /* a long line goes on in the next one */
        move(h, end, shift);
        return true;
    }
    case VK_INSERT: if (ctrl) copy(h); else if (shift) paste(h); return true;
    case VK_DELETE:
        if (!writable(w)) return true;
        if (shift && e->anchor != e->caret) copy(h);
        else if (e->anchor == e->caret) { e->anchor = ctrl ? line_end(e, k) : behind(e, e->caret); if (e->anchor == e->caret) return true; }
        put(h, NULL, 0, false);
        return true;
    default: return false;
    }
}
static void character(u32 h, u32 c) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    e->wish = -1;
    if (c == 3) { copy(h); return; }
    if (c == 1) { select_text(h, 0, e->n, false); return; }
    if (!writable(w)) return;
    switch (c) {
    case 0x16: paste(h); return;
    case 0x18: if (copy(h)) put(h, NULL, 0, false); return;
    case 0x1a: undo(h); return;
    case VK_BACK:
        if (e->anchor == e->caret) { if (!e->caret) return; e->anchor = before(e, e->caret); }
        put(h, NULL, 0, false);
        return;
    case '\r': case '\n': if (multi(w)) put(h, u"\r\n", 2, true); return;
    default: break;
    }
    if (c < ' ' && !(c == '\t' && multi(w))) return;
    if (w->style & ES_NUMBER && (c < '0' || c > '9')) return;
    if (w->style & ES_UPPERCASE) c = ce_CharUpperW(c); else if (w->style & ES_LOWERCASE) c = ce_CharLowerW(c);
    put(h, &(WCHAR){ (WCHAR)c }, 1, true);
}
static void dragged_to(u32 h, int32_t x, int32_t y) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    dc_t *d = open(h, e);
    if (!d) return;
    if (!multi(w)) y = e->box.t;
    u32 at = at_place(w, e, d, x, y);
    done(h, d);
    if (at != e->caret) select_text(h, e->anchor, at, true);
}

/* ---- painting ---- */

static void draw_part(const edit_t *e, dc_t *d, int32_t start, int32_t y, u32 a, u32 b, int32_t *x, u32 rgb, const u32 *back) {
    int32_t end = *x;
    for (u32 i = a; i < b; i++) end = start + advance(e, d, e->s[i], end - start);
    if (back) gdi_fill(d, &(rect_t){ *x, y, end, y + e->high }, *back);
    while (a < b) {
        u32 n = 0;
        if (e->password) { gdi_text(d, *x, y, &e->password, 1, rgb); *x = advance(e, d, 'x', *x); a++; continue; }
        while (a + n < b && e->s[a + n] != '\t') n++;
        if (n) { gdi_text(d, *x, y, e->s + a, n, rgb); *x += gdi_text_width(d, e->s + a, n); }
        a += n;
        if (a < b) { *x = start + advance(e, d, '\t', *x - start); a++; }
    }
    *x = end;
}
static void draw(u32 h, u32 hdc, const rect_t *part) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    if (e->font) ce_SelectObject(hdc, e->font);
    u32 brush = control_colors(h, hdc, w->style & (WS_DISABLED | ES_READONLY) ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT);
    dc_t *d = gdi_dc(hdc);
    if (!d || !brush || !(w = window_of(h))) return;
    rect_t r = control_rect(w);
    u32 ink = w->style & WS_DISABLED ? gdi_system_color(COLOR_GRAYTEXT) : d->text, back = gdi_system_color(COLOR_HIGHLIGHT), light = gdi_system_color(COLOR_HIGHLIGHTTEXT);
    bool marks = from(e) != to(e) && (focus == w || w->style & ES_NOHIDESEL);
    int32_t y = e->box.t;
    ce_FillRect(hdc, P(&(rect_t){ 0, 0, r.r, y }), brush);
    for (u32 k = (u32)e->top; k < e->lines && y < e->box.b; k++, y += e->high) {
        if (y >= part->b || y + e->high <= part->t) continue;
        u32 a = e->line[k], end = line_end(e, k), s0 = from(e), s1 = to(e);
        gdi_clip_again(d);
        ce_FillRect(hdc, P(&(rect_t){ 0, y, r.r, y + e->high }), brush);
        gdi_clip_more(d, &(rect_t){ e->box.l, y, e->box.r + 1, multi(w) ? e->box.b : r.b });
        if (!marks || s1 <= a || s0 > end) s0 = s1 = end;
        if (s0 < a) s0 = a;
        if (s1 > end) s1 = end;
        int32_t x = line_x(w, e, d, k), start = x;
        draw_part(e, d, start, y, a, s0, &x, ink, NULL);
        draw_part(e, d, start, y, s0, s1, &x, light, &back);
        draw_part(e, d, start, y, s1, end, &x, ink, NULL);
    }
    gdi_clip_again(d);
    if (y < r.b) ce_FillRect(hdc, P(&(rect_t){ 0, y, r.r, r.b }), brush);
    if (y > e->box.b) ce_FillRect(hdc, P(&(rect_t){ 0, e->box.b, r.r, r.b }), brush);
}

/* ---- the window procedure ---- */

static u32 scroll(u32 h, bool vertical, u32 what, int32_t pos) {
    window_t *w = window_of(h);
    edit_t *e = data(w);
    int32_t page = vertical ? shown(e) : (e->box.r - e->box.l) * 3 / 4, line = vertical ? 1 : 8, at = vertical ? e->top : e->left, was = at;
    switch (what) {
    case SB_LINEUP: at -= line; break;
    case SB_LINEDOWN: at += line; break;
    case SB_PAGEUP: at -= page; break;
    case SB_PAGEDOWN: at += page; break;
    case SB_THUMBTRACK: case SB_THUMBPOSITION: at = pos; break;
    case SB_TOP: at = 0; break;
    case SB_BOTTOM: at = 0x3fffffff; break;
    default: return 0;
    }
    if (vertical) scroll_to(h, at, e->left); else scroll_to(h, e->top, at);
    show_caret(h, false);
    at = vertical ? e->top : e->left;
    if (at != was) control_notify(h, vertical ? EN_VSCROLL : EN_HSCROLL);
    return (u32)(at - was);
}
u32 edit_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    edit_t *e = data(w);
    if (!e && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    switch (message) {
    case WM_CREATE: {
        const u32 n = 64;
        if (!(e = plat_alloc(sizeof *e, 8))) return ~0u;
        memset(e, 0, sizeof *e);
        if (!(e->s = plat_alloc(n * 2, 8))) { plat_free(e); return ~0u; }
        e->s[0] = 0;
        e->room = n;
        e->limit = 30000;
        e->tab = 48;
        e->wish = -1;
        if (w->style & ES_PASSWORD && !multi(w)) e->password = '*';
        w->extra[0] = P(e);
        lay_out(h);
        if (w->text) { WCHAR *s = w->text; w->text = NULL; set_text(h, s); plat_free(s); }
        return 0;
    }
    case WM_NCDESTROY:
        w->extra[0] = 0;
        if (e->cut) plat_free(e->cut);
        if (e->line) plat_free(e->line);
        plat_free(e->s);
        plat_free(e);
        return 0;
    case WM_SIZE: lay_out(h); show_caret(h, false); return 0;
    case WM_SETFONT:
        e->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0;
        lay_out(h);
        if (focus == w) { ce_CreateCaret(h, 0, 1, e->high); ce_ShowCaret(h); }
        show_caret(h, false);
        return 0;
    case WM_GETFONT: return e->font;
    case WM_ENABLE: control_redraw(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        paint_t ps;
        rect_t all = control_rect(w);
        u32 hdc = wparam ? wparam : ce_BeginPaint(h, P(&ps));
        draw(h, hdc, wparam ? &all : &ps.rc);
        if (!wparam) ce_EndPaint(h, P(&ps));
        return 0;
    }
    case WM_GETDLGCODE: {
        const msg_t *m = lparam ? G(const msg_t, lparam) : NULL;
        u32 code = DLGC_WANTCHARS | DLGC_HASSETSEL | DLGC_WANTARROWS;
        if (!multi(w)) return code;
        if (!m || (m->message == WM_KEYDOWN && m->wparam == VK_RETURN && (w->style & ES_WANTRETURN || gwe_key_down(VK_CONTROL)))) code |= DLGC_WANTALLKEYS;
        if (m && m->message == WM_KEYDOWN && m->wparam == VK_TAB && gwe_key_down(VK_CONTROL)) code |= DLGC_WANTTAB;
        return code;
    }
    case WM_SETFOCUS:
        ce_CreateCaret(h, 0, 1, e->high);
        show_caret(h, false);
        ce_ShowCaret(h);
        if (from(e) != to(e)) ce_InvalidateRect(h, 0, 0);
        control_notify(h, EN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        ce_DestroyCaret();
        if (from(e) != to(e) && !(w->style & ES_NOHIDESEL)) ce_InvalidateRect(h, 0, 0);
        control_notify(h, EN_KILLFOCUS);
        return 0;
    case WM_KEYDOWN: if (key(h, wparam)) return 0; break;
    case WM_CHAR: character(h, wparam); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        ce_SetFocus(h);
        if (!(w = window_of(h))) return 0;
        dc_t *d = open(h, e);
        if (!d) return 0;
        u32 at = at_place(w, e, d, (int16_t)lparam, multi(w) ? (int16_t)(lparam >> 16) : e->box.t);
        done(h, d);
        e->wish = -1;
        if (message == WM_LBUTTONDBLCLK) {      /* a word */
            u32 end = at;
            while (at && !gap(e->s[at - 1])) at--;
            while (end < e->n && !gap(e->s[end])) end++;
            select_text(h, at, end, true);
            return 0;
        }
        select_text(h, gwe_key_down(VK_SHIFT) ? e->anchor : at, at, true);
        e->dragged = true;
        ce_SetCapture(h);
        ce_SetTimer(h, TIMER, 100, 0);
        return 0;
    }
    case WM_MOUSEMOVE: if (e->dragged) dragged_to(h, (int16_t)lparam, (int16_t)(lparam >> 16)); return 0;
    case WM_TIMER: if (e->dragged) dragged_to(h, gwe_mouse.x - w->client.l, gwe_mouse.y - w->client.t); return 0;     /* it goes on outside */
    case WM_LBUTTONUP: if (e->dragged) ce_ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if (e->dragged) { e->dragged = false; ce_KillTimer(h, TIMER); } return 0;
    case WM_VSCROLL: scroll(h, true, wparam & 0xffff, (int16_t)(wparam >> 16)); return 0;
    case WM_HSCROLL: scroll(h, false, wparam & 0xffff, (int16_t)(wparam >> 16)); return 0;
    case WM_MOUSEWHEEL: scroll_to(h, e->top - (int16_t)(wparam >> 16) / 40, e->left); show_caret(h, false); return 0;
    case WM_SETTEXT:
        set_text(h, lparam ? G(const WCHAR, lparam) : NULL);
        if (!multi(w)) changed(h);
        return 1;
    case WM_GETTEXT: {
        u32 n = e->n;
        if (!wparam) return 0;
        if (n > wparam - 1) n = wparam - 1;
        memcpy(G(WCHAR, lparam), e->s, n * 2);
        G(WCHAR, lparam)[n] = 0;
        return n;
    }
    case WM_GETTEXTLENGTH: return e->n;
    case WM_CUT: if (writable(w) && copy(h)) put(h, NULL, 0, false); return 0;
    case WM_COPY: copy(h); return 0;
    case WM_PASTE: paste(h); return 0;
    case WM_CLEAR: if (writable(w) && from(e) != to(e)) put(h, NULL, 0, false); return 0;
    case WM_UNDO: case EM_UNDO: return undo(h);
    case EM_CANUNDO: return e->can_undo;
    case EM_EMPTYUNDOBUFFER: e->can_undo = false; return 0;
    case EM_GETSEL:
        if (wparam) *G(u32, wparam) = from(e);
        if (lparam) *G(u32, lparam) = to(e);
        return to(e) > 0xffff ? ~0u : from(e) | to(e) << 16;
    case EM_SETSEL: e->wish = -1; if (wparam == ~0u) select_text(h, e->caret, e->caret, false); else select_text(h, wparam, lparam, !multi(w)); return 1;
    case EM_REPLACESEL: put(h, G(const WCHAR, lparam), lparam ? ce_wide_length(G(const WCHAR, lparam)) : 0, false); if (!wparam && window_of(h)) e->can_undo = false; return 1;
    case EM_LIMITTEXT: e->limit = wparam ? wparam : 0x7ffffffe; return 0;
    case EM_GETLIMITTEXT: return e->limit;
    case EM_GETMODIFY: return e->modified;
    case EM_SETMODIFY: e->modified = wparam; return 0;
    case EM_SETREADONLY: w->style = wparam ? w->style | ES_READONLY : w->style & ~(u32)ES_READONLY; ce_InvalidateRect(h, 0, 0); return 1;
    case EM_GETPASSWORDCHAR: return e->password;
    case EM_SETPASSWORDCHAR: e->password = (WCHAR)wparam; lay_out(h); return 1;
    case EM_GETLINECOUNT: return e->lines;
    case EM_LINEINDEX: return wparam == ~0u ? e->line[line_of(e, e->caret)] : wparam < e->lines ? e->line[wparam] : ~0u;
    case EM_LINEFROMCHAR: return line_of(e, wparam == ~0u ? from(e) : wparam > e->n ? e->n : wparam);
    case EM_LINELENGTH: {
        if (wparam == ~0u) return from(e) - e->line[line_of(e, from(e))] + line_end(e, line_of(e, to(e))) - to(e);
        u32 k = line_of(e, wparam > e->n ? e->n : wparam);
        return line_end(e, k) - e->line[k];
    }
    case EM_GETLINE: {
        WCHAR *s = G(WCHAR, lparam);
        if (wparam >= e->lines) return 0;
        u32 n = line_end(e, wparam) - e->line[wparam], cap = *s;
        if (n > cap) n = cap;
        memcpy(s, e->s + e->line[wparam], n * 2);
        if (n < cap) s[n] = 0;
        return n;
    }
    case EM_GETFIRSTVISIBLELINE: return (u32)e->top;
    case EM_LINESCROLL: scroll_to(h, e->top + (int32_t)lparam, e->left + (int32_t)wparam * 6); show_caret(h, false); return multi(w);
    case EM_SCROLL: { u32 n = multi(w) ? scroll(h, true, wparam, 0) : 0; return n ? 1u << 16 | (n & 0xffff) : 0; }
    case EM_SCROLLCARET: show_caret(h, true); return 1;
    case EM_GETRECT: *G(rect_t, lparam) = e->box; return 0;
    case EM_SETRECT: case EM_SETRECTNP:
        if (!multi(w)) return 0;
        e->fixed = lparam != 0;
        if (lparam) e->box = *G(const rect_t, lparam);
        if (e->box.r <= e->box.l) e->box.r = e->box.l + 1;
        lay_out(h);
        return 0;
    case EM_SETMARGINS:
        if (wparam & 1) e->left_margin = lparam == ~0u ? 2 : (int32_t)(lparam & 0xffff);
        if (wparam & 2) e->right_margin = lparam == ~0u ? 2 : (int32_t)(lparam >> 16);
        lay_out(h);
        return 0;
    case EM_GETMARGINS: return two_words(e->left_margin, e->right_margin);
    case EM_SETTABSTOPS: e->tab = wparam && lparam && *G(const u32, lparam) ? (int32_t)*G(const u32, lparam) * 6 / 4 : 48; if (e->tab < 1) e->tab = 1; lay_out(h); return 1;
    case EM_POSFROMCHAR: { dc_t *d = open(h, e); point_t p = d ? place_of(w, e, d, wparam > e->n ? e->n : wparam) : (point_t){ 0, 0 }; done(h, d); return two_words(p.x, p.y); }
    case EM_CHARFROMPOS: { dc_t *d = open(h, e); u32 at = d ? at_place(w, e, d, (int16_t)lparam, (int16_t)(lparam >> 16)) : 0; done(h, d); return at | line_of(e, at) << 16; }
    default: break;
    }
    return ce_DefWindowProcW(h, message, wparam, lparam);
}
