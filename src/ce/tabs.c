/*
 * pico-pxa: tabs, SysTabControl32, and property sheets, whose pages are dialogs behind tabs. On a
 * Pocket PC a sheet has the whole screen and its tabs at the lower edge.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

/* ---- the tabs ---- */

enum { TCS_BOTTOM = 2, TCS_BUTTONS = 0x100, TCS_MULTILINE = 0x200, TCS_FIXEDWIDTH = 0x400, TCS_FOCUSONDOWN = 0x1000, TCS_OWNERDRAW = 0x2000, TCS_FOCUSNEVER = 0x8000 };
enum { TCM_GETIMAGELIST = 0x1302, TCM_SETIMAGELIST, TCM_GETITEMCOUNT, TCM_DELETEITEM = 0x1308, TCM_DELETEALLITEMS, TCM_GETITEMRECT, TCM_GETCURSEL, TCM_SETCURSEL, TCM_HITTEST, TCM_SETITEMEXTRA,
       TCM_ADJUSTRECT = 0x1328, TCM_SETITEMSIZE, TCM_REMOVEIMAGE, TCM_SETPADDING, TCM_GETROWCOUNT, TCM_GETCURFOCUS = 0x132f, TCM_SETCURFOCUS, TCM_SETMINTABWIDTH, TCM_HIGHLIGHTITEM = 0x1333,
       TCM_SETEXTENDEDSTYLE, TCM_GETEXTENDEDSTYLE, TCM_GETITEM = 0x133c, TCM_SETITEM, TCM_INSERTITEM };
enum { TCN_KEYDOWN = -550, TCN_SELCHANGE = -551, TCN_SELCHANGING = -552, ARROW = 14, EDGE = 2, INSET = 4 };
typedef struct { WCHAR *text; int32_t image; u32 param, state; int32_t x, w, row; } tab_t;      /* x: from the first one on */
typedef struct { tab_t *it; u32 n, room, font, images, ex; int32_t sel, first, rows, high, fix_w, fix_h, pad_x, pad_y, least; bool more; } tabs_t;               /* first, more: they do not all fit */
typedef struct { u32 mask, state, state_mask, text; int32_t cap, image; u32 param; } tcitem_t;                  /* a TCITEM */

static tabs_t *data(u32 h) { return control_data(h); }
static u32 dc_of(u32 h) { u32 hdc = ce_GetDC(h); if (data(h)->font) ce_SelectObject(hdc, data(h)->font); return hdc; }
static void lay_out(u32 h) {
    tabs_t *t = data(h);
    const window_t *w = window_of(h);
    const int32_t room = control_rect(w).r - EDGE;
    u32 hdc = dc_of(h);
    int32_t iw = 0, ih = 0, x = 0, row = 0, tall = gdi_text_height(gdi_dc(hdc));
    images_size(t->images, &iw, &ih);
    t->high = t->fix_h ? t->fix_h : (tall > ih ? tall : ih) + 2 * t->pad_y;
    for (u32 i = 0; i < t->n; i++) {
        tab_t *b = &t->it[i];
        b->w = w->style & TCS_FIXEDWIDTH && t->fix_w ? t->fix_w : control_width(hdc, b->text) + 2 * t->pad_x + (t->images && b->image >= 0 ? iw + 3 : 0);
        if (!(w->style & TCS_FIXEDWIDTH) && b->w < t->least) b->w = t->least;
        if (w->style & TCS_MULTILINE && x && x + b->w > room) { x = 0; row++; }
        b->x = x;
        b->row = row;
        x += b->w;
    }
    ce_ReleaseDC(h, hdc);
    t->rows = t->n ? row + 1 : 0;
    t->more = !(w->style & TCS_MULTILINE) && x > room;
    if (!t->more) t->first = 0;
    ce_InvalidateRect(h, 0, 0);
}
static rect_t tab_rect(u32 h, u32 i) {
    const tabs_t *t = data(h);
    const tab_t *b = &t->it[i];
    rect_t all = control_rect(window_of(h));
    int32_t last = t->sel >= 0 && t->sel < (int32_t)t->n ? t->it[t->sel].row : t->rows - 1, row = (b->row - last - 1 + 2 * t->rows) % t->rows;             /* the row with the chosen one is next to the page */
    int32_t x = EDGE + b->x - (t->first < (int32_t)t->n ? t->it[t->first].x : 0), y = window_of(h)->style & TCS_BOTTOM ? all.b - EDGE - (row + 1) * t->high : EDGE + row * t->high;
    return (rect_t){ x, y, x + b->w, y + t->high };
}
static rect_t page_rect(u32 h) {                /* with its edge */
    const tabs_t *t = data(h);
    rect_t r = control_rect(window_of(h));
    int32_t n = (t->rows ? t->rows : 1) * t->high + EDGE;
    if (window_of(h)->style & TCS_BOTTOM) r.b -= n; else r.t += n;
    return r;
}
static rect_t arrow_rect(u32 h, bool right) {
    const tabs_t *t = data(h);
    rect_t r = control_rect(window_of(h));
    int32_t y = window_of(h)->style & TCS_BOTTOM ? r.b - EDGE - t->high : EDGE;
    return (rect_t){ r.r - (right ? 1 : 2) * ARROW, y + (t->high - ARROW) / 2, r.r - (right ? 0 : 1) * ARROW, y + (t->high - ARROW) / 2 + ARROW };
}
static int32_t end_of(u32 h) { return data(h)->more ? arrow_rect(h, false).l : control_rect(window_of(h)).r; }
static bool can_more(u32 h) { const tabs_t *t = data(h); return t->more && t->n && tab_rect(h, t->n - 1).r > end_of(h); }
static int32_t hit(u32 h, int32_t x, int32_t y) {
    const tabs_t *t = data(h);
    if (x < end_of(h)) for (u32 i = 0; i < t->n; i++) { rect_t r = tab_rect(h, i); if (rect_has(&r, x, y)) return (int32_t)i; }
    return -1;
}
static void draw_tab(u32 h, u32 hdc, u32 i) {
    const tabs_t *t = data(h);
    const window_t *w = window_of(h);
    const tab_t *b = &t->it[i];
    const bool sel = (int32_t)i == t->sel, low = w->style & TCS_BOTTOM, button = w->style & TCS_BUTTONS;
    dc_t *d = gdi_dc(hdc);
    rect_t r = tab_rect(h, i);
    int32_t iw = 0, ih = 0;
    const u32 face = gdi_system_color(COLOR_BTNFACE);
    if (!d || r.l >= end_of(h) || r.r <= 0) return;
    if (button) ce_DrawEdge(hdc, P(&r), sel ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_MIDDLE);
    else {
        if (sel) { r.l -= 2; r.r += 2; if (low) { r.t -= 2; r.b += 2; } else { r.t -= 2; r.b += 2; } }          /* larger than the others, and one with the page */
        gdi_fill(d, &(rect_t){ r.l + 1, r.t + (low ? 0 : 1), r.r - 1, r.b - (low ? 1 : 0) }, face);
        gdi_fill(d, &(rect_t){ r.l, r.t + (low ? 0 : 2), r.l + 1, r.b - (low ? 2 : 0) }, 0xffffff);
        if (low) gdi_fill(d, &(rect_t){ r.l + 2, r.b - 1, r.r - 2, r.b }, 0); else gdi_fill(d, &(rect_t){ r.l + 2, r.t, r.r - 2, r.t + 1 }, 0xffffff);
        gdi_fill(d, &(rect_t){ r.r - 2, r.t + (low ? 0 : 1), r.r - 1, r.b - (low ? 1 : 0) }, 0x808080);
        gdi_fill(d, &(rect_t){ r.r - 1, r.t + (low ? 0 : 2), r.r, r.b - (low ? 2 : 0) }, 0);
    }
    if (w->style & TCS_OWNERDRAW) {
        rect_t in = { r.l + 2, r.t + 2, r.r - 2, r.b - 2 };
        drawitem_t s = { 101, w->id, i, ODA_DRAWENTIRE, sel ? ODS_SELECTED : 0, h, hdc, in, b->param };         /* ODT_TAB */
        gwe_send(w->parent->h, WM_DRAWITEM, w->id, P(&s));
        return;
    }
    rect_t in = tab_rect(h, i);
    if (sel && !button) in = rect_moved(&in, 0, low ? 1 : -1);
    if (t->images && b->image >= 0 && images_size(t->images, &iw, &ih)) {
        int32_t text = control_width(hdc, b->text), x = in.l + (in.r - in.l - text - iw - 3) / 2;
        images_draw(t->images, b->image, hdc, x, in.t + (in.b - in.t - ih) / 2, ILD_TRANSPARENT);
        in.l = x + iw + 3;
        in.r = in.l + text;
    }
    if (b->text) {
        ce_SetTextColor(hdc, ce_GetSysColor(b->state & 2 ? COLOR_HIGHLIGHT : COLOR_BTNTEXT));
        control_text(hdc, b->text, ~0u, &in, DT_SINGLELINE | DT_VCENTER | DT_CENTER, w->style & WS_DISABLED);
    }
    if (sel && focus == w) { rect_t f = tab_rect(h, i); f = (rect_t){ f.l + 2, f.t + 1, f.r - 2, f.b - 1 }; ce_SetTextColor(hdc, 0); ce_DrawFocusRect(hdc, P(&f)); }
}
static void draw(u32 h, u32 hdc) {
    const tabs_t *t = data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!t || !d) return;
    rect_t all = control_rect(w), page = page_rect(h);
    gdi_fill(d, &all, gdi_system_color(COLOR_BTNFACE));
    if (t->font) ce_SelectObject(hdc, t->font);
    if (!(w->style & TCS_BUTTONS) && page.t < page.b) ce_DrawEdge(hdc, P(&page), EDGE_RAISED, BF_RECT);
    if (t->more) gdi_clip_more(d, &(rect_t){ 0, 0, end_of(h), all.b });
    for (int32_t i = t->first > 0 ? t->first - 1 : 0; (t = data(h)) && i < (int32_t)t->n; i++) if (i != t->sel) draw_tab(h, hdc, (u32)i);
    if ((t = data(h)) && t->sel >= 0 && t->sel < (int32_t)t->n) draw_tab(h, hdc, (u32)t->sel);
    if (!(t = data(h)) || !(d = gdi_dc(hdc))) return;
    gdi_clip_again(d);
    if (!t->more) return;
    rect_t l = arrow_rect(h, false), r = arrow_rect(h, true);
    control_part(d, &l, DFC_SCROLL, 2 | (t->first ? 0 : DFCS_INACTIVE));
    control_part(d, &r, DFC_SCROLL, 3 | (can_more(h) ? 0 : DFCS_INACTIVE));
}
static void see(u32 h, int32_t i) {             /* a chosen one is among those that are to be seen */
    tabs_t *t = data(h);
    if (!t->more || i < 0 || i >= (int32_t)t->n) return;
    if (i < t->first) t->first = i;
    while (t->first < i && tab_rect(h, (u32)i).r > end_of(h)) t->first++;
}
static void choose(u32 h, int32_t i) {          /* by the user */
    tabs_t *t = data(h);
    if (i < 0 || i >= (int32_t)t->n || i == t->sel) return;
    if (control_tell(h, TCN_SELCHANGING, NULL) || !(t = data(h)) || i >= (int32_t)t->n) return;
    t->sel = i;
    see(h, i);
    ce_InvalidateRect(h, 0, 0);
    control_tell(h, TCN_SELCHANGE, NULL);
}
static void take(tab_t *b, const tcitem_t *q) {
    if (q->mask & 1) { if (b->text) plat_free(b->text); b->text = q->text ? control_copied(G(const WCHAR, q->text)) : NULL; }
    if (q->mask & 2) b->image = q->image;
    if (q->mask & 8) b->param = q->param;
    if (q->mask & 0x10) b->state = (b->state & ~q->state_mask) | (q->state & q->state_mask);
}
u32 tab_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    tabs_t *t = data(h);
    if (!t && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t x = (int16_t)lparam, y = (int16_t)(lparam >> 16);
    u32 was;
    switch (message) {
    case WM_CREATE:
        if (!(t = control_new(h, sizeof *t))) return ~0u;
        t->sel = -1;
        t->pad_x = 6;
        t->pad_y = 3;
        lay_out(h);
        return 0;
    case WM_NCDESTROY: for (u32 i = 0; i < t->n; i++) if (t->it[i].text) plat_free(t->it[i].text); if (t->it) plat_free(t->it); control_free(h); return 0;
    case WM_SIZE: case WM_STYLECHANGED: lay_out(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, draw); return 0;
    case WM_SETFONT: t->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; lay_out(h); return 0;
    case WM_GETFONT: return t->font;
    case WM_SETFOCUS: case WM_KILLFOCUS: if (t->sel >= 0 && t->sel < (int32_t)t->n) { rect_t r = tab_rect(h, (u32)t->sel); ce_InvalidateRect(h, P(&r), 0); } return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_NCHITTEST: {                        /* the page belongs to what lies behind it */
        rect_t r = page_rect(h);
        const window_t *w = window_of(h);
        return !(w->style & TCS_BUTTONS) && rect_has(&r, x - w->client.l, y - w->client.t) ? (u32)HTTRANSPARENT : HTCLIENT;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        if (t->more && x >= end_of(h)) {
            rect_t l = arrow_rect(h, false), r = arrow_rect(h, true);
            if (rect_has(&l, x, y) && t->first) t->first--; else if (rect_has(&r, x, y) && can_more(h)) t->first++;
            ce_InvalidateRect(h, 0, 0);
            return 0;
        }
        int32_t i = hit(h, x, y);
        u32 style = window_of(h)->style;
        if (i < 0) return 0;
        if (!(style & TCS_FOCUSNEVER) && (i == t->sel || style & TCS_FOCUSONDOWN)) { ce_SetFocus(h); if (!data(h)) return 0; }
        choose(h, i);
        if (data(h)) control_tell(h, NM_CLICK, NULL);
        return 0;
    }
    case WM_RBUTTONUP: control_tell(h, NM_RCLICK, NULL); return 0;
    case WM_KEYDOWN: {
        struct { nmhdr_t n; u32 vk, flags; } k = { .vk = wparam };
        control_tell(h, TCN_KEYDOWN, &k.n);
        if (!(t = data(h))) return 0;
        if (wparam == VK_LEFT || wparam == VK_UP) choose(h, t->sel - 1); else if (wparam == VK_RIGHT || wparam == VK_DOWN) choose(h, t->sel + 1);
        else if (wparam == VK_HOME) choose(h, 0); else if (wparam == VK_END) choose(h, (int32_t)t->n - 1);
        return 0;
    }
    case TCM_GETITEMCOUNT: return t->n;
    case TCM_INSERTITEM: {
        u32 i = wparam > t->n ? t->n : wparam;
        tab_t *p = control_grown(t->it, t->n, &t->room, sizeof *p);
        if (!p) return ~0u;
        t->it = p;
        memmove(p + i + 1, p + i, (t->n++ - i) * sizeof *p);
        p[i] = (tab_t){ .image = -1 };
        take(&p[i], G(const tcitem_t, lparam));
        if (t->sel < 0) t->sel = 0; else if (t->sel >= (int32_t)i && t->n > 1) t->sel++;
        lay_out(h);
        return i;
    }
    case TCM_DELETEITEM:
        if (wparam >= t->n) return 0;
        if (t->it[wparam].text) plat_free(t->it[wparam].text);
        memmove(t->it + wparam, t->it + wparam + 1, (--t->n - wparam) * sizeof *t->it);
        if (t->sel == (int32_t)wparam) t->sel = -1; else if (t->sel > (int32_t)wparam) t->sel--;
        if (t->first >= (int32_t)t->n) t->first = 0;
        lay_out(h);
        return 1;
    case TCM_DELETEALLITEMS: for (u32 i = 0; i < t->n; i++) if (t->it[i].text) plat_free(t->it[i].text); t->n = 0; t->sel = -1; t->first = 0; lay_out(h); return 1;
    case TCM_GETITEM: {
        tcitem_t *q = G(tcitem_t, lparam);
        if (wparam >= t->n) return 0;
        const tab_t *b = &t->it[wparam];
        if (q->mask & 1 && q->text && q->cap > 0) {
            u32 n = b->text ? ce_wide_length(b->text) : 0;
            if (n > (u32)q->cap - 1) n = (u32)q->cap - 1;
            if (n) memcpy(G(WCHAR, q->text), b->text, n * 2);
            G(WCHAR, q->text)[n] = 0;
        }
        if (q->mask & 2) q->image = b->image;
        if (q->mask & 8) q->param = b->param;
        if (q->mask & 0x10) q->state = b->state & q->state_mask;
        return 1;
    }
    case TCM_SETITEM: if (wparam >= t->n) return 0; take(&t->it[wparam], G(const tcitem_t, lparam)); lay_out(h); return 1;
    case TCM_GETITEMRECT: if (wparam >= t->n) return 0; *G(rect_t, lparam) = tab_rect(h, wparam); return 1;
    case TCM_GETCURSEL: case TCM_GETCURFOCUS: return (u32)t->sel;
    case TCM_SETCURSEL: was = (u32)t->sel; if ((int32_t)wparam < -1 || (int32_t)wparam >= (int32_t)t->n) return ~0u; t->sel = (int32_t)wparam; see(h, t->sel); ce_InvalidateRect(h, 0, 0); return was;
    case TCM_SETCURFOCUS: choose(h, (int32_t)wparam); return 0;
    case TCM_HITTEST: { struct { point_t at; u32 flags; } *q = G(void, lparam); int32_t i = hit(h, q->at.x, q->at.y); q->flags = i < 0 ? 1 : 6; return (u32)i; }
    case TCM_ADJUSTRECT: {
        rect_t *r = G(rect_t, lparam);
        int32_t n = (t->rows ? t->rows : 1) * t->high + EDGE, sign = wparam ? -1 : 1, up = window_of(h)->style & TCS_BOTTOM ? 0 : n, down = n - up;
        *r = (rect_t){ r->l + sign * INSET, r->t + sign * (up + INSET), r->r - sign * INSET, r->b - sign * (down + INSET) };
        return 0;
    }
    case TCM_SETITEMSIZE: was = two_words(t->fix_w, t->high); t->fix_w = (int16_t)lparam; t->fix_h = (int16_t)(lparam >> 16); lay_out(h); return was;
    case TCM_SETPADDING: t->pad_x = (int16_t)lparam; t->pad_y = (int16_t)(lparam >> 16); lay_out(h); return 0;
    case TCM_SETMINTABWIDTH: was = (u32)t->least; t->least = (int32_t)lparam < 0 ? 0 : (int32_t)lparam; lay_out(h); return was;
    case TCM_GETROWCOUNT: return (u32)t->rows;
    case TCM_GETIMAGELIST: return t->images;
    case TCM_SETIMAGELIST: was = t->images; t->images = lparam; lay_out(h); return was;
    case TCM_REMOVEIMAGE: ce_ImageList_Remove(t->images, wparam); for (u32 i = 0; i < t->n; i++) if (t->it[i].image == (int32_t)wparam) t->it[i].image = -1; else if (t->it[i].image > (int32_t)wparam) t->it[i].image--; lay_out(h); return 0;
    case TCM_HIGHLIGHTITEM: if (wparam >= t->n) return 0; t->it[wparam].state = (t->it[wparam].state & ~2u) | (lparam & 0xffff ? 2 : 0); ce_InvalidateRect(h, 0, 0); return 1;
    case TCM_SETEXTENDEDSTYLE: was = t->ex; t->ex = wparam ? (was & ~wparam) | (lparam & wparam) : lparam; return was;
    case TCM_GETEXTENDEDSTYLE: return t->ex;
    case TCM_SETITEMEXTRA: return 1;
    default: return common_proc(h, message, wparam, lparam);
    }
}

/* ---- property sheets ---- */

enum { PSP_DLGINDIRECT = 1, PSP_USETITLE = 8, PSP_USECALLBACK = 0x80, PSP_PREMATURE = 0x400, PSH_PROPTITLE = 1, PSH_PROPSHEETPAGE = 8, PSH_WIZARD = 0x20, PSH_USEPSTARTPAGE = 0x40, PSH_USECALLBACK = 0x100, PSH_MODELESS = 0x400, PSH_MAXIMIZE = 0x2000 };
enum { PSN_SETACTIVE = -200, PSN_KILLACTIVE = -201, PSN_APPLY = -202, PSN_RESET = -203, PSN_WIZBACK = -206, PSN_WIZNEXT = -207, PSN_WIZFINISH = -208, PSN_QUERYCANCEL = -209 };
enum { PSM_SETCURSEL = 0x465, PSM_REMOVEPAGE, PSM_ADDPAGE, PSM_CHANGED, PSM_RESTARTWINDOWS, PSM_REBOOTSYSTEM, PSM_CANCELTOCLOSE, PSM_QUERYSIBLINGS, PSM_UNCHANGED, PSM_APPLY, PSM_SETWIZBUTTONS = 0x470,
       PSM_PRESSBUTTON, PSM_SETCURSELID, PSM_GETTABCONTROL = 0x474, PSM_ISDIALOGMESSAGE, PSM_GETCURRENTPAGEHWND, PSM_SETTITLE = 0x478, PSM_SETFINISHTEXT };
enum { IDOK = 1, IDCANCEL, ID_TABS = 0x3020, ID_BACK = 0x3023, ID_NEXT, ID_FINISH, PAGE_MARK = 0x45474150, PAGES = 32, RT_DIALOG = 5 };
typedef struct { u32 size, flags, instance, template, icon, title, proc, param, callback, users; } psp_t;       /* a PROPSHEETPAGE; there may be more behind it */
typedef struct { u32 mark, h; WCHAR title[64]; bool changed; psp_t p; } page_t;                                 /* a HPROPSHEETPAGE */
typedef struct { u32 size, flags, parent, instance, icon, caption, n, start, pages, callback; } psh_t;          /* a PROPSHEETHEADER */
typedef struct { page_t *page[PAGES]; u32 n, flags, tabs, callback, wizard; int32_t at; u32 result; bool closed; } sheet_t;            /* wizard: PSWIZB_xxx */

static page_t *page_of(u32 p) { page_t *g = p ? G(page_t, p) : NULL; return g && !(P(g) & 7) && g->mark == PAGE_MARK ? g : NULL; }
static sheet_t *sheet_of(u32 h) { window_t *w = gwe_get(h, OBJ_WINDOW); return w && w->dialog ? (sheet_t *)(uintptr_t)w->extra[2] : NULL; }        /* DWL_USER */
static const uint16_t *template_of(const page_t *g) {
    u32 size;
    return g->p.flags & PSP_DLGINDIRECT ? G(const uint16_t, g->p.template) : resource_load(g->p.instance, g->p.template, RT_DIALOG, &size);
}
/* A name that is a string's or a resource's; none: the dialog's own */
static void name_of(u32 instance, u32 name, const uint16_t *t, WCHAR *to, u32 cap) {
    u32 ce_LoadStringW(u32 module, u32 id, u32 to, u32 cap);
    to[0] = 0;
    if (name && !(name >> 16)) { ce_LoadStringW(instance, name, P(to), cap); return; }
    const WCHAR *s = name ? G(const WCHAR, name) : NULL;
    if (!s && t) {                              /* after the menu and the class */
        const uint16_t *p = t + (t[1] == 0xffff ? 13 : 9);
        for (u32 k = 0; k < 2; k++) if (*p == 0xffff) p += 2; else while (*p++) { }
        s = p;
    }
    if (!s) return;
    u32 n = ce_wide_length(s);
    if (n > cap - 1) n = cap - 1;
    memcpy(to, s, n * 2);
    to[n] = 0;
}
u32 ce_CreatePropertySheetPageW(u32 from) {
    const psp_t *q = G(const psp_t, from);
    if (!q || q->size < 32 || q->size > 4096) { ce_last_error = 87; return 0; }
    page_t *g = plat_alloc(sizeof *g + q->size, 8);
    if (!g) return 0;
    memset(g, 0, sizeof *g);
    g->mark = PAGE_MARK;
    memcpy(&g->p, q, q->size);
    if (!(g->p.flags & PSP_USECALLBACK) || q->size < 36) { g->p.flags &= ~(u32)PSP_USECALLBACK; g->p.callback = q->size < 36 ? 0 : g->p.callback; }
    name_of(q->instance, q->flags & PSP_USETITLE ? q->title : 0, template_of(g), g->title, 64);
    return P(g);
}
u32 ce_DestroyPropertySheetPage(u32 p) {
    page_t *g = page_of(p);
    if (!g) return 0;
    if (g->p.flags & PSP_USECALLBACK) xlat_call(0, 1, P(&g->p), 0, g->p.callback);              /* PSPCB_RELEASE */
    g->mark = 0;
    plat_free(g);
    return 1;
}
static int32_t tell_page(u32 h, const page_t *g, int32_t code, u32 param) {
    struct { nmhdr_t n; u32 param; } m = { { h, 0, code }, param };
    return g && gwe_get(g->h, OBJ_WINDOW) ? (int32_t)gwe_send(g->h, WM_NOTIFY, 0, P(&m)) : 0;
}
static rect_t room_of(const sheet_t *s, u32 h) {                /* where a page is */
    rect_t r = control_rect(window_of(s->tabs));
    if (s->flags & PSH_WIZARD) { r = control_rect(window_of(h)); r.b -= 30; return r; }
    gwe_send(s->tabs, TCM_ADJUSTRECT, 0, P(&r));
    window_t *t = window_of(s->tabs), *w = window_of(h);
    return rect_moved(&r, t->client.l - w->client.l, t->client.t - w->client.t);
}
static void wizard_buttons(u32 h) {
    const sheet_t *s = sheet_of(h);
    static const uint16_t ids[3] = { ID_BACK, ID_NEXT, ID_FINISH };
    if (!(s->flags & PSH_WIZARD)) return;
    bool end = s->wizard & 12;                  /* PSWIZB_FINISH, DISABLEDFINISH: in the place of Next */
    ce_EnableWindow(ce_GetDlgItem(h, ids[0]), s->wizard & 1);
    ce_EnableWindow(ce_GetDlgItem(h, ids[1]), s->wizard & 2);
    ce_EnableWindow(ce_GetDlgItem(h, ids[2]), s->wizard & 4);
    ce_ShowWindow(ce_GetDlgItem(h, ids[1]), end ? 0 : 5);
    ce_ShowWindow(ce_GetDlgItem(h, ids[2]), end ? 5 : 0);
    gwe_send(h, DM_SETDEFID, end ? ID_FINISH : ID_NEXT, 0);
}
static bool make_page(u32 h, u32 i) {
    sheet_t *s = sheet_of(h);
    page_t *g = s->page[i];
    if (gwe_get(g->h, OBJ_WINDOW)) return true;
    if (g->p.flags & PSP_USECALLBACK && !xlat_call(0, 2, P(&g->p), 0, g->p.callback)) return false;             /* PSPCB_CREATE */
    const uint16_t *t = template_of(g);
    u32 e = t ? dialog_page(g->p.instance, t, h, g->p.proc, P(&g->p)) : 0;
    if (!sheet_of(h) || !e) return false;
    g->h = e;
    rect_t r = room_of(s, h);
    ce_SetWindowPos(e, 0, r.l, r.t, r.r - r.l, r.b - r.t, SWP_NOACTIVATE);                /* above the tabs */
    return gwe_get(e, OBJ_WINDOW);
}
/* To another page. ask: the one that is there may say no */
static bool turn(u32 h, int32_t i, bool ask) {
    sheet_t *s = sheet_of(h);
    if (i < 0 || i >= (int32_t)s->n) return false;
    if (i == s->at) return true;
    page_t *was = s->at >= 0 ? s->page[s->at] : NULL;
    if (ask && was && tell_page(h, was, PSN_KILLACTIVE, 0)) return false;
    int32_t step = i >= s->at ? 1 : -1;
    for (u32 tries = 0; tries < PAGES && (s = sheet_of(h)); tries++) {
        if (i < 0 || i >= (int32_t)s->n || !make_page(h, (u32)i)) return false;
        int32_t r = tell_page(h, s->page[i], PSN_SETACTIVE, 0);                 /* 0: it is; -1: the next one; else a page's number */
        if (!(s = sheet_of(h))) return false;
        if (!r) break;
        if (r == -1) i += step;
        else { u32 k = 0; while (k < s->n && s->page[k]->p.template != (u32)r) k++; if (k == s->n) break; i = (int32_t)k; }
    }
    if (!s || i < 0 || i >= (int32_t)s->n) return false;
    const u32 e = s->page[i]->h;
    s->at = i;
    gwe_send(s->tabs, TCM_SETCURSEL, (u32)i, 0);
    ce_SetWindowPos(e, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    if (was && gwe_get(was->h, OBJ_WINDOW) && was->h != e) ce_ShowWindow(was->h, 0);
    if (!(s = sheet_of(h))) return false;
    if (s->flags & PSH_WIZARD) wizard_buttons(h);
    if (!focus || !window_inside(focus, window_of(s->tabs))) { u32 ce_GetNextDlgTabItem(u32 h, u32 c, u32 back), first = ce_GetNextDlgTabItem(e, 0, 0); if (active && active->h == h) ce_SetFocus(first ? first : s->tabs); }
    return sheet_of(h);
}
static void leave(u32 h, u32 result) {
    sheet_t *s = sheet_of(h);
    s->closed = true;
    s->result = result;
    if (s->flags & PSH_MODELESS) ce_ShowWindow(h, 0); else ce_EndDialog(h, result);
}
static bool apply(u32 h, bool last) {           /* false: a page does not agree */
    sheet_t *s = sheet_of(h);
    if (s->at >= 0 && tell_page(h, s->page[s->at], PSN_KILLACTIVE, 0)) return false;
    for (u32 i = 0; (s = sheet_of(h)) && i < s->n; i++) {
        if (!gwe_get(s->page[i]->h, OBJ_WINDOW)) continue;
        int32_t r = tell_page(h, s->page[i], PSN_APPLY, last);
        if (!(s = sheet_of(h))) return false;
        if (r == 1 || r == 2) { if (r == 1) turn(h, (int32_t)i, false); return false; }         /* PSNRET_INVALID, INVALID_NOCHANGEPAGE */
    }
    return s;
}
static void finish(u32 h, u32 id) {
    sheet_t *s = sheet_of(h);
    if (id == IDOK) { if (apply(h, true) && sheet_of(h)) leave(h, sheet_of(h)->result ? sheet_of(h)->result : 1); return; }
    if (s->at >= 0 && tell_page(h, s->page[s->at], PSN_QUERYCANCEL, 0)) return;
    for (u32 i = 0; (s = sheet_of(h)) && i < s->n; i++) tell_page(h, s->page[i], PSN_RESET, 1);
    if (s) leave(h, 0);
}
static void wizard(u32 h, u32 id) {
    sheet_t *s = sheet_of(h);
    int32_t r = tell_page(h, s->page[s->at], id == ID_BACK ? PSN_WIZBACK : id == ID_NEXT ? PSN_WIZNEXT : PSN_WIZFINISH, 0), to = s->at + (id == ID_BACK ? -1 : 1);
    if (!(s = sheet_of(h)) || r == -1 || (id == ID_FINISH && r)) return;
    if (id == ID_FINISH) { leave(h, 1); return; }
    if (r) for (u32 i = 0; i < s->n; i++) if (s->page[i]->p.template == (u32)r) to = (int32_t)i;
    turn(h, to, true);
}
static u32 add_page(sheet_t *s, page_t *g) {
    if (!g || s->n == PAGES) return 0;
    s->page[s->n++] = g;
    gwe_send(s->tabs, TCM_INSERTITEM, s->n - 1, P(&((tcitem_t){ .mask = 1, .text = P(g->title) })));
    return 1;
}
static u32 sheet_message(u32 h, u32 message, u32 wparam, u32 lparam) {
    sheet_t *s = sheet_of(h);
    switch (message) {
    case PSM_SETCURSEL: { int32_t i = (int32_t)wparam; if (lparam) for (u32 k = 0; k < s->n; k++) if (P(s->page[k]) == lparam) i = (int32_t)k; return turn(h, i, true); }
    case PSM_SETCURSELID: for (u32 k = 0; k < s->n; k++) if (s->page[k]->p.template == lparam) return turn(h, (int32_t)k, true); return 0;
    case PSM_ADDPAGE: return add_page(s, page_of(lparam));
    case PSM_REMOVEPAGE: {
        u32 i = wparam;
        if (lparam) for (i = 0; i < s->n && P(s->page[i]) != lparam; ) i++;
        if (i >= s->n) return 0;
        page_t *g = s->page[i];
        if (s->at == (int32_t)i) { if (s->n > 1) turn(h, i ? (int32_t)i - 1 : 1, false); if (!(s = sheet_of(h))) return 0; }
        if (gwe_get(g->h, OBJ_WINDOW)) ce_DestroyWindow(g->h);
        if (!(s = sheet_of(h))) return 0;
        memmove(&s->page[i], &s->page[i + 1], (--s->n - i) * sizeof *s->page);
        if (s->at > (int32_t)i) s->at--; else if (s->at == (int32_t)i) s->at = -1;
        gwe_send(s->tabs, TCM_DELETEITEM, i, 0);
        gwe_send(s->tabs, TCM_SETCURSEL, (u32)s->at, 0);
        ce_DestroyPropertySheetPage(P(g));
        return 1;
    }
    case PSM_CHANGED: case PSM_UNCHANGED: for (u32 k = 0; k < s->n; k++) if (s->page[k]->h == wparam) s->page[k]->changed = message == PSM_CHANGED; return 0;
    case PSM_RESTARTWINDOWS: s->result = 2; return 0;           /* ID_PSRESTARTWINDOWS */
    case PSM_REBOOTSYSTEM: s->result = 3; return 0;
    case PSM_CANCELTOCLOSE: return 0;
    case PSM_QUERYSIBLINGS: for (u32 k = 0; (s = sheet_of(h)) && k < s->n; k++) if (gwe_get(s->page[k]->h, OBJ_WINDOW)) { u32 r = gwe_send(s->page[k]->h, message, wparam, lparam); if (r) return r; } return 0;
    case PSM_APPLY: return apply(h, false);
    case PSM_SETWIZBUTTONS: s->wizard = lparam; wizard_buttons(h); return 0;
    case PSM_SETFINISHTEXT: if (s->flags & PSH_WIZARD) { s->wizard = 4; wizard_buttons(h); if (lparam) ce_SetWindowTextW(ce_GetDlgItem(h, ID_FINISH), lparam); } return 0;
    case PSM_PRESSBUTTON: { static const uint16_t ids[6] = { ID_BACK, ID_NEXT, ID_FINISH, IDOK, 0, IDCANCEL }; if (wparam == 4) return apply(h, false); if (wparam < 6) gwe_post(h, WM_COMMAND, ids[wparam], 0); return 1; }
    case PSM_GETTABCONTROL: return s->tabs;
    case PSM_ISDIALOGMESSAGE: return ce_IsDialogMessageW(h, lparam);
    case PSM_GETCURRENTPAGEHWND: return s->closed || s->at < 0 ? 0 : s->page[s->at]->h;          /* NULL: a modeless one is ready to be destroyed */
    case PSM_SETTITLE: { WCHAR t[64]; name_of(0, lparam, NULL, t, 64); return ce_SetWindowTextW(h, P(t)); }
    default: return 0;
    }
}
static u32 sheet_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    sheet_t *s = sheet_of(h);
    if (!s) return 0;
    switch (message) {
    case WM_COMMAND:
        if (wparam == IDOK || wparam == IDCANCEL) { if (wparam == IDOK && s->flags & PSH_WIZARD) return 1; finish(h, wparam); return 1; }
        if (wparam >= ID_BACK && wparam <= ID_FINISH && s->at >= 0) { wizard(h, wparam); return 1; }
        return 0;
    case WM_NOTIFY: {
        const nmhdr_t *n = G(const nmhdr_t, lparam);
        if (n->from != s->tabs) return 0;
        if (n->code == TCN_SELCHANGING) { bool no = s->at >= 0 && tell_page(h, s->page[s->at], PSN_KILLACTIVE, 0); if (sheet_of(h)) window_of(h)->extra[0] = no; return 1; }
        if (n->code == TCN_SELCHANGE && !turn(h, (int32_t)gwe_send(s->tabs, TCM_GETCURSEL, 0, 0), false) && (s = sheet_of(h))) gwe_send(s->tabs, TCM_SETCURSEL, (u32)s->at, 0);
        return 1;
    }
    case WM_SIZE:
        if (!s->tabs || !window_of(s->tabs)) return 0;
        if (!(s->flags & PSH_WIZARD)) ce_MoveWindow(s->tabs, 0, 0, (int16_t)lparam, (int16_t)(lparam >> 16), 1);
        for (u32 i = 0; (s = sheet_of(h)) && i < s->n; i++) if (gwe_get(s->page[i]->h, OBJ_WINDOW)) { rect_t r = room_of(s, h); ce_SetWindowPos(s->page[i]->h, 0, r.l, r.t, r.r - r.l, r.b - r.t, SWP_NOZORDER | SWP_NOACTIVATE); }
        return 0;
    case WM_NCDESTROY:
        window_of(h)->extra[2] = 0;
        for (u32 i = 0; i < s->n; i++) ce_DestroyPropertySheetPage(P(s->page[i]));
        plat_free(s);
        return 0;
    default:
        if (message < PSM_SETCURSEL || message > PSM_SETFINISHTEXT) return 0;
        u32 r = sheet_message(h, message, wparam, lparam);
        if (gwe_get(h, OBJ_WINDOW)) window_of(h)->extra[0] = r;                 /* DWL_MSGRESULT */
        return 1;
    }
}
u32 ce_PropertySheetW(u32 header) {
    const psh_t *q = G(const psh_t, header);
    if (!q || !gwe_start() || !q->n || q->n > PAGES) return ~0u;
    common_start();
    const psh_t p = *q;
    const bool modal = !(p.flags & PSH_MODELESS), wiz = p.flags & PSH_WIZARD, shell = shell_top() || p.flags & PSH_MAXIMIZE;
    sheet_t *s = plat_alloc(sizeof *s, 8);
    if (!s) return ~0u;
    memset(s, 0, sizeof *s);
    s->flags = p.flags;
    s->at = -1;
    s->wizard = 3;
    page_t *page[PAGES];
    point_t most = { 100, 60 };
    u32 n = 0;
    for (u32 i = 0, at = p.pages; i < p.n; i++) {
        page_t *g = p.flags & PSH_PROPSHEETPAGE ? page_of(ce_CreatePropertySheetPageW(at)) : page_of(G(const u32, p.pages)[i]);
        if (p.flags & PSH_PROPSHEETPAGE) at += G(const psp_t, at)->size;
        const uint16_t *t = g ? template_of(g) : NULL;
        if (!t) { if (g) ce_DestroyPropertySheetPage(P(g)); continue; }
        point_t z = dialog_size(t);
        if (z.x > most.x) most.x = z.x;
        if (z.y > most.y) most.y = z.y;
        page[n++] = g;
    }
    if (!n) { plat_free(s); return ~0u; }
    WCHAR title[80] = u"";
    name_of(p.instance, p.caption, NULL, title, 64);
    if (p.flags & PSH_PROPTITLE) { u32 k = ce_wide_length(title); memcpy(title + k, u" Properties", 24); }
    uint16_t dummy[12] = { 0 };                 /* a DLGTEMPLATE: the program may change the style in it */
    u32 style = (u32)WS_POPUP | (shell ? 0 : (u32)(WS_CAPTION | WS_SYSMENU)), ex = shell ? (u32)WS_EX_CAPTIONOKBTN : (u32)(wiz ? 0 : WS_EX_CAPTIONOKBTN) | WS_EX_DLGMODALFRAME;
    memcpy(dummy, &style, 4);
    memcpy(dummy + 2, &ex, 4);
    if (p.flags & PSH_USECALLBACK && p.callback) {
        xlat_call(0, 2, P(dummy), 0, p.callback);               /* PSCB_PRECREATE */
        memcpy(&style, dummy, 4);
        memcpy(&ex, dummy + 2, 4);
        WCHAR other[64] = u"";
        if (shell && (xlat_call(0, 4, P(other), 0, p.callback), other[0])) memcpy(title, other, sizeof other);  /* PSCB_GETTITLE */
        title[63] = 0;
    }
    rect_t r = { 0, 0, most.x + 2 * INSET, most.y + 2 * INSET + (wiz ? 30 : 22) }, all = { 0, shell_top(), gdi_screen_rect.r, gdi_screen_rect.b };
    if (shell) r = all;
    else {
        ce_AdjustWindowRectEx(P(&r), style, 0, ex);
        r = rect_moved(&r, (all.r - (r.r - r.l)) / 2 - r.l, (all.b - (r.b - r.t)) / 2 - r.t);
        if (r.l < 0) r = rect_moved(&r, -r.l, 0);
        if (r.t < 0) r = rect_moved(&r, 0, -r.t);
        if (r.b > all.b) r.b = all.b;
        if (r.r > all.r) r.r = all.r;
    }
    u32 h = dialog_new(gwe_get(p.parent, OBJ_WINDOW) ? p.parent : 0, p.instance, P(title), style, ex, &r, P(sheet_proc), modal);
    if (!h) { plat_free(s); for (u32 i = 0; i < n; i++) ce_DestroyPropertySheetPage(P(page[i])); return ~0u; }
    window_of(h)->extra[2] = P(s);
    rect_t in = control_rect(window_of(h));
    s->callback = p.flags & PSH_USECALLBACK ? p.callback : 0;
    s->tabs = dialog_add(h, P(u"SysTabControl32"), 0, WS_CLIPSIBLINGS | (wiz ? 0 : WS_VISIBLE | WS_TABSTOP) | (shell ? TCS_BOTTOM : 0), &in, ID_TABS);
    if (wiz) {
        static const WCHAR *const names[4] = { u"< &Back", u"&Next >", u"&Finish", u"Cancel" };
        static const uint16_t ids[4] = { ID_BACK, ID_NEXT, ID_FINISH, IDCANCEL };
        const int32_t w = (in.r - 8) / 3 < 64 ? (in.r - 8) / 3 : 64;
        for (int32_t i = 0; i < 4; i++) { int32_t x = in.r - 4 - (3 - (i > 1 ? i - 1 : i)) * w; dialog_add(h, P(u"BUTTON"), P(names[i]), WS_TABSTOP | (i == 2 ? 0 : WS_VISIBLE), &(rect_t){ x, in.b - 26, x + w - 4, in.b - 4 }, ids[i]); }
        ce_SetWindowPos(ce_GetDlgItem(h, ID_BACK), 0, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE);
    }
    for (u32 i = 0; i < n; i++) add_page(s, page[i]);
    int32_t first = 0;
    if (p.flags & PSH_USEPSTARTPAGE) { for (u32 i = 0; i < n; i++) if (page[i]->p.template == p.start) first = (int32_t)i; } else if (p.start < n) first = (int32_t)p.start;
    if (s->callback) { xlat_call(h, 1, 0, 0, s->callback); if (!sheet_of(h)) return ~0u; }      /* PSCB_INITIALIZED */
    for (u32 i = 0; (s = sheet_of(h)) && i < s->n; i++) if (s->page[i]->p.flags & PSP_PREMATURE) make_page(h, i);
    if (!sheet_of(h)) return ~0u;
    if (!turn(h, first, false)) { if (sheet_of(h)) { if (modal) ce_EndDialog(h, ~0u); ce_DestroyWindow(h); } return ~0u; }
    if (!modal) { ce_ShowWindow(h, 5); return dialog_start(h, 0, false); }
    return dialog_start(h, 0, true);
}
