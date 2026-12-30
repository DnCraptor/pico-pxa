/*
 * pico-pxa: tool bars. CommandBar_xxx's bar is one with menus, combo boxes and an X in it, the bar
 * at the lower edge that AYGSHELL makes is one too. And the rebar, which CommandBands_xxx use.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { CLOSE = 1, OK = 2, HELP = 4, SMALL = 18, SEPARATOR = 8, ARROW = 11, LABELS = 256, IDOK = 1 };
enum { TBN_DROPDOWN = -710, RBN_HEIGHTCHANGE = -831, TBSTATE_ELLIPSES = 0x40, TBSTYLE_EX_DRAWDDARROWS = 1 };
enum { TBIF_IMAGE = 1, TBIF_TEXT = 2, TBIF_STATE = 4, TBIF_STYLE = 8, TBIF_LPARAM = 16, TBIF_COMMAND = 32, TBIF_SIZE = 64 };
typedef struct { tbbutton_t b; WCHAR *text; u32 wnd, menu; bool many; int32_t cx; rect_t r; } slot_t;
/* wnd: a control in the place of a separator; many: menu is a whole bar of them. A button's own menu is its data, as a Pocket PC has it. cx: how wide it is to be, 0: as is best */
typedef struct {
    slot_t *s;
    u32 n, room, images, own, n_images, gray, hot, font, boss, all, ex, n_strings, room_strings;        /* own: images is ours; all: the menu that the slots' ones are in */
    WCHAR **strings;
    int32_t bw, bh, iw, ih, indent, least, most, held, open;    /* held: a button's number, or -2 - what of CLOSE, OK, HELP; open: the menu's place */
    bool pressed, command, shell, fixed;        /* command: CommandBar_Create's; fixed: bw is not to grow */
    uint8_t adorned;
} toolbar_t;

static const WCHAR class_name[] = u"ToolbarWindow32", rebar_name[] = u"ReBarWindow32", shell_name[] = u"menu_worker";
static bool is_class(const window_t *w, const WCHAR *name) { return w && w->cls && !ce_wide_compare(w->cls->name, name, ~0u); }
static toolbar_t *bar_of(u32 h) { window_t *w = window_of(h); return is_class(w, class_name) || is_class(w, shell_name) ? control_data(h) : NULL; }
static u32 boss_of(u32 h) {                     /* who gets its messages: the first one above that is no bar itself */
    window_t *w = window_of(h);
    const toolbar_t *t = w ? control_data(h) : NULL;
    if (t && gwe_get(t->boss, OBJ_WINDOW)) return t->boss;
    w = !w ? NULL : w->style & WS_CHILD ? w->parent : w->owner;
    while (is_class(w, rebar_name)) w = w->parent;
    return w && w != desktop ? w->h : 0;
}
static slot_t *by_id(toolbar_t *t, u32 id) { for (u32 i = 0; i < t->n; i++) if ((u32)t->s[i].b.id == id && !t->s[i].many && !(t->s[i].b.style & TBSTYLE_SEP && !t->s[i].wnd)) return &t->s[i]; return NULL; }
static const WCHAR *text_of(const toolbar_t *t, const slot_t *s) { return s->text ? s->text : s->b.string >= 0 && (u32)s->b.string < t->n_strings ? t->strings[s->b.string] : NULL; }

/* ---- where everything is ---- */

static u32 dc_for(u32 h, const toolbar_t *t) { u32 hdc = ce_GetDC(h); if (t->font) ce_SelectObject(hdc, t->font); return hdc; }
static int32_t label_width(u32 hdc, u32 menu, u32 i) { menu_look_t l; return menu_look(menu, i, &l) ? control_width(hdc, l.text) + 12 : 0; }
static bool beside(const window_t *w, const toolbar_t *t) { return t->command || t->shell || w->style & TBSTYLE_LIST; }         /* the text is to the right of the picture */
static bool has_image(const toolbar_t *t, const slot_t *s) { return s->b.image >= 0 && t->images; }
static bool arrow_apart(const toolbar_t *t, const slot_t *s) { return s->b.style & TBSTYLE_DROPDOWN && t->ex & TBSTYLE_EX_DRAWDDARROWS; }
static int32_t tall(u32 h, const toolbar_t *t) {                /* a row of buttons */
    window_t *w = window_of(h);
    int32_t line = 0, high = t->bh;
    u32 hdc = dc_for(h, t);
    for (u32 i = 0; i < t->n && !line; i++) if (text_of(t, &t->s[i])) line = gdi_text_height(gdi_dc(hdc));
    ce_ReleaseDC(h, hdc);
    if (line && !beside(w, t) && high < t->ih + 7 + line) high = t->ih + 7 + line;
    return high < line + 6 ? line + 6 : high;
}
/* Everything into its place; the height that takes */
static int32_t lay_out(u32 h) {
    window_t *w = window_of(h);
    toolbar_t *t = control_data(h);
    if (!w || !t) return 0;
    rect_t all = control_rect(w);
    int32_t high = tall(h, t), x = t->indent, wide = t->bw, y = t->command || t->shell ? (all.b - high) / 2 : w->style & CCS_NODIVIDER ? 0 : 2, top = y;
    bool list = beside(w, t);
    u32 hdc = dc_for(h, t);
    if (!list && !t->fixed) for (u32 i = 0; i < t->n; i++) {    /* all as wide as the widest text */
        int32_t k = t->s[i].b.style & TBSTYLE_AUTOSIZE ? 0 : control_width(hdc, text_of(t, &t->s[i])) + 6;
        if (t->most && k > t->most) k = t->most;
        if (k > wide) wide = k;
    }
    if (wide < t->least) wide = t->least;
    for (u32 i = 0; i < t->n; i++) {
        slot_t *s = &t->s[i];
        const WCHAR *text = text_of(t, s);
        int32_t k = 0;
        if (s->b.state & TBSTATE_HIDDEN) { s->r = (rect_t){ x, y, x, y }; continue; }
        if (s->many) for (u32 m = 0; m < menu_count(s->menu); m++) k += label_width(hdc, s->menu, m);
        else if (s->b.style & TBSTYLE_SEP) k = s->cx ? s->cx : s->b.image > 0 ? s->b.image : SEPARATOR;
        else if (s->cx) k = s->cx;
        else if (text && (list || s->b.style & TBSTYLE_AUTOSIZE)) {
            k = control_width(hdc, text) + (t->shell ? 14 : 8);
            if (has_image(t, s)) k = list ? k + t->iw + 2 : k < t->iw + 7 ? t->iw + 7 : k;
        } else k = wide;
        if (arrow_apart(t, s)) k += ARROW;
        if (w->style & TBSTYLE_WRAPABLE && x + k > all.r && x > t->indent && !(s->b.style & TBSTYLE_SEP)) { x = t->indent; y += high; }
        s->r = (rect_t){ x, y, x + k, y + high };
        x += k;
        if (s->b.state & TBSTATE_WRAP) { x = t->indent; y += high; }
    }
    ce_ReleaseDC(h, hdc);
    for (u32 i = 0; (t = control_data(h)) && i < t->n; i++) {
        const slot_t *s = &t->s[i];
        window_t *c = s->wnd ? gwe_get(s->wnd, OBJ_WINDOW) : NULL;
        if (!c) continue;
        int32_t ch = c->rc.b - c->rc.t;
        ce_SetWindowPos(s->wnd, 0, s->r.l, ch < all.b ? (all.b - ch) / 2 : s->r.t, 0, 0, 0x15);
    }
    control_redraw(h);
    return t->command || t->shell ? BAR_HEIGHT : y - top + high + (w->style & CCS_NODIVIDER ? 2 : 4);
}
static void place_all(u32 h) { int32_t high = lay_out(h); toolbar_t *t = control_data(h); if (t && !t->shell) control_align(h, high); }
static rect_t adornment(const window_t *w, const toolbar_t *t, u32 which) {             /* ? ok X, at the right */
    rect_t r = control_rect(w);
    int32_t at = r.r - 2;
    for (u32 k = CLOSE; k != which; k <<= 1) if (t->adorned & k) at -= SMALL;
    return (rect_t){ at - SMALL + 1, (r.b - SMALL) / 2, at, (r.b - SMALL) / 2 + SMALL };
}
/* A place is a button's number * 256, and which of its menus. -1: nothing that can be pressed */
static rect_t place_rect(u32 h, const toolbar_t *t, int32_t place) {
    const slot_t *s = &t->s[place / LABELS];
    rect_t r = s->r;
    if (!s->many) return r;
    u32 hdc = dc_for(h, t);
    for (int32_t i = 0; i < place % LABELS; i++) r.l += label_width(hdc, s->menu, (u32)i);
    r.r = r.l + label_width(hdc, s->menu, (u32)(place % LABELS));
    ce_ReleaseDC(h, hdc);
    return r;
}
static int32_t place_at(u32 h, const toolbar_t *t, int32_t x, int32_t y) {
    for (u32 i = 0; i < t->n; i++) {
        const slot_t *s = &t->s[i];
        if (!rect_has(&s->r, x, y) || (s->b.style & TBSTYLE_SEP && !s->many)) continue;
        if (!s->many) return (int32_t)i * LABELS;
        for (u32 m = 0; m < menu_count(s->menu); m++) { rect_t r = place_rect(h, t, (int32_t)(i * LABELS + m)); if (rect_has(&r, x, y)) return (int32_t)(i * LABELS + m); }
    }
    return -1;
}
/* The menu that comes down there, or 0; *index: which one it is in its bar */
static u32 menu_there(const toolbar_t *t, int32_t place, u32 *index) {
    const slot_t *s = &t->s[place / LABELS];
    menu_look_t l;
    *index = (u32)(place % LABELS);
    if (!s->many) {
        if (!t->shell || !gwe_get(s->b.data, OBJ_MENU) || !(s->b.state & TBSTATE_ENABLED) || s->b.state & TBSTATE_HIDDEN) return 0;
        for (u32 i = 0; i < menu_count(t->all); i++) if (menu_look(t->all, i, &l) && l.sub == s->b.data) *index = i;
        return s->b.data;
    }
    return menu_look(s->menu, *index, &l) && !(l.state & 3) ? l.sub : 0;
}

/* ---- the picture ---- */

static void draw_slot(u32 h, const window_t *w, const toolbar_t *t, u32 i, u32 hdc) {
    const slot_t *s = &t->s[i];
    dc_t *d = gdi_dc(hdc);
    rect_t r = s->r;
    if (s->b.state & TBSTATE_HIDDEN) return;
    if (s->many) {
        for (u32 m = 0; m < menu_count(s->menu); m++) {
            menu_look_t l = { 0 };
            menu_look(s->menu, m, &l);
            rect_t k = { r.l, r.t, r.l + label_width(hdc, s->menu, m), r.b };
            bool open = t->open == (int32_t)(i * LABELS + m);
            if (open) gdi_fill(d, &k, gdi_system_color(COLOR_HIGHLIGHT));
            ce_SetTextColor(hdc, ce_GetSysColor(open ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT));
            if (l.text) control_text(hdc, l.text, ~0u, &k, DT_SINGLELINE | DT_VCENTER | DT_CENTER, l.state & 3 && !open);
            r.l = k.r;
        }
        return;
    }
    if (s->b.style & TBSTYLE_SEP) {
        if (s->wnd || (!(w->style & TBSTYLE_FLAT) && !t->command)) return;      /* a line only between flat ones */
        int32_t x = r.l + (r.r - r.l) / 2 - 1;
        gdi_fill(d, &(rect_t){ x, r.t + 2, x + 1, r.b - 2 }, 0x808080);
        gdi_fill(d, &(rect_t){ x + 1, r.t + 2, x + 2, r.b - 2 }, 0xffffff);
        return;
    }
    const WCHAR *text = text_of(t, s);
    bool open = t->open == (int32_t)(i * LABELS), down = (t->held == (int32_t)i && t->pressed) || s->b.state & TBSTATE_PRESSED, checked = s->b.state & TBSTATE_CHECKED;
    bool gray = !(s->b.state & TBSTATE_ENABLED), flat = w->style & TBSTYLE_FLAT || t->command || t->shell, list = beside(w, t);
    if (open) gdi_fill(d, &r, gdi_system_color(COLOR_HIGHLIGHT));
    else if (checked || s->b.state & TBSTATE_INDETERMINATE) gdi_fill(d, &r, 0xe0e0e0);
    if (down || checked) ce_DrawEdge(hdc, P(&r), flat ? BDR_SUNKENOUTER : EDGE_SUNKEN, BF_RECT);
    else if (!flat) ce_DrawEdge(hdc, P(&r), EDGE_RAISED, BF_RECT);
    if (arrow_apart(t, s)) {
        rect_t a = { r.r - ARROW, r.t, r.r, r.b };
        for (int32_t k = 0; k < 3; k++) gdi_fill(d, &(rect_t){ a.l + 2 + k, (a.t + a.b) / 2 - 1 + k, a.l + 7 - k, (a.t + a.b) / 2 + k }, 0);
        r.r -= ARROW;
    }
    int32_t k = down ? 1 : 0;
    if (has_image(t, s)) {
        int32_t iw, ih, x, y;
        u32 other = gray ? t->gray : t->hot && down ? t->hot : 0;
        images_size(t->images, &iw, &ih);
        x = list && text ? r.l + 4 : r.l + (r.r - r.l - iw) / 2;
        y = list || !text ? r.t + (r.b - r.t - ih) / 2 : r.t + 3;
        images_draw(other ? other : t->images, s->b.image & 0xffff, hdc, x + k, y + k, gray && !other ? ILD_GRAY : ILD_TRANSPARENT);
        if (list) r.l = x + iw + 1; else r.t = y + ih;
    }
    if (text) {
        rect_t at = rect_moved(&r, k, k);
        ce_SetTextColor(hdc, ce_GetSysColor(open ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT));
        control_text(hdc, text, ~0u, &at, DT_SINGLELINE | DT_VCENTER | DT_CENTER | (s->b.style & 0x20 ? DT_NOPREFIX : 0), gray);     /* TBSTYLE_NOPREFIX */
    }
    (void)h;
}
static void toolbar_draw(u32 h, u32 hdc) {
    const toolbar_t *t = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!t || !w || !d) return;
    rect_t all = control_rect(w);
    gdi_fill(d, &all, gdi_system_color(COLOR_BTNFACE));
    if (t->shell) gdi_fill(d, &(rect_t){ 0, 0, all.r, 1 }, 0x404040);
    else if (t->command && !(w->style & CCS_NODIVIDER)) gdi_fill(d, &(rect_t){ 0, all.b - 1, all.r, all.b }, 0x808080);
    else if (!(w->style & CCS_NODIVIDER)) { rect_t line = { 0, 0, all.r, 2 }; ce_DrawEdge(hdc, P(&line), 6, 2); }      /* EDGE_ETCHED, BF_TOP */
    if (t->font) ce_SelectObject(hdc, t->font);
    for (u32 i = 0; i < t->n; i++) draw_slot(h, w, t, i, hdc);
    for (u32 k = CLOSE; k <= HELP; k <<= 1) if (t->adorned & k) {
        rect_t r = adornment(w, t, k);
        u32 down = t->held == -2 - (int32_t)k && t->pressed ? DFCS_PUSHED : 0;
        if (k != OK) { control_part(d, &r, DFC_CAPTION, (k == CLOSE ? 0 : 4) | down); continue; }
        control_part(d, &r, DFC_BUTTON, 0x10 | down);           /* DFCS_BUTTONPUSH */
        ce_SetTextColor(hdc, ce_GetSysColor(COLOR_BTNTEXT));
        control_text(hdc, u"OK", 2, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER, false);
    }
}

/* ---- its menus ---- */

static int32_t menu_place_at(u32 h, int32_t x, int32_t y) {     /* on the screen */
    const toolbar_t *t = control_data(h);
    const window_t *w = gwe_get(h, OBJ_WINDOW);
    if (!t || !w || !rect_has(&w->client, x, y)) return -1;
    int32_t place = place_at(h, t, x - w->client.l, y - w->client.t);
    u32 index;
    return place >= 0 && menu_there(t, place, &index) ? place : -1;
}
static int32_t next_menu(const toolbar_t *t, int32_t place, int32_t by) {       /* place -1: the first one */
    int32_t all = (int32_t)t->n * LABELS;
    for (int32_t k = 0, p = place < 0 ? all - 1 : place; k < all; k++) {
        u32 index;
        p = (p + by + all) % all;
        const slot_t *s = &t->s[p / LABELS];
        if ((u32)(p % LABELS) < (s->many ? menu_count(s->menu) : 1) && menu_there(t, p, &index)) return p;
    }
    return -1;
}
static void go_through(u32 h, int32_t place, bool by_key) {
    toolbar_t *t;
    u32 boss = boss_of(h);
    if (menus_up() || !boss) return;
    gwe_send(boss, WM_ENTERMENULOOP, 0, 0);
    while (place >= 0 && (t = control_data(h)) && place / LABELS < (int32_t)t->n && gwe_get(boss, OBJ_WINDOW)) {
        u32 index, menu = menu_there(t, place, &index);
        rect_t r = place_rect(h, t, place);
        window_t *w = window_of(h);
        if (!menu) break;
        r = rect_moved(&r, w->client.l, w->client.t);
        t->open = place;
        control_redraw(h);
        ce_UpdateWindow(h);
        int32_t next = menu_of_bar(menu, index, boss, &r, by_key, h, menu_place_at, place);
        if (!(t = control_data(h))) break;
        t->open = -1;
        control_redraw(h);
        by_key = next == MENU_LEFT || next == MENU_RIGHT;
        place = by_key ? next_menu(t, place, next == MENU_LEFT ? -1 : 1) : next;
    }
    if (gwe_get(boss, OBJ_WINDOW)) gwe_send(boss, WM_EXITMENULOOP, 0, 0);
}
static bool letter_of(const WCHAR *s, u32 c) { for (; s && *s; s++) if (*s == '&' && s[1]) { if (s[1] != '&') return ce_CharUpperW(s[1]) == c; s++; } return false; }
static bool key_for(u32 h, u32 c) {
    toolbar_t *t = control_data(h);
    if (!t || !(window_of(h)->style & WS_VISIBLE)) return false;
    if (!c) { int32_t first = next_menu(t, -1, 1); if (first >= 0) go_through(h, first, true); return first >= 0; }
    for (u32 i = 0; i < t->n; i++) for (u32 m = 0; m < (t->s[i].many ? menu_count(t->s[i].menu) : 1); m++) {
        const slot_t *s = &t->s[i];
        menu_look_t l = { .id = (u32)s->b.id };
        u32 index;
        if (s->many) menu_look(s->menu, m, &l);
        if (!letter_of(s->many ? l.text : text_of(t, s), c)) continue;
        if (menu_there(t, (int32_t)(i * LABELS + m), &index)) go_through(h, (int32_t)(i * LABELS + m), true);
        else if (s->many ? !(l.state & 3) : s->b.state & TBSTATE_ENABLED && !(s->b.style & TBSTYLE_SEP)) gwe_post(boss_of(h), WM_COMMAND, l.id & 0xffff, s->many ? 0 : h);
        return true;
    }
    return false;
}
static bool key_below(u32 h, u32 c) {           /* it, or what is in it */
    window_t *w = gwe_get(h, OBJ_WINDOW);
    if (!w) return false;
    if (is_class(w, class_name) || is_class(w, shell_name)) return key_for(h, c);
    u32 all[32], n = 0;
    for (window_t *k = w->child; k && n < 32; k = k->next) if (is_class(k, class_name) || is_class(k, rebar_name)) all[n++] = k->h;
    for (u32 i = 0; i < n; i++) if (key_below(all[i], c)) return true;
    return false;
}
bool toolbar_key(window_t *root, u32 c) {
    u32 h = root->h, all[16], n = 0;
    c = c ? ce_CharUpperW(c & 0xffff) : 0;
    if (menus_up() || root == desktop) return false;
    for (window_t *o = desktop->child; o && n < 16; o = o->next) if (o->owner == root && is_class(o, shell_name)) all[n++] = o->h;
    if (key_below(h, c)) return true;
    for (u32 i = 0; i < n; i++) if (key_below(all[i], c)) return true;
    return false;
}

/* ---- buttons ---- */

static void free_slot(slot_t *s) {
    if (s->text) plat_free(s->text);
    if (s->many && gwe_get(s->menu, OBJ_MENU)) { u32 ce_DestroyMenu(u32 h); ce_DestroyMenu(s->menu); }
    if (gwe_get(s->wnd, OBJ_WINDOW)) ce_DestroyWindow(s->wnd);
}
static void put_text(slot_t *s, u32 text) {     /* an address; else a string's number in b */
    if (s->text) plat_free(s->text);
    s->text = text >> 16 && text != ~0u ? control_copied(G(const WCHAR, text)) : NULL;
}
static slot_t *add_slot(toolbar_t *t, u32 at, const tbbutton_t *b) {
    slot_t *p = control_grown(t->s, t->n, &t->room, sizeof *p);
    if (!p) return NULL;
    t->s = p;
    if (at > t->n) at = t->n;
    memmove(&p[at + 1], &p[at], (t->n++ - at) * sizeof *p);
    p[at] = (slot_t){ .b = *b };
    put_text(&p[at], (u32)b->string);
    if (p[at].text) p[at].b.string = -1;
    return &p[at];
}
static void check(toolbar_t *t, slot_t *s, bool on) {
    if (on && s->b.style & TBSTYLE_GROUP) {     /* the others beside it go up */
        u32 i = (u32)(s - t->s), a = i, b = i;
        while (a && t->s[a - 1].b.style & TBSTYLE_GROUP && !(t->s[a - 1].b.style & TBSTYLE_SEP)) a--;
        while (b + 1 < t->n && t->s[b + 1].b.style & TBSTYLE_GROUP && !(t->s[b + 1].b.style & TBSTYLE_SEP)) b++;
        for (; a <= b; a++) t->s[a].b.state &= (uint8_t)~TBSTATE_CHECKED;
    }
    s->b.state = (uint8_t)((s->b.state & ~TBSTATE_CHECKED) | (on ? TBSTATE_CHECKED : 0));
}
static u32 drop_down(u32 h, const toolbar_t *t, u32 i) {
    struct { nmhdr_t h; u32 id; tbbutton_t b; u32 n, text; rect_t r; } n = { .id = (u32)t->s[i].b.id, .b = t->s[i].b, .r = t->s[i].r };
    u32 boss = boss_of(h);
    n.h = (nmhdr_t){ h, window_of(h)->id, TBN_DROPDOWN };
    return boss ? gwe_send(boss, WM_NOTIFY, n.h.id, P(&n)) : 0;
}
static void press(u32 h, int32_t x, int32_t y) {
    toolbar_t *t = control_data(h);
    window_t *w = window_of(h);
    u32 index;
    if (t->shell && w->owner && w->owner->style & WS_DISABLED) return;          /* a dialog is open */
    t->held = -1;
    for (u32 k = CLOSE; k <= HELP; k <<= 1) if (t->adorned & k) { rect_t r = adornment(w, t, k); if (rect_has(&r, x, y)) t->held = -2 - (int32_t)k; }
    if (t->held == -1) {
        int32_t place = place_at(h, t, x, y);
        if (place < 0) return;
        const slot_t *s = &t->s[place / LABELS];
        if (menu_there(t, place, &index)) { go_through(h, place, false); return; }
        if (s->many) { menu_look_t l; if (menu_look(s->menu, index, &l) && !(l.state & 3) && !l.sub) gwe_post(boss_of(h), WM_COMMAND, l.id & 0xffff, 0); return; }
        if (!(s->b.state & TBSTATE_ENABLED)) return;
        if (s->b.style & TBSTYLE_DROPDOWN && (!(t->ex & TBSTYLE_EX_DRAWDDARROWS) || x >= s->r.r - ARROW)) {
            u32 how = drop_down(h, t, (u32)(place / LABELS));
            if (!(t = control_data(h)) || how == 0 || place / LABELS >= (int32_t)t->n) return;
        }
        t->held = place / LABELS;
    }
    t->pressed = true;
    ce_SetCapture(h);
    control_redraw(h);
}
static bool over_held(u32 h, const toolbar_t *t, int32_t x, int32_t y) {
    if (t->held < -1) { rect_t r = adornment(window_of(h), t, (u32)(-2 - t->held)); return rect_has(&r, x, y); }
    return t->held < (int32_t)t->n && rect_has(&t->s[t->held].r, x, y);
}
static void release(u32 h) {
    toolbar_t *t = control_data(h);
    int32_t held = t->held;
    bool on = t->pressed;
    if (held == -1) return;
    t->held = -1;
    ce_ReleaseCapture();
    control_redraw(h);
    u32 boss = boss_of(h);
    if (!on || !boss || !(t = control_data(h))) return;
    if (held < -1) {
        if (held == -2 - CLOSE) gwe_post(boss, WM_CLOSE, 0, 0);
        else if (held == -2 - OK) gwe_post(boss, WM_COMMAND, IDOK, h);
        else { struct { u32 size, kind, id, item, context; point_t at; } i = { 28, 1, window_of(h)->id, h, 0, { gwe_mouse.x, gwe_mouse.y } }; gwe_send(boss, WM_HELP, 0, P(&i)); }
        return;
    }
    if (held >= (int32_t)t->n) return;
    slot_t *s = &t->s[held];
    if (s->b.style & TBSTYLE_CHECK && !(s->b.style & TBSTYLE_GROUP && s->b.state & TBSTATE_CHECKED)) check(t, s, !(s->b.state & TBSTATE_CHECKED));
    gwe_send(boss, WM_COMMAND, (u32)s->b.id & 0xffff, h);
}

/* ---- pictures and strings ---- */

static void new_size(toolbar_t *t, int32_t w, int32_t h) {
    t->iw = w;
    t->ih = h;
    if (t->bw < w + 7) t->bw = w + 7;
    if (t->bh < h + 7) t->bh = h + 7;
}
static u32 add_images(toolbar_t *t, u32 n, u32 instance, u32 id) {              /* the first one's number */
    u32 bitmap, before = t->n_images;
    bool ours = false;
    if (instance == ~0u) {                      /* HINST_COMMCTRL */
        bool view = (id & ~1u) == 4;
        n = view ? SHELL_ICONS - VIEW_ICONS : (id & ~1u) == 0 ? VIEW_ICONS : 5;
        bitmap = icons_bitmap(view ? VIEW_ICONS : 0, n);
        ours = true;
    } else if (instance) { bitmap = ce_LoadBitmapW(instance, id); ours = true; }
    else bitmap = id;
    const bitmap_t *b = gwe_get(bitmap, OBJ_BITMAP);
    if (!b) return ~0u;
    if (!t->own) { t->own = ce_ImageList_Create(t->iw, t->ih, 1, 16, 16); if (!t->images) t->images = t->own; }
    u32 have = (u32)(b->s.w / t->iw);
    if (!have) have = 1;
    ce_ImageList_AddMasked(t->own, bitmap, 0xc0c0c0);
    t->n_images = ce_ImageList_GetImageCount(t->own);
    (void)n;
    if (ours) ce_DeleteObject(bitmap);
    return t->n_images > before ? before : ~0u;
}
static u32 add_string(toolbar_t *t, const WCHAR *s, u32 n) {
    WCHAR **p = control_grown(t->strings, t->n_strings, &t->room_strings, sizeof *p), *c = p ? plat_alloc((n + 1) * 2, 8) : NULL;
    if (p) t->strings = p;
    if (!c) return ~0u;
    memcpy(c, s, n * 2);
    c[n] = 0;
    p[t->n_strings] = c;
    return t->n_strings++;
}
static u32 add_strings(toolbar_t *t, u32 instance, u32 from) {
    u32 first = t->n_strings;
    if (instance) {                             /* one string of the program's; its first character is between them, and at the end */
        u32 ce_LoadStringW(u32 module, u32 id, u32 to, u32 cap);
        WCHAR *s = plat_alloc(1024, 8);
        u32 n = s ? ce_LoadStringW(instance, from, P(s), 512) : 0;
        if (n) for (const WCHAR *p = s + 1; *p;) { u32 k = 0; while (p[k] && p[k] != s[0]) k++; add_string(t, p, k); p += k + (p[k] ? 1 : 0); }
        if (s) plat_free(s);
    } else for (const WCHAR *p = G(const WCHAR, from); *p;) { u32 k = ce_wide_length(p); add_string(t, p, k); p += k + 1; }
    return first;
}
static void info_out(const toolbar_t *t, const slot_t *s, u32 to) {
    struct { u32 size, mask, id; int32_t image; uint8_t state, style; uint16_t cx; u32 param, text, n; } *i = G(void, to);
    if (i->mask & TBIF_IMAGE) i->image = s->b.image;
    if (i->mask & TBIF_STATE) i->state = s->b.state;
    if (i->mask & TBIF_STYLE) i->style = s->b.style;
    if (i->mask & TBIF_LPARAM) i->param = s->b.data;
    if (i->mask & TBIF_COMMAND) i->id = (u32)s->b.id;
    if (i->mask & TBIF_SIZE) i->cx = (uint16_t)(s->r.r - s->r.l);
    if (i->mask & TBIF_TEXT && i->text && i->n) {
        const WCHAR *x = text_of(t, s);
        u32 n = x ? ce_wide_length(x) : 0;
        if (n > i->n - 1) n = i->n - 1;
        if (n) memcpy(G(WCHAR, i->text), x, n * 2);
        G(WCHAR, i->text)[n] = 0;
    }
}
static void info_in(slot_t *s, u32 from) {
    const struct { u32 size, mask, id; int32_t image; uint8_t state, style; uint16_t cx; u32 param, text, n; } *i = G(const void, from);
    if (i->mask & TBIF_IMAGE) s->b.image = i->image;
    if (i->mask & TBIF_STATE) s->b.state = i->state;
    if (i->mask & TBIF_STYLE) s->b.style = i->style;
    if (i->mask & TBIF_LPARAM) s->b.data = i->param;
    if (i->mask & TBIF_COMMAND) s->b.id = (int32_t)i->id;
    if (i->mask & TBIF_SIZE) s->cx = i->cx;
    if (i->mask & TBIF_TEXT) { put_text(s, i->text); if (i->text >> 16) s->b.string = -1; }
}

/* ---- the window ---- */

static bool for_the_boss(u32 message) {         /* a control in the bar says that */
    return message == WM_COMMAND || message == WM_NOTIFY || (message >= WM_DRAWITEM && message <= WM_CHARTOITEM) || message == WM_COMPAREITEM || (message >= WM_CTLCOLOREDIT - 1 && message <= WM_CTLCOLORSTATIC);
}
static u32 shell_menu(toolbar_t *t, u32 message, u32 wparam, u32 lparam);
u32 toolbar_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    toolbar_t *t = control_data(h);
    if (!t && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    if (for_the_boss(message)) { u32 boss = boss_of(h); return boss ? gwe_send(boss, message, wparam, lparam) : 0; }
    window_t *w = window_of(h);
    slot_t *s = NULL;
    if ((message >= TB_ENABLEBUTTON && message <= TB_GETSTATE) || message == TB_CHANGEBITMAP || message == TB_GETBITMAP || message == TB_GETRECT || message == TB_GETBUTTONTEXTW) { if (!(s = by_id(t, wparam))) return message == TB_GETSTATE || message == TB_GETBUTTONTEXTW ? ~0u : 0; }
    else if (message == TB_GETBUTTONINFOW || message == TB_SETBUTTONINFOW) {
        s = G(const u32, lparam)[1] >> 31 ? wparam < t->n ? &t->s[wparam] : NULL : by_id(t, wparam);
        if (!s) return message == TB_GETBUTTONINFOW ? ~0u : 0;
    } else if (message == TB_DELETEBUTTON || message == TB_GETBUTTON || message == TB_GETITEMRECT || message == TB_SETCMDID) { if (wparam >= t->n) return 0; s = &t->s[wparam]; }
    bool on = lparam & 0xffff;
    switch (message) {
    case WM_CREATE: {
        const create_t *c = G(const create_t, lparam);
        if (!(t = control_new(h, sizeof *t))) return ~0u;
        t->shell = is_class(w, shell_name);
        t->command = c->param == P(class_name);
        t->held = t->open = -1;
        t->bw = 24;
        t->bh = 22;
        t->iw = 16;
        t->ih = 15;
        if (t->command || t->shell) t->indent = 2;
        if (!(w->style & 3) && !t->shell) w->style |= CCS_TOP;
        return 0;
    }
    case WM_NCDESTROY:
        for (u32 i = 0; i < t->n; i++) free_slot(&t->s[i]);
        for (u32 i = 0; i < t->n_strings; i++) plat_free(t->strings[i]);
        if (t->s) plat_free(t->s);
        if (t->strings) plat_free(t->strings);
        if (t->own) ce_ImageList_Destroy(t->own);
        if (t->all && gwe_get(t->all, OBJ_MENU)) { u32 ce_DestroyMenu(u32 m); ce_DestroyMenu(t->all); }
        control_free(h);
        return 0;
    case WM_SIZE: place_all(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, toolbar_draw); return 0;
    case WM_SETFONT: t->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; place_all(h); return 0;
    case WM_GETFONT: return control_font(t->font);
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: press(h, (int16_t)lparam, (int16_t)(lparam >> 16)); return 0;
    case WM_MOUSEMOVE:
        if (t->held == -1) return 0;
        on = over_held(h, t, (int16_t)lparam, (int16_t)(lparam >> 16));
        if (on != t->pressed) { t->pressed = on; control_redraw(h); }
        return 0;
    case WM_LBUTTONUP: release(h); return 0;
    case WM_CAPTURECHANGED: if (t->held != -1) { t->held = -1; control_redraw(h); } return 0;

    case TB_BUTTONSTRUCTSIZE: case TB_SETTOOLTIPS: case TB_GETTOOLTIPS: return 0;
    case TB_ENABLEBUTTON: s->b.state = (uint8_t)((s->b.state & ~TBSTATE_ENABLED) | (on ? TBSTATE_ENABLED : 0)); control_redraw(h); return 1;
    case TB_CHECKBUTTON: check(t, s, on); control_redraw(h); return 1;
    case TB_PRESSBUTTON: s->b.state = (uint8_t)((s->b.state & ~TBSTATE_PRESSED) | (on ? TBSTATE_PRESSED : 0)); control_redraw(h); return 1;
    case TB_HIDEBUTTON: s->b.state = (uint8_t)((s->b.state & ~TBSTATE_HIDDEN) | (on ? TBSTATE_HIDDEN : 0)); if (s->wnd) ce_ShowWindow(s->wnd, on ? 0 : 5); lay_out(h); return 1;
    case TB_INDETERMINATE: s->b.state = (uint8_t)((s->b.state & ~TBSTATE_INDETERMINATE) | (on ? TBSTATE_INDETERMINATE : 0)); control_redraw(h); return 1;
    case TB_ISBUTTONENABLED: return s->b.state & TBSTATE_ENABLED;
    case TB_ISBUTTONCHECKED: return s->b.state & TBSTATE_CHECKED;
    case TB_ISBUTTONPRESSED: return s->b.state & TBSTATE_PRESSED;
    case TB_ISBUTTONHIDDEN: return s->b.state & TBSTATE_HIDDEN;
    case TB_ISBUTTONINDETERMINATE: return s->b.state & TBSTATE_INDETERMINATE;
    case TB_SETSTATE: { bool again = (s->b.state ^ lparam) & (TBSTATE_HIDDEN | TBSTATE_WRAP); s->b.state = (uint8_t)lparam; if (again) lay_out(h); else control_redraw(h); return 1; }
    case TB_GETSTATE: return s->b.state;
    case TB_ADDBITMAP: { const u32 *b = G(const u32, lparam); return add_images(t, wparam, b[0], b[1]); }
    case TB_LOADIMAGES: return add_images(t, 0, lparam, wparam);
    case TB_REPLACEBITMAP: { const u32 *b = G(const u32, lparam); u32 i = add_images(t, b[4], b[2], b[3]); control_redraw(h); return i != ~0u; }
    case TB_ADDBUTTONSA: case TB_ADDBUTTONSW: {
        const tbbutton_t *b = G(const tbbutton_t, lparam);
        for (u32 i = 0; i < wparam; i++) if (!add_slot(t, t->n, &b[i])) return 0;
        place_all(h);
        return 1;
    }
    case TB_INSERTBUTTONA: case TB_INSERTBUTTONW: if (!add_slot(t, wparam, G(const tbbutton_t, lparam))) return 0; place_all(h); return 1;
    case TB_DELETEBUTTON: {
        slot_t gone = *s;
        memmove(s, s + 1, (--t->n - wparam) * sizeof *s);
        free_slot(&gone);
        if (control_data(h)) lay_out(h);
        return 1;
    }
    case TB_GETBUTTON: *G(tbbutton_t, lparam) = s->b; return 1;
    case TB_BUTTONCOUNT: return t->n;
    case TB_COMMANDTOINDEX: return (s = by_id(t, wparam)) ? (u32)(s - t->s) : ~0u;
    case TB_GETITEMRECT: case TB_GETRECT: if (s->b.state & TBSTATE_HIDDEN) return 0; *G(rect_t, lparam) = s->r; return 1;
    case TB_SETBUTTONSIZE: if (!lparam) lparam = two_words(24, 22); t->bw = (int16_t)lparam; t->bh = (int16_t)(lparam >> 16); if (t->bw < t->iw + 5) t->bw = t->iw + 5; if (t->bh < t->ih + 5) t->bh = t->ih + 5; place_all(h); return 1;
    case TB_SETBITMAPSIZE: if (t->own) return 0; new_size(t, lparam ? (int16_t)lparam : 16, lparam ? (int16_t)(lparam >> 16) : 15); return 1;
    case TB_GETBUTTONSIZE: return two_words(t->bw, tall(h, t));
    case TB_AUTOSIZE: place_all(h); return 0;
    case TB_SETPARENT: { u32 was = boss_of(h); t->boss = wparam; return was; }
    case TB_SETROWS: if (lparam) *G(rect_t, lparam) = rect_moved(&w->rc, -w->parent->client.l, -w->parent->client.t); return 0;
    case TB_GETROWS: return t->n ? (u32)((t->s[t->n - 1].r.t - t->s[0].r.t) / tall(h, t) + 1) : 1;
    case TB_SETCMDID: s->b.id = (int32_t)lparam; return 1;
    case TB_CHANGEBITMAP: s->b.image = (int32_t)lparam; control_redraw(h); return 1;
    case TB_GETBITMAP: return (u32)s->b.image;
    case TB_SETINDENT: t->indent = (int32_t)wparam; lay_out(h); return 1;
    case TB_SETIMAGELIST: { u32 was = t->images; int32_t iw, ih; t->images = lparam ? lparam : t->own; if (images_size(t->images, &iw, &ih)) new_size(t, iw, ih); place_all(h); return was; }
    case TB_GETIMAGELIST: return t->images;
    case TB_SETHOTIMAGELIST: { u32 was = t->hot; t->hot = lparam; if (!t->images) t->images = lparam; control_redraw(h); return was; }
    case TB_GETHOTIMAGELIST: return t->hot;
    case TB_SETDISABLEDIMAGELIST: { u32 was = t->gray; t->gray = lparam; control_redraw(h); return was; }
    case TB_GETDISABLEDIMAGELIST: return t->gray;
    case TB_SETSTYLE: w->style = (w->style & 0xffff0000u) | (lparam & 0xffff); lay_out(h); return 0;
    case TB_GETSTYLE: return w->style & 0xffff;
    case TB_SETBUTTONWIDTH: t->least = (int16_t)lparam; t->most = (int16_t)(lparam >> 16); lay_out(h); return 1;
    case TB_SETMAXTEXTROWS: return 1;
    case TB_GETTEXTROWS: return 1;
    case TB_GETBUTTONINFOW: info_out(t, s, lparam); return (u32)(s - t->s);
    case TB_SETBUTTONINFOW: info_in(s, lparam); lay_out(h); return 1;
    case TB_HITTEST: {
        const point_t *p = G(const point_t, lparam);
        for (u32 i = 0; i < t->n; i++) if (rect_has(&t->s[i].r, p->x, p->y)) return t->s[i].b.style & TBSTYLE_SEP ? -i : i;
        return -t->n - 1;
    }
    case TB_GETBUTTONTEXTW: {
        const WCHAR *x = text_of(t, s);
        if (!x) return ~0u;
        if (lparam) memcpy(G(WCHAR, lparam), x, (ce_wide_length(x) + 1) * 2);
        return ce_wide_length(x);
    }
    case TB_ADDSTRINGW: { u32 i = add_strings(t, wparam, lparam); lay_out(h); return i; }
    case TB_GETMAXSIZE: { int32_t x = 0; for (u32 i = 0; i < t->n; i++) if (t->s[i].r.r > x) x = t->s[i].r.r; *G(point_t, lparam) = (point_t){ x, tall(h, t) }; return 1; }
    case TB_SETEXTENDEDSTYLE: { u32 was = t->ex; t->ex = wparam ? (was & ~wparam) | (lparam & wparam) : lparam; lay_out(h); return was; }
    case TB_GETEXTENDEDSTYLE: return t->ex;
    case BAR_SETMAIN: case BAR_SETSUB: case BAR_ISSHELL: case SHCMBM_SETSUBMENU: case SHCMBM_GETSUBMENU: case SHCMBM_GETMENU: return shell_menu(t, message, wparam, lparam);
    default: return common_proc(h, message, wparam, lparam);
    }
}
static u32 shell_menu(toolbar_t *t, u32 message, u32 wparam, u32 lparam) {
    slot_t *s;
    switch (message) {
    case BAR_SETMAIN: t->all = wparam; return 1;
    case BAR_SETSUB: if (wparam < t->n) t->s[wparam].b.data = lparam; return 1;
    case BAR_ISSHELL: return t->shell;
    case SHCMBM_GETMENU: return t->all;
    default:
        if (!(s = by_id(t, message == SHCMBM_GETSUBMENU ? lparam : wparam)) && message == SHCMBM_GETSUBMENU) s = by_id(t, wparam);
        if (!s) return 0;
        u32 was = s->b.data;
        if (message == SHCMBM_SETSUBMENU) s->b.data = lparam;
        return was;
    }
}

/* ---- CreateToolbar and CommandBar_xxx ---- */

static u32 made(u32 parent, u32 style, u32 id, u32 instance, u32 param) {
    if (!gwe_start()) return 0;
    common_start();
    return ce_CreateWindowExW(0, P(class_name), 0, style | WS_CHILD, 0, 0, 0, 0, parent, id, instance, param);
}
u32 ce_CreateToolbarEx(u32 parent, u32 style, u32 id, int32_t images, u32 instance, u32 bitmap, u32 buttons, int32_t n, int32_t dx, int32_t dy, int32_t ix, int32_t iy, u32 size) {
    u32 h = made(parent, style, id, 0, 0), b[2] = { instance, bitmap };
    (void)size;
    if (!h) return 0;
    if (ix || iy) gwe_send(h, TB_SETBITMAPSIZE, 0, two_words(ix, iy));
    if (dx || dy) gwe_send(h, TB_SETBUTTONSIZE, 0, two_words(dx, dy));
    if (images > 0 || instance == ~0u) gwe_send(h, TB_ADDBITMAP, (u32)images, P(b));
    if (n > 0) gwe_send(h, TB_ADDBUTTONSW, (u32)n, buttons);
    return h;
}
u32 ce_CreateToolbar(u32 parent, u32 style, u32 id, int32_t images, u32 instance, u32 bitmap, u32 buttons, int32_t n) {
    return ce_CreateToolbarEx(parent, style, id, images, instance, bitmap, buttons, n, 0, 0, 0, 0, 20);
}
u32 ce_CommandBar_Create(u32 instance, u32 parent, u32 id) { return made(parent, WS_VISIBLE | WS_CLIPSIBLINGS | CCS_TOP, id, instance, P(class_name)); }
u32 ce_CommandBar_Show(u32 h, u32 on) {
    window_t *w = window_of(h);
    if (!w) return 0;
    u32 was = w->style & WS_VISIBLE ? 1 : 0;
    ce_ShowWindow(h, on ? 5 : 0);
    return was;
}
u32 ce_CommandBar_Height(u32 h) { window_t *w = window_of(h); return w ? (u32)(w->rc.b - w->rc.t) : 0; }
u32 ce_CommandBar_AddBitmap(u32 h, u32 instance, u32 id, u32 n, int32_t w, int32_t hh) { (void)w; (void)hh; u32 b[2] = { instance, id }; return gwe_send(h, TB_ADDBITMAP, n, P(b)); }
static slot_t *extra_slot(u32 h, u32 at) {      /* for what a TBBUTTON cannot say */
    toolbar_t *t = bar_of(h);
    return t ? add_slot(t, at & 0xffff, &(tbbutton_t){ .image = -2, .state = TBSTATE_ENABLED, .style = TBSTYLE_SEP, .string = -1 }) : NULL;
}
u32 ce_CommandBar_InsertComboBox(u32 h, u32 instance, int32_t width, u32 style, u32 id, u32 at) {
    toolbar_t *t = bar_of(h);
    u32 c = t ? ce_CreateWindowExW(0, P(u"COMBOBOX"), 0, style | WS_CHILD | WS_VISIBLE, 0, 0, width, 130, h, id & 0xffff, instance, 0) : 0;
    slot_t *s = c ? extra_slot(h, at) : NULL;
    if (!s) { if (c) ce_DestroyWindow(c); return 0; }
    s->wnd = c;
    s->cx = width;
    s->b.id = (int32_t)(id & 0xffff);
    if (t->font) gwe_send(c, WM_SETFONT, t->font, 0);
    lay_out(h);
    return c;
}
static u32 with_menubar(u32 h, u32 menu, u32 at) {
    slot_t *s = menu ? extra_slot(h, at) : NULL;
    if (!s) return 0;
    s->b.style = 0;
    s->menu = menu;
    s->many = true;
    lay_out(h);
    return 1;
}
u32 ce_LoadMenuW(u32 module, u32 name);
u32 ce_GetSubMenu(u32 h, u32 at);
u32 ce_CommandBar_InsertMenubar(u32 h, u32 instance, u32 id, u32 at) { return bar_of(h) ? with_menubar(h, ce_LoadMenuW(instance, id & 0xffff), at) : 0; }
u32 ce_CommandBar_InsertMenubarEx(u32 h, u32 instance, u32 name, u32 at) { return bar_of(h) ? with_menubar(h, instance ? ce_LoadMenuW(instance, name) : name, at) : 0; }
u32 ce_CommandBar_DrawMenuBar(u32 h, u32 at) { (void)at; if (!bar_of(h)) return 0; lay_out(h); return 1; }
u32 ce_CommandBar_GetMenu(u32 h, u32 at) {
    toolbar_t *t = bar_of(h);
    at &= 0xffff;
    if (!t) return 0;
    if (t->shell) return t->all;
    if (at < t->n && t->s[at].many) return t->s[at].menu;
    for (u32 i = 0; i < t->n; i++) if (t->s[i].many) return t->s[i].menu;
    return 0;
}
u32 ce_CommandBar_GetItemWindow(u32 h, u32 at) { toolbar_t *t = bar_of(h); return t && (at & 0xffff) < t->n ? t->s[at & 0xffff].wnd : 0; }
u32 ce_CommandBar_AddAdornments(u32 h, u32 flags, u32 reserved) {
    toolbar_t *t = bar_of(h);
    (void)reserved;
    if (!t) return 0;
    t->adorned = (uint8_t)(CLOSE | ((flags & 0xf000) == 0xf000 ? OK : 0) | ((flags & 0xfff) == 0xb ? HELP : 0));            /* CMDBAR_OK, CMDBAR_HELP */
    control_redraw(h);
    return 1;
}
u32 ce_CommandBar_AlignAdornments(u32 h) { if (!bar_of(h)) return 0; control_redraw(h); return 1; }
u32 ce_IsCommandBarMessage(u32 h, u32 message) {
    const msg_t *m = G(const msg_t, message);
    return m->message == WM_SYSCHAR && window_of(h) && !menus_up() && key_below(h, ce_CharUpperW(m->wparam & 0xffff));
}

/* ---- the rebar ---- */

enum { RB_INSERTBANDA = 0x401, RB_DELETEBAND, RB_GETBARINFO, RB_SETBARINFO, RB_SETBANDINFOA = 0x406, RB_GETRECT = 0x409, RB_INSERTBANDW, RB_SETBANDINFOW, RB_GETBANDCOUNT, RB_GETROWCOUNT, RB_GETROWHEIGHT,
       RB_IDTOINDEX = 0x410, RB_SETBKCOLOR = 0x413, RB_GETBKCOLOR, RB_GETBARHEIGHT = 0x41b, RB_GETBANDINFOW, RB_GETBANDINFOA, RB_MINIMIZEBAND, RB_MAXIMIZEBAND, RB_GETBANDBORDERS = 0x422, RB_SHOWBAND,
       RB_MOVEBAND = 0x427 };
enum { RBBS_BREAK = 1, RBBS_FIXEDSIZE = 2, RBBS_HIDDEN = 8, RBBS_GRIPPERALWAYS = 0x80, RBBS_NOGRIPPER = 0x100, RBS_BANDBORDERS = 0x400,
       RBBIM_STYLE = 1, RBBIM_COLORS = 2, RBBIM_TEXT = 4, RBBIM_IMAGE = 8, RBBIM_CHILD = 16, RBBIM_CHILDSIZE = 32, RBBIM_SIZE = 64, RBBIM_BACKGROUND = 128, RBBIM_ID = 256, RBBIM_IDEALSIZE = 512, RBBIM_LPARAM = 1024 };
typedef struct { u32 size, mask, style, fore, back, text, n; int32_t image; u32 child; int32_t cx_least, cy_least, cx; u32 bitmap, id; int32_t cy, cy_most, step, ideal; u32 param; } bandinfo_t;      /* a REBARBANDINFO */
typedef struct { bandinfo_t i; WCHAR *text; bool last; rect_t r; } band_t;      /* last: always at the end of the first row */
typedef struct { band_t *b; u32 n, room, images, back; int32_t high, rows; bool busy; } rebar_t;

static bool gripped(const rebar_t *t, const band_t *b) { return !b->last && !(b->i.style & RBBS_NOGRIPPER) && (b->i.style & RBBS_GRIPPERALWAYS || (t->n > 1 && !(b->i.style & RBBS_FIXEDSIZE))); }
static int32_t head_of(const rebar_t *t, const band_t *b, u32 hdc) {
    int32_t iw = 0, ih;
    if (b->i.image >= 0 && b->i.mask & RBBIM_IMAGE) images_size(t->images, &iw, &ih);
    return (gripped(t, b) ? 9 : 2) + (iw ? iw + 2 : 0) + (b->text ? control_width(hdc, b->text) + 4 : 0);
}
static void bands_out(u32 h) {                  /* every band into its place, the bar as high as that takes */
    rebar_t *t = control_data(h);
    window_t *w = window_of(h);
    if (!t || t->busy) return;
    t->busy = true;
    int32_t width = control_rect(w).r, line = w->style & RBS_BANDBORDERS ? 2 : 0, y = 0, was = t->high, reserved = 0;
    u32 hdc = ce_GetDC(h);
    for (u32 i = 0; i < t->n; i++) if (t->b[i].last && !(t->b[i].i.style & RBBS_HIDDEN)) reserved += t->b[i].i.cx_least;
    t->rows = 0;
    for (u32 i = 0, end; i < t->n; i = end) {
        int32_t x = 0, room = width - (t->rows ? 0 : reserved), high = 18, x0 = 0;
        bool any = false;
        for (end = i; end < t->n; end++) {      /* how many are in the row */
            const band_t *b = &t->b[end];
            if (b->i.style & RBBS_HIDDEN || b->last) continue;
            int32_t least = head_of(t, b, hdc) + b->i.cx_least, k = b->i.cx > least ? b->i.cx : least;
            if (any && (b->i.style & RBBS_BREAK || x0 + least > room)) break;
            any = true;
            x0 += k;
            if (b->i.cy_least > high) high = b->i.cy_least;
        }
        if (!any) break;
        u32 left = 0;
        for (u32 k = i; k < end; k++) if (!(t->b[k].i.style & RBBS_HIDDEN) && !t->b[k].last) left++;
        for (u32 k = i; k < end; k++) {
            band_t *b = &t->b[k];
            if (b->i.style & RBBS_HIDDEN || b->last) { if (!b->last) b->r = (rect_t){ 0 }; continue; }
            int32_t least = head_of(t, b, hdc) + b->i.cx_least, to = --left ? x + (b->i.cx > least ? b->i.cx : least) : room;
            if (to > room) to = room;
            b->r = (rect_t){ x, y, to, y + high };
            x = to;
        }
        if (!t->rows) for (u32 k = 0, at = (u32)room; k < t->n; k++) if (t->b[k].last) { t->b[k].r = (rect_t){ (int32_t)at, y, (int32_t)at + t->b[k].i.cx_least, y + high }; at += (u32)t->b[k].i.cx_least; }
        t->rows++;
        y += high + line;
    }
    t->high = y;
    u32 n = t->n;
    for (u32 i = 0; i < n && (t = control_data(h)); i++) {
        band_t *b = &t->b[i];
        int32_t head = head_of(t, b, hdc), high = b->i.cy_least > 0 && b->i.cy_least < b->r.b - b->r.t ? b->i.cy_least : b->r.b - b->r.t;
        if (gwe_get(b->i.child, OBJ_WINDOW)) ce_SetWindowPos(b->i.child, 0, b->r.l + head, b->r.t + (b->r.b - b->r.t - high) / 2, b->r.r - b->r.l - head, high, 0x14 | (b->i.style & RBBS_HIDDEN ? 0x80 : 0x40));
    }
    ce_ReleaseDC(h, hdc);
    if (!(t = control_data(h))) return;
    if (t->high != was) { control_align(h, t->high + (window_of(h)->style & CCS_NODIVIDER ? 0 : 2)); control_tell(h, RBN_HEIGHTCHANGE, NULL); }
    if ((t = control_data(h))) { t->busy = false; control_redraw(h); }
}
static void rebar_draw(u32 h, u32 hdc) {
    const rebar_t *t = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!t || !d) return;
    rect_t all = control_rect(w);
    gdi_fill(d, &all, t->back == CLR_DEFAULT ? gdi_system_color(COLOR_BTNFACE) : gdi_rgb(t->back));
    for (u32 i = 0; i < t->n; i++) {
        const band_t *b = &t->b[i];
        rect_t r = b->r;
        if (b->i.style & RBBS_HIDDEN) continue;
        if (w->style & RBS_BANDBORDERS) { rect_t e = { r.l, r.b, r.r, r.b + 2 }; ce_DrawEdge(hdc, P(&e), 6, 2); }
        if (gripped(t, b)) { rect_t g = { r.l + 3, r.t + 3, r.l + 6, r.b - 3 }; ce_DrawEdge(hdc, P(&g), 4, BF_RECT); r.l += 9; } else r.l += 2;
        if (b->i.image >= 0 && b->i.mask & RBBIM_IMAGE && t->images) { int32_t iw, ih; images_size(t->images, &iw, &ih); images_draw(t->images, b->i.image, hdc, r.l, r.t + (r.b - r.t - ih) / 2, ILD_TRANSPARENT); r.l += iw + 2; }
        if (b->text) { ce_SetTextColor(hdc, ce_GetSysColor(COLOR_BTNTEXT)); control_text(hdc, b->text, ~0u, &r, DT_SINGLELINE | DT_VCENTER, false); }
    }
}
static void band_in(band_t *b, const bandinfo_t *i) {
    u32 m = i->mask;
    b->i.mask |= m;
    if (m & RBBIM_STYLE) b->i.style = i->style;
    if (m & RBBIM_COLORS) { b->i.fore = i->fore; b->i.back = i->back; }
    if (m & RBBIM_TEXT) { if (b->text) plat_free(b->text); b->text = i->text ? control_copied(G(const WCHAR, i->text)) : NULL; }
    if (m & RBBIM_IMAGE) b->i.image = i->image;
    if (m & RBBIM_CHILD) b->i.child = i->child;
    if (m & RBBIM_CHILDSIZE) { b->i.cx_least = i->cx_least; b->i.cy_least = i->cy_least; }
    if (m & RBBIM_SIZE) b->i.cx = i->cx;
    if (m & RBBIM_BACKGROUND) b->i.bitmap = i->bitmap;
    if (m & RBBIM_ID) b->i.id = i->id;
    if (m & RBBIM_IDEALSIZE) b->i.ideal = i->ideal;
    if (m & RBBIM_LPARAM) b->i.param = i->param;
}
static void band_out(const band_t *b, bandinfo_t *i) {
    u32 m = i->mask;
    if (m & RBBIM_STYLE) i->style = b->i.style;
    if (m & RBBIM_COLORS) { i->fore = b->i.fore; i->back = b->i.back; }
    if (m & RBBIM_TEXT && i->text && i->n) {
        u32 n = b->text ? ce_wide_length(b->text) : 0;
        if (n > i->n - 1) n = i->n - 1;
        if (n) memcpy(G(WCHAR, i->text), b->text, n * 2);
        G(WCHAR, i->text)[n] = 0;
    }
    if (m & RBBIM_IMAGE) i->image = b->i.image;
    if (m & RBBIM_CHILD) i->child = b->i.child;
    if (m & RBBIM_CHILDSIZE) { i->cx_least = b->i.cx_least; i->cy_least = b->i.cy_least; }
    if (m & RBBIM_SIZE) i->cx = b->r.r - b->r.l;
    if (m & RBBIM_BACKGROUND) i->bitmap = b->i.bitmap;
    if (m & RBBIM_ID) i->id = b->i.id;
    if (m & RBBIM_IDEALSIZE) i->ideal = b->i.ideal;
    if (m & RBBIM_LPARAM) i->param = b->i.param;
}
u32 rebar_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    rebar_t *t = control_data(h);
    if (!t && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    if (for_the_boss(message)) { window_t *w = window_of(h); return w->parent != desktop ? gwe_send(w->parent->h, message, wparam, lparam) : 0; }
    switch (message) {
    case WM_CREATE: if (!(t = control_new(h, sizeof *t))) return ~0u; t->back = CLR_DEFAULT; if (!(window_of(h)->style & 3)) window_of(h)->style |= CCS_TOP; return 0;
    case WM_NCDESTROY: for (u32 i = 0; i < t->n; i++) if (t->b[i].text) plat_free(t->b[i].text); if (t->b) plat_free(t->b); control_free(h); return 0;
    case WM_SIZE: bands_out(h); if ((t = control_data(h)) && t->high) control_align(h, t->high + (window_of(h)->style & CCS_NODIVIDER ? 0 : 2)); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, rebar_draw); return 0;
    case RB_INSERTBANDA: case RB_INSERTBANDW: {
        band_t *p = control_grown(t->b, t->n, &t->room, sizeof *p);
        const bandinfo_t *i = G(const bandinfo_t, lparam);
        if (!p) return 0;
        t->b = p;
        u32 at = wparam > t->n ? t->n : wparam;
        memmove(&p[at + 1], &p[at], (t->n++ - at) * sizeof *p);
        p[at] = (band_t){ .i.image = -1 };
        band_in(&p[at], i);
        window_t *c = gwe_get(p[at].i.child, OBJ_WINDOW);
        if (c && c->parent != window_of(h)) { u32 ce_SetParent(u32 a, u32 b); ce_SetParent(c->h, h); }
        bands_out(h);
        return 1;
    }
    case RB_SETBANDINFOA: case RB_SETBANDINFOW: if (wparam >= t->n) return 0; band_in(&t->b[wparam], G(const bandinfo_t, lparam)); bands_out(h); return 1;
    case RB_GETBANDINFOA: case RB_GETBANDINFOW: if (wparam >= t->n) return 0; band_out(&t->b[wparam], G(bandinfo_t, lparam)); return 1;
    case RB_DELETEBAND:
        if (wparam >= t->n) return 0;
        if (gwe_get(t->b[wparam].i.child, OBJ_WINDOW)) ce_ShowWindow(t->b[wparam].i.child, 0);
        if (t->b[wparam].text) plat_free(t->b[wparam].text);
        memmove(&t->b[wparam], &t->b[wparam + 1], (--t->n - wparam) * sizeof *t->b);
        bands_out(h);
        return 1;
    case RB_SHOWBAND: if (wparam >= t->n) return 0; t->b[wparam].i.style = (t->b[wparam].i.style & ~(u32)RBBS_HIDDEN) | (lparam ? 0 : RBBS_HIDDEN); bands_out(h); return 1;
    case RB_MOVEBAND: {
        if (wparam >= t->n || lparam >= t->n) return 0;
        band_t b = t->b[wparam];
        memmove(&t->b[wparam], &t->b[wparam + 1], (t->n - 1 - wparam) * sizeof b);
        memmove(&t->b[lparam + 1], &t->b[lparam], (t->n - 1 - lparam) * sizeof b);
        t->b[lparam] = b;
        bands_out(h);
        return 1;
    }
    case RB_GETBARINFO: if (G(u32, lparam)[1] & 1) G(u32, lparam)[2] = t->images; return 1;
    case RB_SETBARINFO: if (G(const u32, lparam)[1] & 1) t->images = G(const u32, lparam)[2]; bands_out(h); return 1;
    case RB_GETRECT: if (wparam >= t->n) return 0; *G(rect_t, lparam) = t->b[wparam].r; return 1;
    case RB_GETBANDCOUNT: return t->n;
    case RB_GETROWCOUNT: return (u32)t->rows;
    case RB_GETROWHEIGHT: return wparam < t->n ? (u32)(t->b[wparam].r.b - t->b[wparam].r.t) : 0;
    case RB_GETBARHEIGHT: return (u32)t->high + (window_of(h)->style & CCS_NODIVIDER ? 0 : 2);
    case RB_IDTOINDEX: for (u32 i = 0; i < t->n; i++) if (t->b[i].i.id == wparam) return i; return ~0u;
    case RB_GETBANDBORDERS: { u32 hdc = ce_GetDC(h); *G(rect_t, lparam) = (rect_t){ wparam < t->n ? head_of(t, &t->b[wparam], hdc) : 0, 0, 0, 0 }; ce_ReleaseDC(h, hdc); return 0; }
    case RB_MINIMIZEBAND: case RB_MAXIMIZEBAND: return 0;       /* they keep their places */
    case RB_SETBKCOLOR: { u32 was = t->back; t->back = lparam; control_redraw(h); return was; }
    case RB_GETBKCOLOR: return t->back;
    default: return common_proc(h, message, wparam, lparam);
    }
}

static rebar_t *rebar_of(u32 h) { return is_class(window_of(h), rebar_name) ? control_data(h) : NULL; }
u32 ce_CommandBands_Create(u32 instance, u32 parent, u32 id, u32 style, u32 images) {
    if (!gwe_start()) return 0;
    common_start();
    u32 h = ce_CreateWindowExW(0, P(rebar_name), 0, style | WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, id, instance, 0);
    if (h && images) gwe_send(h, RB_SETBARINFO, 0, P(&(u32[3]){ 12, 1, images }));
    return h;
}
static u32 band_with_bar(u32 h, u32 instance, const bandinfo_t *from) {
    bandinfo_t i = *from;
    if (!(i.mask & RBBIM_CHILD)) {
        if (!(i.child = made(h, WS_VISIBLE | CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER, i.mask & RBBIM_ID ? i.id : 0, instance, P(class_name)))) return 0;
        i.mask |= RBBIM_CHILD;
    }
    if (!(i.mask & RBBIM_CHILDSIZE)) { i.cx_least = 0; i.cy_least = BAR_HEIGHT; i.mask |= RBBIM_CHILDSIZE; }
    return gwe_send(h, RB_INSERTBANDW, ~0u, P(&i));
}
u32 ce_CommandBands_AddBands(u32 h, u32 instance, u32 n, u32 bands) {
    const uint8_t *p = G(const uint8_t, bands);
    if (!rebar_of(h)) return 0;
    for (u32 i = 0; i < n; i++, p += *(const u32 *)(const void *)p) {
        bandinfo_t b = { 0 };
        u32 size = *(const u32 *)(const void *)p;               /* an older one is shorter */
        if (size < 56) return 0;
        memcpy(&b, p, size < sizeof b ? size : sizeof b);
        if (!band_with_bar(h, instance, &b)) return 0;
    }
    return 1;
}
u32 ce_CommandBands_GetCommandBar(u32 h, u32 i) { const rebar_t *t = rebar_of(h); return t && i < t->n ? t->b[i].i.child : 0; }
u32 ce_CommandBands_AddAdornments(u32 h, u32 instance, u32 flags, u32 band) {
    rebar_t *t = rebar_of(h);
    int32_t n = 1 + ((flags & 0xf000) == 0xf000) + ((flags & 0xfff) == 0xb);
    if (!t || !band_with_bar(h, instance, &(bandinfo_t){ .mask = RBBIM_STYLE | RBBIM_CHILDSIZE | RBBIM_ID, .style = RBBS_FIXEDSIZE | RBBS_NOGRIPPER, .cx_least = n * SMALL + 6, .cy_least = BAR_HEIGHT, .id = band ? G(const bandinfo_t, band)->id : 0xffff })) return 0;
    if (!(t = rebar_of(h)) || !t->n) return 0;
    t->b[t->n - 1].last = true;
    ce_CommandBar_AddAdornments(t->b[t->n - 1].i.child, flags, 0);
    bands_out(h);
    return 1;
}
u32 ce_CommandBands_Show(u32 h, u32 on) { return ce_CommandBar_Show(h, on); }
u32 ce_CommandBands_GetRestoreInformation(u32 h, u32 i, u32 to) {
    const rebar_t *t = rebar_of(h);
    struct { u32 size, id, style, cx, whole; } *r = G(void, to);
    if (!t || i >= t->n || r->size < sizeof *r) return 0;
    *r = (__typeof__(*r)){ r->size, t->b[i].i.id, t->b[i].i.style, (u32)(t->b[i].r.r - t->b[i].r.l), 0 };
    return 1;
}
