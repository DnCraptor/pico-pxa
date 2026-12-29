/*
 * pico-pxa: what the standard controls have in common: their classes, colours, the parts they are
 * drawn of (DrawFrameControl).
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

/* ---- the classes ---- */

void control_class(const WCHAR *name, u32 style, u32 (*proc)(u32, u32, u32, u32), u32 extra) {
    struct { u32 style, proc, class_extra, extra, instance, icon, cursor, background, menu, name; } c = { style, P(proc), 0, extra, 0, 0, 0, 0, 0, P(name) };
    ce_RegisterClassW(P(&c));
}
void controls_start(void) {
    control_class(u"BUTTON", CS_DBLCLKS, button_proc, 12);
    control_class(u"STATIC", CS_DBLCLKS, static_proc, 12);
    control_class(u"EDIT", CS_DBLCLKS, edit_proc, 4);
    control_class(u"LISTBOX", CS_DBLCLKS, list_proc, 4);
    control_class(u"COMBOBOX", CS_DBLCLKS, combo_proc, 4);
    control_class(u"ComboLBox", CS_DBLCLKS, list_proc, 4);      /* a combo box's list */
    control_class(u"SCROLLBAR", CS_DBLCLKS, scrollbar_proc, 0);
    control_class(u"#32770", CS_DBLCLKS, ce_DefDlgProcW, 32);   /* a dialog; DLGWINDOWEXTRA */
    control_class(u"#32768", 0, menu_proc, 0);  /* a menu */
}

/* ---- helpers ---- */

void control_notify(u32 h, u32 code) {
    window_t *w = window_of(h);
    if (!w) return;
    window_t *to = w->style & WS_CHILD ? w->parent : w->owner;
    if (to && to != desktop) gwe_send(to->h, WM_COMMAND, two_words((int32_t)w->id, (int32_t)code), h);
}
void control_redraw(u32 h) { ce_InvalidateRect(h, 0, 1); }
u32 control_colors(u32 h, u32 hdc, u32 message) {
    window_t *w = window_of(h);
    if (!w) return 0;
    u32 to = w->style & WS_CHILD ? w->parent->h : w->owner ? w->owner->h : h, brush = gwe_send(to, message, hdc, h);
    if (gdi_brush(brush)) return brush;
    return window_of(h) ? ce_DefWindowProcW(h, message, hdc, h) : 0;
}
void control_text(u32 hdc, const WCHAR *s, u32 n, const rect_t *r, u32 flags, bool gray) {
    rect_t at = *r;
    ce_SetBkMode(hdc, 1);
    if (gray) {
        at = rect_moved(r, 1, 1);
        ce_SetTextColor(hdc, 0xffffff);
        ce_DrawTextW(hdc, P(s), n, P(&at), flags);
        at = *r;
        ce_SetTextColor(hdc, ce_GetSysColor(COLOR_GRAYTEXT));
    }
    ce_DrawTextW(hdc, P(s), n, P(&at), flags);
}

/* ---- the parts ---- */

/* A drawing of characters: each one a colour */
static void art(dc_t *d, int32_t x, int32_t y, const char *const *rows, u32 n, u32 ink) {
    for (u32 r = 0; r < n; r++) for (u32 i = 0; rows[r][i]; i++) {
        char c = rows[r][i];
        if (c != '.') gdi_fill(d, &(rect_t){ x + (int32_t)i, y + (int32_t)r, x + (int32_t)i + 1, y + (int32_t)r + 1 },
            c == '#' ? ink : c == 'd' ? 0x808080 : c == 'b' ? 0 : c == 'l' ? 0xe0e0e0 : c == 'g' ? gdi_system_color(COLOR_BTNFACE) : 0xffffff);
    }
}
static const char *const check_mark[] = { "......#", ".....##", "#...###", "##.###.", "#####..", ".###...", "..#...." };
static const char *const bullet[] = { ".##.", "####", "####", ".##." };
static const char *const radio[] = { "....dddd....", "..ddbbbbdd..", ".dbbwwwwbbw.", ".dbwwwwwwlw.", "dbwwwwwwwwlw", "dbwwwwwwwwlw",
    "dbwwwwwwwwlw", "dbwwwwwwwwlw", ".dbwwwwwwlw.", ".dllwwwwllw.", "..wwllllww..", "....wwww...." };
static const char *const radio_off[] = { "....dddd....", "..ddbbbbdd..", ".dbbggggbbw.", ".dbgggggglw.", "dbgggggggglw", "dbgggggggglw",
    "dbgggggggglw", "dbgggggggglw", ".dbgggggglw.", ".dllggggllw.", "..wwllllww..", "....wwww...." };
static const char *const cross[] = { "##...##", "###.###", ".#####.", "..###..", ".#####.", "###.###", "##...##" };

static void arrow(dc_t *d, const rect_t *r, u32 to, int32_t shift, u32 ink) {   /* up, down, left, right */
    int32_t w = r->r - r->l, h = r->b - r->t, n = (w < h ? w : h) / 3, x = r->l + w / 2 + shift, y = r->t + h / 2 + shift;
    if (n > 4) n = 4;
    for (int32_t i = 0; i < n; i++) {           /* from the tip on */
        int32_t at = (to & 1 ? n - 1 - i : i) - n / 2;
        if (to < 2) gdi_fill(d, &(rect_t){ x - i - 1 + (w & 1), y + at, x + i + (w & 1), y + at + 1 }, ink);
        else gdi_fill(d, &(rect_t){ x + at, y - i - 1 + (h & 1), x + at + 1, y + i + (h & 1) }, ink);
    }
}
static void gray_arrow(dc_t *d, const rect_t *r, u32 to, u32 state) {
    if (state & DFCS_INACTIVE) arrow(d, r, to, 1, 0xffffff);
    arrow(d, r, to, state & DFCS_PUSHED ? 1 : 0, state & DFCS_INACTIVE ? 0x808080 : 0);
}
void control_part(dc_t *d, const rect_t *r, u32 type, u32 state) {
    u32 which = state & 0xff, pushed = state & DFCS_PUSHED, ink = state & DFCS_INACTIVE ? 0x808080 : 0;
    int32_t w = r->r - r->l, h = r->b - r->t, x = r->l + w / 2, y = r->t + h / 2, k = pushed ? 1 : 0;
    if (type == DFC_BUTTON && which & 0xf) {                    /* 1 to 4: a radio button; 8: a third state */
        if (which & 7) {
            art(d, x - 6, y - 6, pushed || ink ? radio_off : radio, 12, 0);
            if (state & DFCS_CHECKED) art(d, x - 2, y - 2, bullet, 4, ink);
            return;
        }
        ink = 0x808080;                         /* 8: gray, else as below */
    }
    if (type == DFC_BUTTON && !(which & 0x10)) {
        rect_t box = { x - 6, y - 6, x + 7, y + 7 };
        ce_DrawEdge(d->h, P(&box), EDGE_SUNKEN, BF_RECT);
        gdi_fill(d, &(rect_t){ box.l + 2, box.t + 2, box.r - 2, box.b - 2 }, pushed || ink ? gdi_system_color(COLOR_BTNFACE) : 0xffffff);
        if (state & DFCS_CHECKED) art(d, x - 3, y - 3, check_mark, 7, ink);
        return;
    }
    if (type == DFC_MENU) {
        if (which == 1) art(d, x - 3, y - 3, check_mark, 7, d->text);
        else if (which == 2) art(d, x - 2, y - 2, bullet, 4, d->text);
        else arrow(d, r, which & 4 ? 2 : 3, 0, d->text);
        return;
    }
    if (pushed) {                               /* a button lies flat when it is held */
        gdi_fill(d, r, 0x808080);
        gdi_fill(d, &(rect_t){ r->l + 1, r->t + 1, r->r - 1, r->b - 1 }, gdi_system_color(COLOR_BTNFACE));
    } else ce_DrawEdge(d->h, P(r), EDGE_RAISED, BF_RECT | BF_MIDDLE);
    if (type == DFC_SCROLL) gray_arrow(d, r, which == 5 ? 1 : which & 3, state);
    else if (type == DFC_CAPTION && which == 0) art(d, x - 3 + k, y - 3 + k, cross, 7, ink);
    else if (type == DFC_CAPTION && which == 4) gdi_text(d, x - 2 + k, y - 6 + k, u"?", 1, ink);
    else if (type == DFC_CAPTION) {
        rect_t b = { x - 4 + k, which == 1 ? y + 2 + k : y - 4 + k, x + 4 + k, y + 4 + k };
        gdi_fill(d, &b, ink);
        if (which != 1) gdi_fill(d, &(rect_t){ b.l + 1, b.t + 2, b.r - 1, b.b - 1 }, gdi_system_color(COLOR_BTNFACE));
    }
}
u32 ce_DrawFrameControl(u32 hdc, u32 rect, u32 type, u32 state) {
    dc_t *d = gdi_dc(hdc);
    if (!d) return 0;
    rect_t r = *G(rect_t, rect);                /* control_part() wants an address of its own */
    control_part(d, &r, type, state);
    return 1;
}
