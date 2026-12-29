/*
 * pico-pxa: dialogs: from their templates, what their keys do, their items; MessageBox. The scheme
 * is WINN's (murm386, apps/win/user/dialog.c).
 * SPDX-License-Identifier: MIT
 *
 * A dialog's extra words are DWL_MSGRESULT, DWL_DLGPROC, DWL_USER and, 12 bytes on, our state.
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

enum { IDOK = 1, IDCANCEL, IDABORT, IDRETRY, IDIGNORE, IDYES, IDNO };
enum { DS_ABSALIGN = 1, DS_SETFONT = 0x40, DS_MODALFRAME = 0x80, DS_CONTROL = 0x400, DS_CENTER = 0x800, WS_EX_CONTROLPARENT = 0x10000 };
enum { HAS_DEFID = 0x534b };
typedef struct { u32 font, def, lit, focus, result, boss; int32_t bx, by; bool ended, modal; } dlg_t;
/* def: the default button's id; lit: which one looks like it now; focus: to come back to; boss: to be enabled again */

static u32 fail(u32 error) { ce_last_error = error; return 0; }
static dlg_t *state(u32 h) { window_t *w = gwe_get(h, OBJ_WINDOW); return w && w->dialog ? (dlg_t *)(uintptr_t)w->extra[3] : NULL; }
static bool usable(const window_t *w) { return (w->style & (WS_VISIBLE | WS_DISABLED)) == WS_VISIBLE; }
static u32 code_of(u32 h, const msg_t *m) { return gwe_send(h, WM_GETDLGCODE, m ? m->wparam : 0, P(m)); }

/* ---- from control to control ---- */

/* The next one in the order of the template, round and round; a page of controls stands for them */
static window_t *after(window_t *top, window_t *c) {
    if (c != top && c->ex & WS_EX_CONTROLPARENT && c->child && usable(c)) return c->child;
    while (c != top && !c->next) c = c->parent;
    return c == top ? top->child : c->next;
}
static window_t *item_of(window_t *top, window_t *c) {          /* the one that c is in, or is */
    while (c && c != top && c->parent != top && !(c->parent->ex & WS_EX_CONTROLPARENT)) c = c->parent;
    return c == top ? NULL : c;
}
u32 ce_GetNextDlgTabItem(u32 h, u32 ctl, u32 back) {
    window_t *top = window_of(h), *from = ctl ? window_of(ctl) : NULL, *found = NULL;
    if (!top || !top->child) return 0;
    from = from && window_inside(from, top) ? item_of(top, from) : NULL;
    window_t *first = after(top, from ? from : top), *c = first;
    do {
        if (c == from) break;
        if (usable(c) && c->style & WS_TABSTOP) { if (!back) return c->h; found = c; }
        c = after(top, c);
    } while (c != first);
    return found ? found->h : from ? from->h : 0;
}
u32 ce_GetNextDlgGroupItem(u32 h, u32 ctl, u32 back) {
    window_t *top = window_of(h), *from = ctl ? window_of(ctl) : NULL, *found = NULL;
    if (!top || !top->child) return 0;
    if (!from) from = top->child;
    if (!window_inside(from, top) || !(from = item_of(top, from))) return 0;
    window_t *first = from->parent->child, *c;                  /* a group begins at WS_GROUP */
    for (c = first; c != from->next; c = c->next) if (c->style & WS_GROUP) first = c;
    c = from;
    do {
        c = c->next;
        if (!c || c->style & WS_GROUP) c = first;
        if (c != from && usable(c)) { if (!back) return c->h; found = c; }
    } while (c != from);
    return found ? found->h : from->h;
}

/* Enter presses the button with the focus, else the default one: that one gets the black edge */
static void show_default(u32 h, u32 at) {
    enum { PUSH = DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON };
    dlg_t *d = state(h);
    u32 want = d && at && code_of(at, NULL) & PUSH ? at : (d = state(h)) && d->def ? ce_GetDlgItem(h, d->def) : 0;
    if (!(d = state(h)) || d->lit == want) return;
    u32 was = d->lit;
    d->lit = want;
    if (gwe_get(was, OBJ_WINDOW) && code_of(was, NULL) & DLGC_DEFPUSHBUTTON) gwe_send(was, BM_SETSTYLE, BS_PUSHBUTTON, 1);
    if (gwe_get(want, OBJ_WINDOW) && code_of(want, NULL) & DLGC_UNDEFPUSHBUTTON) gwe_send(want, BM_SETSTYLE, BS_DEFPUSHBUTTON, 1);
}
void dialog_focus(window_t *w) {                /* from SetFocus */
    window_t *top = w->parent;
    while (top && !top->dialog) top = top->parent;
    if (!top) return;
    state(top->h)->focus = w->h;
    show_default(top->h, w->h);
}
static void focus_on(u32 c) {
    if (!window_of(c)) return;
    if (code_of(c, NULL) & DLGC_HASSETSEL) gwe_send(c, EM_SETSEL, 0, ~0u);
    ce_SetFocus(c);
}
static void focus_again(u32 h) {
    const dlg_t *d = state(h);
    window_t *w = d ? gwe_get(d->focus, OBJ_WINDOW) : NULL, *top = window_of(h);
    if (w && window_inside(w, top) && usable(w)) { ce_SetFocus(w->h); return; }
    u32 first = ce_GetNextDlgTabItem(h, 0, 0);
    if (first) focus_on(first);
}

/* ---- the window procedure ---- */

u32 ce_DefDlgProcW(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    if (w->dialog && w->extra[1]) {
        w->extra[0] = 0;
        u32 r = (u32)xlat_call(h, message, wparam, lparam, w->extra[1]);
        if (message == WM_INITDIALOG) return r;
        if (r && ((message >= WM_CTLCOLOREDIT - 1 && message <= WM_CTLCOLORSTATIC) || message == WM_COMPAREITEM || message == WM_VKEYTOITEM || message == WM_CHARTOITEM)) return r;
        if (!(w = window_of(h))) return 0;
        if (r && message != WM_NCDESTROY) return w->extra[0];
    }
    dlg_t *d = state(h);
    if (d) switch (message) {
    case WM_ERASEBKGND: {
        rect_t r = control_rect(w);
        u32 brush = gwe_send(h, WM_CTLCOLORDLG, wparam, h);
        ce_FillRect(wparam, P(&r), gdi_brush(brush) ? brush : ce_GetSysColorBrush(COLOR_BTNFACE));
        return 1;
    }
    case WM_CLOSE: {
        u32 b = ce_GetDlgItem(h, IDCANCEL);
        if (!b || !(window_of(b)->style & WS_DISABLED)) gwe_post(h, WM_COMMAND, IDCANCEL, b);
        return 0;
    }
    case WM_ACTIVATE: if (wparam & 0xffff) focus_again(h); return 0;
    case WM_SETFOCUS: focus_again(h); return 0;
    case WM_NEXTDLGCTL: focus_on(lparam & 0xffff ? wparam : ce_GetNextDlgTabItem(h, focus ? focus->h : 0, wparam)); return 0;
    case DM_GETDEFID: return d->def ? d->def | (u32)HAS_DEFID << 16 : 0;
    case DM_SETDEFID: d->def = wparam & 0xffff; show_default(h, focus && window_inside(focus, w) ? focus->h : 0); return 1;
    case WM_GETFONT: return d->font;
    case WM_NCDESTROY:
        w->dialog = false;
        if (d->font) ce_DeleteObject(d->font);
        plat_free(d);
        return 0;
    default: break;
    }
    return ce_DefWindowProcW(h, message, wparam, lparam);
}

/* ---- to make one ---- */

/* The window, with no control yet. r: all of it, on the screen or in its parent */
static u32 begin(u32 owner, u32 instance, u32 class, u32 title, u32 style, u32 ex, const rect_t *r, u32 proc) {
    dlg_t *d = gwe_start() ? plat_alloc(sizeof *d, 8) : NULL;
    if (!d) return 0;
    u32 h = ce_CreateWindowExW(ex, class, title, style & ~(u32)WS_VISIBLE, r->l, r->t, r->r - r->l, r->b - r->t, owner, 0, instance, 0);
    window_t *w = h ? window_of(h) : NULL;
    if (!w || w->cls->extra < 16) { if (w) ce_DestroyWindow(h); plat_free(d); return 0; }
    *d = (dlg_t){ .def = IDOK, .bx = 6, .by = 13 };
    w->dialog = true;
    w->extra[1] = proc;
    w->extra[3] = P(d);
    return h;
}
static u32 add(u32 h, u32 instance, u32 class, u32 title, u32 style, u32 ex, const rect_t *r, u32 id, u32 data) {
    u32 c = ce_CreateWindowExW(ex, class, title, style | WS_CHILD, r->l, r->t, r->r - r->l, r->b - r->t, h, id, instance, data);
    dlg_t *d = state(h);
    if (!c || !d) return 0;
    if (d->font) gwe_send(c, WM_SETFONT, d->font, 0);
    if (code_of(c, NULL) & DLGC_DEFPUSHBUTTON && (d = state(h))) { d->def = id; d->lit = c; }
    return c;
}
static void started(u32 h, u32 param) {
    u32 r = gwe_send(h, WM_INITDIALOG, ce_GetNextDlgTabItem(h, 0, 0), param);
    window_t *w = gwe_get(h, OBJ_WINDOW);
    dlg_t *d = state(h);
    if (!r || !d || d->ended || w->style & DS_CONTROL) return;
    u32 first = ce_GetNextDlgTabItem(h, 0, 0);
    if (first) focus_on(first); else ce_SetFocus(h);
}
/* Until EndDialog; boss: disabled so long */
static u32 run(u32 h) {
    dlg_t *d = state(h);
    u32 boss = d ? d->boss : 0;
    if (d && !d->ended) ce_ShowWindow(h, 5);
    while ((d = state(h)) && !d->ended) {
        msg_t m;
        if (!ce_GetMessageW(P(&m), 0, 0, 0)) { ce_PostQuitMessage(m.wparam); break; }
        if (ce_IsDialogMessageW(h, P(&m))) continue;
        ce_TranslateMessage(P(&m));
        ce_DispatchMessageW(P(&m));
    }
    u32 result = d ? d->result : 0;
    if (boss && (!d || d->boss) && gwe_get(boss, OBJ_WINDOW)) ce_EnableWindow(boss, 1);          /* not with EndDialog */
    if (state(h)) ce_DestroyWindow(h);
    return result;
}
u32 ce_EndDialog(u32 h, u32 result) {
    window_t *w = window_of(h);
    dlg_t *d = state(h);
    if (!d) return 0;
    d->ended = true;
    d->result = result;
    if (!d->modal) return 1;
    u32 boss = d->boss;
    d->boss = 0;
    if (boss && window_of(boss)) ce_EnableWindow(boss, 1);      /* first, so that it becomes the active one */
    bool was = active == w;
    if (window_of(h)) ce_ShowWindow(h, 0);
    if (was && boss && window_of(boss)) window_activate(boss, 1);
    gwe_post(h, 0, 0, 0);                       /* run() may wait */
    return 1;
}
/* It waits for a modal dialog: its handle if it is to be enabled again */
static u32 disabled(u32 owner) {
    window_t *o = owner ? window_of(owner) : NULL;
    if (!o || o == desktop || (o = window_root(o))->style & WS_DISABLED) return 0;
    u32 h = o->h;
    ce_EnableWindow(h, 0);
    return h;
}

/* ---- templates ---- */

static const uint16_t *name_at(const uint16_t *p, u32 *name) {  /* a number after 0xffff, or a string */
    *name = P(p);
    if (*p == 0xffff) return p + 2;
    while (*p++) { }
    return p;
}
static int32_t scaled(int32_t v, int32_t base, int32_t per) { int32_t n = v * base; return (n < 0 ? n - per / 2 : n + per / 2) / per; }
static rect_t scaled_rect(int32_t x, int32_t y, int32_t w, int32_t h, const dlg_t *d) {
    rect_t r = { scaled(x, d->bx, 4), scaled(y, d->by, 8), 0, 0 };
    r.r = r.l + scaled(w, d->bx, 4);
    r.b = r.t + scaled(h, d->by, 8);
    return r;
}
static void base_units(u32 font, dlg_t *d) {
    static const WCHAR all[] = u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    u32 hdc = ce_GetDC(0);
    if (font) ce_SelectObject(hdc, font);
    d->bx = (gdi_text_width(gdi_dc(hdc), all, 52) / 26 + 1) / 2;
    d->by = gdi_text_height(gdi_dc(hdc));
    ce_ReleaseDC(0, hdc);
}
typedef struct { bool extended; u32 style, ex, n, class, title, font; dlg_t units; rect_t r; } head_t;
static const uint16_t *read_head(const uint16_t *t, head_t *k) {                /* where the controls begin */
    bool extended = t[1] == 0xffff;             /* a DLGTEMPLATEEX */
    *k = (head_t){ .extended = extended, .style = extended ? t[6] | (u32)t[7] << 16 : t[0] | (u32)t[1] << 16, .ex = extended ? t[4] | (u32)t[5] << 16 : t[2] | (u32)t[3] << 16 };
    const uint16_t *p = t + (extended ? 8 : 4);
    u32 menu;
    k->n = *p++;
    const int16_t *at = (const int16_t *)p;
    p = name_at(p + 4, &menu);                  /* CE has no menu bars */
    p = name_at(p, &k->class);
    if (*G(const uint16_t, k->class) == 0xffff) k->class = G(const uint16_t, k->class)[1];
    else if (!*G(const uint16_t, k->class)) k->class = P(u"#32770");
    p = name_at(p, &k->title);
    if (k->style & DS_SETFONT) {
        logfont_t f = { .height = -(int32_t)((p[0] * 96u + 36) / 72), .weight = extended ? p[1] : 400, .italic = extended ? (uint8_t)p[2] : 0 };
        p += extended ? 3 : 1;
        for (u32 i = 0; i < 31 && p[i]; i++) f.face[i] = p[i];
        while (*p++) { }
        k->font = ce_CreateFontIndirectW(P(&f));
    }
    base_units(k->font, &k->units);
    k->r = scaled_rect(at[0] == INT16_MIN ? 0 : at[0], at[1] == INT16_MIN ? 0 : at[1], at[2], at[3], &k->units);
    return p;
}
point_t dialog_size(const uint16_t *t) {
    head_t k;
    read_head(t, &k);
    if (k.font) ce_DeleteObject(k.font);
    return (point_t){ k.r.r - k.r.l, k.r.b - k.r.t };
}
static u32 create(u32 instance, const uint16_t *t, u32 owner, u32 proc, u32 param, bool modal, bool page) {
    static const WCHAR *const classes[6] = { u"BUTTON", u"EDIT", u"STATIC", u"LISTBOX", u"SCROLLBAR", u"COMBOBOX" };
    if (!t || !gwe_start()) return 0;
    head_t k;
    const uint16_t *p = read_head(t, &k);
    const bool extended = k.extended;
    const dlg_t units = k.units;
    u32 style = k.style, ex = k.ex, n = k.n, class = k.class, font = k.font;
    rect_t r = k.r;
    if (page) { style = (style & ~(u32)(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | DS_MODALFRAME | WS_VISIBLE)) | WS_CHILD | DS_CONTROL; r = rect_moved(&r, -r.l, -r.t); }
    if (style & DS_MODALFRAME) ex |= WS_EX_DLGMODALFRAME;
    if (style & DS_CONTROL) { ex |= WS_EX_CONTROLPARENT; style &= ~(u32)(WS_CAPTION | WS_SYSMENU); }
    bool child = style & WS_CHILD;
    ce_AdjustWindowRectEx(P(&r), style, 0, ex);
    window_t *o = owner ? window_of(owner) : NULL;
    if (!child) {
        rect_t s = gdi_screen_rect;
        if (style & DS_CENTER) r = rect_moved(&r, (s.r - (r.r - r.l)) / 2 - r.l, (s.b - (r.b - r.t)) / 2 - r.t);
        else if (o && !(style & DS_ABSALIGN)) r = rect_moved(&r, o->client.l, o->client.t);
        r = rect_moved(&r, r.r > s.r ? s.r - r.r : 0, r.b > s.b ? s.b - r.b : 0);               /* all of it to be seen */
        r = rect_moved(&r, r.l < 0 ? -r.l : 0, r.t < 0 ? -r.t : 0);
    }
    u32 boss = modal ? disabled(owner) : 0, h = begin(owner, instance, class, k.title, style, ex, &r, proc);
    dlg_t *d = state(h);
    if (!d) { if (font) ce_DeleteObject(font); if (boss) ce_EnableWindow(boss, 1); return 0; }
    d->font = font;
    d->bx = units.bx;
    d->by = units.by;
    d->modal = modal;
    d->boss = boss;

    for (; n--; ) {
        p = (const uint16_t *)((P(p) + 3) & ~3u);
        u32 id, name, data = 0;
        const int16_t *at;
        if (extended) { ex = p[2] | (u32)p[3] << 16; style = p[4] | (u32)p[5] << 16; p += 6; } else { style = p[0] | (u32)p[1] << 16; ex = p[2] | (u32)p[3] << 16; p += 4; }
        at = (const int16_t *)p;
        id = extended ? p[4] | (u32)p[5] << 16 : p[4];
        p = name_at(p + (extended ? 6 : 5), &class);
        if (*G(const uint16_t, class) == 0xffff) { class = G(const uint16_t, class)[1]; if (class - 0x80 < 6) class = P(classes[class - 0x80]); }
        p = name_at(p, &name);
        if (*p) data = P(p);                    /* its bytes, after their number */
        p += 1 + (*p + 1u) / 2;
        r = scaled_rect(at[0], at[1], at[2], at[3], &units);
        if (!add(h, instance, class, name, style, ex, &r, id, data)) {
            if (!state(h)) return 0;
            if (boss) { ce_EnableWindow(boss, 1); }
            ce_DestroyWindow(h);
            return 0;
        }
    }
    if (font && proc) xlat_call(h, WM_SETFONT, font, 0, proc);
    started(h, param);
    return state(h) ? h : 0;
}
u32 ce_CreateDialogIndirectParamW(u32 instance, u32 template, u32 owner, u32 proc, u32 param) {
    const uint16_t *t = G(const uint16_t, template);
    u32 h = create(instance, t, owner, proc, param, false, false);
    if (h && (t[1] == 0xffff ? t[7] : t[1]) & (WS_VISIBLE >> 16)) { ce_ShowWindow(h, 5); if (window_of(h)) ce_UpdateWindow(h); }
    return h && window_of(h) ? h : 0;
}
u32 ce_DialogBoxIndirectParamW(u32 instance, u32 template, u32 owner, u32 proc, u32 param) {
    if (owner && !window_of(owner)) return 0;
    u32 h = create(instance, G(const uint16_t, template), owner, proc, param, true, false);
    return h ? run(h) : ~0u;
}
u32 dialog_page(u32 instance, const uint16_t *t, u32 parent, u32 proc, u32 param) { return create(instance, t, parent, proc, param, false, true); }
u32 dialog_new(u32 owner, u32 instance, u32 title, u32 style, u32 ex, const rect_t *r, u32 proc, bool modal) {
    u32 boss = modal ? disabled(owner) : 0, h = begin(owner, instance, P(u"#32770"), title, style, ex, r, proc);
    dlg_t *d = state(h);
    if (!d) { if (boss) ce_EnableWindow(boss, 1); return 0; }
    d->modal = modal;
    d->boss = boss;
    return h;
}
u32 dialog_add(u32 h, u32 class, u32 title, u32 style, const rect_t *r, u32 id) { return add(h, 0, class, title, style, 0, r, id, 0); }
u32 dialog_start(u32 h, u32 param, bool modal) { started(h, param); return modal ? run(h) : state(h) ? h : 0; }
u32 ce_GetDialogBaseUnits(void) { return two_words(6, 13); }
u32 ce_MapDialogRect(u32 h, u32 rect) {
    const dlg_t *d = state(h);
    rect_t *r = G(rect_t, rect);
    if (!d) return fail(1421);                  /* ERROR_CONTROL_ID_NOT_FOUND */
    *r = (rect_t){ scaled(r->l, d->bx, 4), scaled(r->t, d->by, 8), scaled(r->r, d->bx, 4), scaled(r->b, d->by, 8) };
    return 1;
}

/* ---- the keys ---- */

static u32 by_letter(window_t *top, u32 letter) {               /* the control whose text has it after a & */
    letter = ce_CharUpperW(letter & 0xffff);
    if (!top->child || letter <= ' ') return 0;
    window_t *c = after(top, top), *first = c;
    do {
        for (const WCHAR *s = usable(c) ? c->text : NULL; s && *s; s++) {
            if (*s != '&' || !*++s || *s == '&') { if (!*s) break; continue; }
            if (ce_CharUpperW(*s) == letter) return c->h;
            break;
        }
        c = after(top, c);
    } while (c != first);
    return 0;
}
static u32 chosen_of_group(u32 h, u32 c) {      /* Tab goes to the radio button that is on */
    window_t *w = window_of(c);
    if (!w || !(code_of(c, NULL) & DLGC_RADIOBUTTON) || gwe_send(c, BM_GETCHECK, 0, 0)) return c;
    u32 k = c;
    for (u32 n = 0; n < 64 && (k = ce_GetNextDlgGroupItem(h, k, 0)) && k != c; n++) if (code_of(k, NULL) & DLGC_RADIOBUTTON && gwe_send(k, BM_GETCHECK, 0, 0) == 1) return k;
    return c;
}
static void command(u32 h, u32 id) {            /* as if its button were pressed */
    u32 b = ce_GetDlgItem(h, id);
    if (!b || !(window_of(b)->style & WS_DISABLED)) gwe_send(h, WM_COMMAND, id, b);
}
u32 ce_IsDialogMessageW(u32 h, u32 msg) {
    const msg_t m = *G(const msg_t, msg);
    window_t *top = window_of(h), *w = m.hwnd ? gwe_get(m.hwnd, OBJ_WINDOW) : NULL;
    if (!top || !w || !window_inside(w, top)) return 0;
    bool key = m.message == WM_KEYDOWN, letter = m.message == WM_CHAR || m.message == WM_SYSCHAR;
    u32 code = (key || letter) && w != top ? code_of(m.hwnd, &m) : 0;
    if (!window_of(h)) return 1;
    if (key && !(code & DLGC_WANTALLKEYS)) switch (m.wparam) {
    case VK_TAB:
        if (code & DLGC_WANTTAB) break;
        focus_on(chosen_of_group(h, ce_GetNextDlgTabItem(h, w == top ? 0 : m.hwnd, gwe_key_down(VK_SHIFT))));
        return 1;
    case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN: {
        if (code & DLGC_WANTARROWS || w == top) break;
        u32 c = ce_GetNextDlgGroupItem(h, m.hwnd, m.wparam == VK_LEFT || m.wparam == VK_UP);
        if (!c || c == m.hwnd) return 1;
        focus_on(c);
        if (window_of(c) && code_of(c, NULL) & DLGC_RADIOBUTTON && (window_of(c)->style & 15) == BS_AUTORADIOBUTTON) gwe_send(c, BM_CLICK, 0, 0);
        return 1;
    }
    case VK_RETURN: {
        if (code & (DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON)) { gwe_send(m.hwnd, BM_CLICK, 0, 0); return 1; }
        u32 id = gwe_send(h, DM_GETDEFID, 0, 0);
        command(h, id >> 16 == HAS_DEFID ? id & 0xffff : IDOK);
        return 1;
    }
    case VK_ESCAPE: command(h, IDCANCEL); return 1;
    default: break;
    }
    if (letter && (m.message == WM_SYSCHAR || !(code & DLGC_WANTCHARS))) {
        u32 c = by_letter(top, m.wparam), kind = c ? code_of(c, NULL) : 0;
        if (c && window_of(c)) {
            if (kind & DLGC_STATIC) c = ce_GetNextDlgTabItem(h, c, 0);          /* a name: what it is for comes after it */
            focus_on(c);
            if (kind & DLGC_BUTTON && window_of(c)) gwe_send(c, BM_CLICK, 0, 0);
            return 1;
        }
    }
    ce_TranslateMessage(msg);
    ce_DispatchMessageW(msg);
    return 1;
}

/* ---- items ---- */

u32 ce_SetDlgItemTextW(u32 h, u32 id, u32 s) { u32 c = ce_GetDlgItem(h, id); return c ? ce_SetWindowTextW(c, s) : fail(1421); }
u32 ce_GetDlgItemTextW(u32 h, u32 id, u32 to, u32 cap) {
    u32 c = ce_GetDlgItem(h, id);
    if (cap && to) *G(WCHAR, to) = 0;
    return c ? ce_GetWindowTextW(c, to, cap) : fail(1421);
}
u32 ce_SetDlgItemInt(u32 h, u32 id, u32 v, u32 sign) {
    WCHAR s[12];
    ce_format(s, 12, true, sign ? "%d" : "%u", false, &v);
    return ce_SetDlgItemTextW(h, id, P(s));
}
u32 ce_GetDlgItemInt(u32 h, u32 id, u32 good, u32 sign) {
    WCHAR s[24];
    const WCHAR *p = s;
    u32 v = 0, digits = 0;
    if (good) *G(u32, good) = 0;
    if (!ce_GetDlgItemTextW(h, id, P(s), 24)) return 0;
    while (*p == ' ') p++;
    bool minus = sign && *p == '-';
    if (minus) p++;
    for (; *p >= '0' && *p <= '9' && digits < 11; p++, digits++) {
        if (v > (~0u - (*p - '0')) / 10) return 0;
        v = v * 10 + (*p - '0');
    }
    if (!digits || *p || (sign && v > 0x7fffffffu + minus)) return 0;
    if (good) *G(u32, good) = 1;
    return minus ? 0 - v : v;
}
u32 ce_CheckRadioButton(u32 h, u32 first, u32 last, u32 on) {
    for (u32 id = first; id <= last; id++) { u32 c = ce_GetDlgItem(h, id); if (c) gwe_send(c, BM_SETCHECK, id == on, 0); }
    return 1;
}

/* ---- MessageBox ---- */

static const WCHAR *const names[8] = { u"", u"OK", u"Cancel", u"&Abort", u"&Retry", u"&Ignore", u"&Yes", u"&No" };
static u32 box_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    (void)lparam;
    u32 id = wparam & 0xffff;
    if (message != WM_COMMAND || id - 1 > 6) return 0;             /* WM_INITDIALOG too: it sets the focus itself */
    if (!ce_GetDlgItem(h, id)) { if (id == IDCANCEL && ce_GetDlgItem(h, IDOK)) id = IDOK; else return 1; }
    ce_EndDialog(h, id);
    return 1;
}
u32 ce_MessageBoxW(u32 owner, u32 text, u32 title, u32 type) {
    enum { MARGIN = 10, ICON = 32, GAP = 8, WIDTH = 64, HEIGHT = 22 };
    static const uint16_t sets[6] = { IDOK, IDOK | IDCANCEL << 4, IDABORT | IDRETRY << 4 | IDIGNORE << 8, IDYES | IDNO << 4 | IDCANCEL << 8, IDYES | IDNO << 4, IDRETRY | IDCANCEL << 4 };
    char line[200];
    if (title && ce_to_utf8(line, sizeof line - 3, G(const WCHAR, title)) != ~0u) { strcat(line, ": "); plat_debug(line); }    /* for the log */
    if (text && ce_to_utf8(line, sizeof line, G(const WCHAR, text)) != ~0u) plat_debug(line);
    plat_debug("\n");
    if (!gwe_start()) return IDOK;

    u32 set = sets[(type & 15) < 6 ? type & 15 : 0], n = set > 0xff ? 3 : set > 0xf ? 2 : 1, def = type >> 8 & 3, icon = type >> 4 & 7;
    if (!text) text = P(u"");
    if (!title) title = P(u"Error");
    if (def >= n) def = 0;
    if (icon > 4) icon = 0;
    int32_t left = MARGIN + (icon ? ICON + MARGIN : 0), least = (int32_t)n * (WIDTH + GAP) - GAP + 2 * MARGIN;
    rect_t r = { 0, 0, gdi_screen.w - left - MARGIN - 16, 0 }, at;
    u32 hdc = ce_GetDC(0);
    ce_DrawTextW(hdc, text, ~0u, P(&r), DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
    ce_ReleaseDC(0, hdc);
    int32_t tw = r.r, th = r.b, high = icon && th < ICON ? ICON : th, w = left + tw + MARGIN;
    if (w < least) w = least;
    const u32 style = (u32)WS_POPUP | WS_CAPTION | WS_SYSMENU;
    r = (rect_t){ 0, 0, w, high + 3 * MARGIN + HEIGHT };
    ce_AdjustWindowRectEx(P(&r), style, 0, WS_EX_DLGMODALFRAME);
    r = rect_moved(&r, (gdi_screen.w - (r.r - r.l)) / 2 - r.l, (gdi_screen.h - (r.b - r.t)) / 2 - r.t);
    window_t *o = owner ? window_of(owner) : NULL;
    u32 boss = o ? disabled(owner) : 0, h = begin(o ? owner : 0, 0, P(u"#32770"), title, style, WS_EX_DLGMODALFRAME | (type & 0x40000 ? WS_EX_TOPMOST : 0), &r, P(box_proc));
    dlg_t *d = state(h);
    if (!d) { if (boss) ce_EnableWindow(boss, 1); return 0; }
    d->modal = true;
    d->boss = boss;
    if (icon) {
        u32 c = add(h, 0, P(u"STATIC"), 0, WS_VISIBLE | 3, 0, &(rect_t){ MARGIN, MARGIN, MARGIN + ICON, MARGIN + ICON }, ~0u, 0);     /* SS_ICON */
        if (c) gwe_send(c, 0x170, ce_LoadIconW(0, 32512 + icon), 0);            /* STM_SETICON */
    }
    at = (rect_t){ left, MARGIN + (high - th) / 2, left + tw, MARGIN + (high - th) / 2 + th };
    add(h, 0, P(u"STATIC"), text, WS_VISIBLE | 0x80, 0, &at, ~0u, 0);           /* SS_NOPREFIX */
    for (u32 i = 0; i < n; i++) {
        int32_t x = (w - least) / 2 + MARGIN + (int32_t)i * (WIDTH + GAP), y = high + 2 * MARGIN;
        u32 id = set >> (i * 4) & 15;
        add(h, 0, P(u"BUTTON"), P(names[id]), WS_VISIBLE | WS_TABSTOP | (i ? 0 : WS_GROUP) | (i == def), 0, &(rect_t){ x, y, x + WIDTH, y + HEIGHT }, id, 0);
    }
    started(h, 0);
    if (state(h)) focus_on(ce_GetDlgItem(h, set >> (def * 4) & 15));
    return run(h);
}
u32 ce_MessageBeep(u32 type) { (void)type; return 1; }
