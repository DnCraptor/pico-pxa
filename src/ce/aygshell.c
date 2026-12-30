/*
 * pico-pxa: AYGSHELL, the shell of a Pocket PC as its programs see it: a line at the upper edge of
 * the screen with the title of the active window and an X or an "ok", which the system draws, and
 * a bar of menus at the lower edge, which is the program's window.
 * SPDX-License-Identifier: MIT
 *
 * The upper line is a window with no thread: window.c draws it at once and message.c gives it the
 * mouse's buttons. It is there only for programs that use AYGSHELL, right under their active window.
 */
#include <string.h>

#include "common.h"
#include "api.h"

typedef uint32_t u32;

enum { LINE = 26, SIP = 80, BUTTON = 20, IDOK = 1, WS_NONAVDONEBUTTON = 0x20000 };       /* programs know the 26 by heart */
enum { HWND_BOTTOM = 1 };

window_t *shell_bar;
static bool wanted, held, pressed;              /* AYGSHELL is used; the line's button is held, and the mouse is over it */
static u32 whole;                               /* this window has the screen without the line */

static bool captioned(const window_t *w) { return (w->style & WS_CAPTION) == WS_CAPTION && !(w->style & WS_CHILD); }
static bool is_bar(const window_t *w) { return w->cls && !ce_wide_compare(w->cls->name, u"menu_worker", ~0u); }
static window_t *top_one(void) { return active && is_bar(active) && active->owner ? active->owner : active; }
/* 0: no button, WM_CLOSE: an X, WM_COMMAND: ok */
static u32 button(void) {
    const window_t *w = top_one();
    if (!w || (captioned(w) && w->owner)) return 0;
    if (!captioned(w) && w->ex & WS_EX_CAPTIONOKBTN) return WM_COMMAND;
    return !captioned(w) && w->style & WS_NONAVDONEBUTTON ? 0 : WM_CLOSE;
}
static rect_t button_rect(void) { rect_t r = shell_bar->rc; return (rect_t){ r.r - BUTTON - 4, r.t + (LINE - BUTTON) / 2, r.r - 4, r.t + (LINE - BUTTON) / 2 + BUTTON }; }

void shell_draw(const region_t *part) {
    font_t *font = gwe_get(ce_GetStockObject(13), OBJ_FONT);    /* SYSTEM_FONT */
    dc_t d = { .s = &gdi_screen, .clip = *part, .font = font };
    const window_t *w = top_one();
    const rect_t r = shell_bar->rc;
    u32 kind = button(), back = gdi_system_color(2), fore = gdi_system_color(9);
    gdi_fill(&d, &r, back);
    if (kind) {
        const rect_t b = button_rect();
        const bool down = held && pressed;
        const u32 in = down ? fore : back, on = down ? back : fore;
        gdi_fill(&d, &(rect_t){ b.l + 2, b.t, b.r - 2, b.b }, fore);            /* round corners */
        gdi_fill(&d, &(rect_t){ b.l, b.t + 2, b.r, b.b - 2 }, fore);
        gdi_fill(&d, &(rect_t){ b.l + 1, b.t + 1, b.r - 1, b.b - 1 }, fore);
        gdi_fill(&d, &(rect_t){ b.l + 2, b.t + 2, b.r - 2, b.b - 2 }, in);
        if (kind == WM_COMMAND) gdi_text(&d, b.l + (BUTTON - gdi_text_width(&d, u"ok", 2)) / 2, b.t + (BUTTON - gdi_text_height(&d)) / 2, u"ok", 2, on);
        else for (int32_t i = 0; i < 8; i++) {
            gdi_fill(&d, &(rect_t){ b.l + 5 + i, b.t + 6 + i, b.l + 7 + i, b.t + 7 + i }, on);
            gdi_fill(&d, &(rect_t){ b.r - 7 - i, b.t + 6 + i, b.r - 5 - i, b.t + 7 + i }, on);
        }
    }
    while (w && w->owner && (!w->text || !*w->text || captioned(w))) w = w->owner;
    if (!w || !w->text) return;
    region_t g = { 0 };
    region_copy(&g, part);
    region_rect(&g, &(rect_t){ r.l, r.t, r.r - BUTTON - 8, r.b }, RGN_AND);
    d.clip = g;
    gdi_text(&d, r.l + 6, r.t + (LINE - gdi_text_height(&d)) / 2, w->text, ce_wide_length(w->text), fore);
    region_free(&g);
}
static void draw_now(void) {
    region_t g = { 0 };
    if (!shell_bar) return;
    caret_off();
    window_visible(shell_bar, true, &g);
    if (g.n) shell_draw(&g);
    region_free(&g);
    caret_on();
}
/* Another window is active, or it is somewhere else, or has another title */
void shell_again(void) {
    static bool busy;
    const window_t *w = top_one();
    if (!shell_bar || busy) return;
    busy = true;
    if (whole && !gwe_get(whole, OBJ_WINDOW)) whole = 0;
    bool below = w && w->rc.l == 0 && w->rc.t == LINE && w->rc.r == gdi_screen.w, seen = shell_bar->style & WS_VISIBLE;     /* it leaves room for the line */
    bool see = !whole || (w && w->h != whole && below) || (seen && w && w->h != whole);
    if (see != seen || below) ce_SetWindowPos(shell_bar->h, see && below ? w->h : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | (see == seen ? 0 : see ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    draw_now();
    busy = false;
}
bool shell_mouse(bool there, u32 vk, bool down, int32_t x, int32_t y) {
    if (!there && !held) return false;
    if (vk && vk != 1) return true;             /* VK_LBUTTON */
    rect_t r = button_rect();
    bool in = button() && rect_has(&r, x, y);
    if (!vk) { if (held && in != pressed) { pressed = in; draw_now(); } return true; }
    if (down) { held = pressed = in; if (in) draw_now(); return true; }
    if (!held) return true;
    held = pressed = false;
    draw_now();
    const window_t *w = top_one();
    if (!in || !w || w->style & WS_DISABLED) return true;
    if (button() == WM_COMMAND) gwe_post(w->h, WM_COMMAND, IDOK, 0); else gwe_post(w->h, WM_CLOSE, 0, 0);
    return true;
}
int32_t shell_top(void) { return wanted ? LINE : 0; }

void shell_start(void) {                        /* with the first window, or when AYGSHELL is loaded after it */
    if (!wanted || shell_bar) return;
    common_start();
    control_class(u"HHTaskBar", 0, ce_DefWindowProcW, 0);
    window_t *w = window_of(ce_CreateWindowExW(WS_EX_NOACTIVATE, P(u"HHTaskBar"), 0, (u32)WS_POPUP, 0, 0, gdi_screen.w, LINE, 0, 0, 0, 0));
    if (!w) return;
    w->thread = 0;
    shell_bar = w;
    ce_SetWindowPos(w->h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
void shell_end(void) { shell_bar = NULL; wanted = held = false; whole = 0; }
void shell_wanted(void) {
    if (wanted) return;
    wanted = true;
    if (desktop) shell_start();
}

/* ---- the bar of menus ---- */

enum { SHCMBF_EMPTYBAR = 1, SHCMBF_HIDDEN = 2, SHCMBF_HMENU = 0x10, RT_MENU = 4, RT_RCDATA = 10, NOMENU = 0xffff };
typedef struct { u32 size, parent, flags, menu, instance, bitmap, images, bar, back; } menubar_t;       /* a SHMENUBARINFO */
u32 ce_LoadMenuW(u32 module, u32 name);
u32 ce_GetSubMenu(u32 h, u32 at);
u32 ce_LoadStringW(u32 module, u32 id, u32 to, u32 cap);

u32 ce_SHFindMenuBar(u32 h) {
    window_t *root = window_of(h);
    if (root) root = window_root(root);
    for (window_t *w = root ? desktop->child : NULL; w; w = w->next) if (w->owner == root && is_bar(w)) return w->h;
    return 0;
}
static void add_button(u32 bar, u32 i, int32_t image, u32 id, u32 state, u32 style, const WCHAR *text, u32 sub) {
    tbbutton_t b = { image, (int32_t)id, (uint8_t)state, (uint8_t)style, 0, 0, text ? (int32_t)P(text) : -1 };
    if (gwe_send(bar, TB_ADDBUTTONSW, 1, P(&b)) && sub) gwe_send(bar, BAR_SETSUB, i, sub);
}
void ce_Sleep(u32 ms);
u32 ce_SHCreateMenuBar(u32 info) {
    static const WCHAR *const usual[8] = { u"New", u"Edit", u"Tools", u"View", u"File", u"Go", u"Favorites", u"Open" };             /* IDS_SHNEW.. */
    menubar_t *m = G(menubar_t, info);
    /* The bar is the shell's, which is another process: who asks for one waits for it, and threads with a lower
     * priority get their turn. Python CE counts on that. */
    ce_Sleep(5);
    if (!gwe_start() || !window_of(m->parent)) return 0;
    shell_wanted();
    common_start();
    u32 menu = 0, size = 0;
    const uint16_t *p = NULL;
    bool plain = m->flags & SHCMBF_HMENU, empty = m->flags & SHCMBF_EMPTYBAR || !m->menu;
    if (!empty && !plain && (p = resource_load(m->instance, m->menu, RT_RCDATA, &size)) && size >= 4) menu = p[0] ? ce_LoadMenuW(m->instance, p[0]) : 0;
    else if (!empty) menu = ce_LoadMenuW(m->instance, m->menu), p = NULL;
    if (!empty && !menu && !p) return 0;

    u32 h = ce_CreateWindowExW(WS_EX_NOACTIVATE, P(u"menu_worker"), 0, (u32)WS_POPUP | WS_CLIPSIBLINGS, 0, gdi_screen.h - BAR_HEIGHT, gdi_screen.w, BAR_HEIGHT, m->parent, 0, m->instance, 0);
    if (!h) return 0;
    gwe_send(h, TB_SETPARENT, m->parent, 0);
    gwe_send(h, BAR_SETMAIN, menu, 0);
    if (m->bitmap && m->images) gwe_send(h, TB_ADDBITMAP, m->images, P(&(u32[2]){ m->instance, m->bitmap }));
    if (p) for (u32 i = 0; i < p[1] && 4 + (i + 1) * 14 <= size; i++) {
        const uint16_t *b = p + 2 + i * 7;      /* image, command, state, style, string, 0, which menu */
        WCHAR text[64] = { 0 };
        u32 sub = b[6] != NOMENU && menu ? ce_GetSubMenu(menu, b[6]) : 0;
        if (b[4] && !ce_LoadStringW(m->instance, b[4], P(text), 64) && b[4] <= 8) { const WCHAR *s = usual[b[4] - 1]; memcpy(text, s, (ce_wide_length(s) + 1) * 2); }
        add_button(h, i, (int16_t)b[0], b[1], b[2] & 0xff, b[3] & 0xff, *text ? text : NULL, sub);
    } else for (u32 i = 0; i < menu_count(menu); i++) {
        menu_look_t l;
        if (!menu_look(menu, i, &l)) break;
        if (l.state & 0x800) add_button(h, i, 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, NULL, 0);
        else add_button(h, i, -2, l.id & 0xffff, l.state & 3 ? 0 : TBSTATE_ENABLED, TBSTYLE_AUTOSIZE | (l.sub ? TBSTYLE_DROPDOWN : 0), l.text, l.sub);
    }
    m = G(menubar_t, info);
    m->bar = h;
    if (!(m->flags & SHCMBF_HIDDEN)) ce_ShowWindow(h, 8);       /* SW_SHOWNA */
    return gwe_get(h, OBJ_WINDOW) != NULL;
}
u32 ce_SHMenuBar_GetMenu(u32 h, u32 id) { return gwe_send(h, id & 0xffff ? SHCMBM_GETSUBMENU : SHCMBM_GETMENU, 0, id & 0xffff); }
u32 ce_SHEnableSoftkey(u32 bar, u32 id, u32 by_place, u32 on) {
    tbbutton_t b;
    if (by_place) { if (!gwe_send(bar, TB_GETBUTTON, id, P(&b))) return 0x80004005; id = (u32)b.id; }
    return gwe_send(bar, TB_ENABLEBUTTON, id, on != 0) ? 0 : 0x80004005;
}
u32 ce_SHCommandBar_EnableCommand(u32 bar, u32 id, u32 on) { return gwe_send(bar, TB_ENABLEBUTTON, id, on != 0); }

/* ---- windows ---- */

/* Where a program's window is to be: under the line, above the bar of menus */
static rect_t room(bool menus) { return (rect_t){ 0, shell_top(), gdi_screen.w, gdi_screen.h - (menus ? BAR_HEIGHT : 0) }; }
u32 ce_SHInitDialog(u32 info) {
    enum { DONEBUTTON = 1, SIZEDLG = 2, FULL = 4, NOMENUBAR = 0x10, EMPTYMENU = 0x20 };
    const struct { u32 mask, h, flags; } *i = G(const void, info);
    window_t *w = window_of(i->h);
    u32 h = i->h, flags = i->flags;
    if (!w) return 0;
    if (!(i->mask & 1)) return 1;               /* SHIDIM_FLAGS */
    shell_wanted();
    if (flags & DONEBUTTON) w->ex |= (u32)WS_EX_CAPTIONOKBTN;
    if (flags & (SIZEDLG | FULL | NOMENUBAR) && w->parent == desktop) {
        rect_t r = room(!(flags & NOMENUBAR));
        int32_t high = w->client.b - w->client.t;
        w->style &= ~(u32)(WS_CAPTION | WS_THICKFRAME);
        w->ex &= ~(u32)(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE);
        if (!(flags & (FULL | NOMENUBAR)) && high < r.b - r.t) r.b = r.t + high;
        ce_SetWindowPos(h, 0, r.l, r.t, r.r - r.l, r.b - r.t, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    if (flags & EMPTYMENU && !ce_SHFindMenuBar(h)) ce_SHCreateMenuBar(P(&(menubar_t){ .size = sizeof(menubar_t), .parent = h, .flags = SHCMBF_EMPTYBAR }));
    shell_again();
    return 1;
}
u32 ce_SHDoneButton(u32 h, u32 how) {
    window_t *w = window_of(h);
    if (!w || (how != 1 && how != 2)) return 0;
    if (how == 1) w->ex |= (u32)WS_EX_CAPTIONOKBTN; else w->ex &= ~(u32)WS_EX_CAPTIONOKBTN;
    shell_again();
    return 1;
}
u32 ce_SHFullScreen(u32 h, u32 how) {
    window_t *w = window_of(h);
    if (!w) return 0;
    shell_wanted();
    if (how & 2) whole = window_root(w)->h;     /* SHFS_HIDETASKBAR; 1: SHFS_SHOWTASKBAR */
    else if (how & 1) whole = 0;
    if (how & 3 && shell_bar) {
        bool see = !whole;
        if (see != !!(shell_bar->style & WS_VISIBLE)) ce_SetWindowPos(shell_bar->h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | (see ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        shell_again();
    }
    return 1;
}
u32 ce_SHSetNavBarText(u32 h, u32 text) { return ce_SetWindowTextW(h, text); }
/* The keyboard on the screen: there is none, it is down. A SIPINFO */
u32 ce_SipGetInfo(u32 to) {
    struct { u32 size, flags; rect_t seen, sip; u32 n, data; } *i = G(void, to);
    int32_t w, h;
    if (!i || i->size < 40) { ce_last_error = 87; return 0; }
    plat_screen_size(&w, &h);
    i->flags = 2;                               /* SIPF_DOCKED, not SIPF_ON */
    i->seen = (rect_t){ 0, shell_top(), w, h };
    i->sip = (rect_t){ 0, h - BAR_HEIGHT - SIP, w, h - BAR_HEIGHT };
    return 1;
}
u32 ce_SipSetInfo(u32 from) { return from != 0; }
u32 ce_SipStatus(void) { return 1; }            /* SIP_STATUS_AVAILABLE */
u32 ce_SipShowIM(u32 how) { (void)how; return 1; }
u32 ce_SHSipInfo(u32 what, u32 n, u32 p, u32 flags) {
    (void)n; (void)flags;
    return (what & 0xffff) == 225 ? ce_SipGetInfo(p) : (what & 0xffff) == 224;        /* SPI_GETSIPINFO, SPI_SETSIPINFO */
}
u32 ce_SHSipPreference(u32 h, u32 how) { (void)h; (void)how; return 1; }
u32 ce_SHSipPreferenceI(u32 h, u32 how) { return ce_SHSipPreference(h, how); }
u32 ce_SHHandleWMActivate(u32 h, u32 wparam, u32 lparam, u32 info, u32 flags) { (void)h; (void)wparam; (void)lparam; (void)info; (void)flags; return 1; }
u32 ce_SHHandleWMSettingChange(u32 h, u32 wparam, u32 lparam, u32 info) { (void)h; (void)wparam; (void)lparam; (void)info; return 1; }
u32 ce_SHInitExtraControls(void) { if (gwe_start()) common_start(); return 1; }
u32 ce_SHCloseApps(u32 bytes) { (void)bytes; return 1; }
u32 ce_SHEnableEditMenu(u32 h, u32 on) { (void)h; (void)on; return 1; }
u32 ce_SHSetAppKeyWndAssoc(u32 key, u32 h) { (void)key; (void)h; return 1; }
u32 ce_SHGetAppKeyAssoc(u32 app) { (void)app; return 0; }       /* on none of the buttons */
void ce_SHIdleTimerReset(void) { }
u32 ce_SHMessageBox(u32 owner, u32 text, u32 title, u32 ask, u32 type) { (void)ask; u32 ce_MessageBoxW(u32 o, u32 t, u32 c, u32 k); return ce_MessageBoxW(owner, text, title, type); }
void ce_SHSendBackToFocusWindow(u32 message, u32 wparam, u32 lparam) {
    (void)message; (void)wparam;
    if (focus && !(lparam & 0x1000)) gwe_post(focus->h, WM_CHAR, VK_BACK, 1);    /* MOD_KEYUP */
}
/* Is the button held for a while, on one place? That is the right button of a pen */
u32 ce_SHRecognizeGesture(u32 info) {
    enum { RETURNCMD = 1, NOTIFYPARENT = 2, GN_CONTEXTMENU = 1000, HOLD = 700 };
    const struct { u32 size, h; point_t at; u32 flags; } i = *G(const __typeof__(i), info);
    u32 ce_PeekMessageW(u32 to, u32 h, u32 lo, u32 hi, u32 remove), start = plat_ticks();
    window_t *w = window_of(i.h);
    msg_t m;
    if (!w) return 0;
    const int32_t x = w->client.l + i.at.x, y = w->client.t + i.at.y;
    while (plat_ticks() - start < HOLD) {
        int32_t dx = gwe_mouse.x - x, dy = gwe_mouse.y - y;
        if (dx * dx > 16 || dy * dy > 16 || ce_PeekMessageW(P(&m), 0, WM_LBUTTONUP, WM_LBUTTONUP, 0)) return 0;
        ce_Sleep(20);
        if (!gwe_get(i.h, OBJ_WINDOW)) return 0;
    }
    if (i.flags & NOTIFYPARENT) {
        struct { nmhdr_t n; point_t at; u32 item; } n = { .at = { x, y } };
        control_tell(i.h, GN_CONTEXTMENU, &n.n);
    } else if (!(i.flags & RETURNCMD)) return 0;
    return GN_CONTEXTMENU;
}
u32 ce_SHTrackPopupMenu(u32 menu, u32 flags, int32_t x, int32_t y, u32 owner, u32 params) { u32 ce_TrackPopupMenuEx(u32 a, u32 b, int32_t c, int32_t d, u32 e, u32 f); return ce_TrackPopupMenuEx(menu, flags, x, y, owner, params); }
u32 ce_SHFillRectClr(u32 hdc, u32 rect, u32 color) { dc_t *d = gdi_dc(hdc); if (d) gdi_fill(d, G(const rect_t, rect), gdi_rgb(color)); return d != NULL; }
u32 ce_SHCreateSystemFont(void) { return ce_GetStockObject(13); }
u32 ce_SHLoadImageResource(u32 instance, u32 id) { return ce_LoadBitmapW(instance, id & 0xffff); }
u32 ce_SHLoadDIBitmap(u32 name) {               /* a .bmp */
    u32 h = ce_CreateFileW(name, 0x80000000, 1, 0, 3, 0, 0), n = 0, bitmap = 0;
    if (h == ~0u) return 0;
    u32 size = ce_GetFileSize(h, 0);
    uint8_t *p = size > 54 && size != ~0u ? plat_alloc(size + 2, 8) : NULL;
    /* the picture itself begins after 14 bytes, on a word's place */
    if (p && ce_ReadFile(h, P(p + 2), size, P(&n), 0) && n == size && p[2] == 'B' && p[3] == 'M') bitmap = gdi_bitmap_from_dib(p + 16, size - 14);
    if (p) plat_free(p);
    ce_CloseHandle(h);
    return bitmap;
}
u32 ce_SHLoadImageFile(u32 name) { return ce_SHLoadDIBitmap(name); }

/* ---- names of files ---- */

static u32 last_of(const WCHAR *s, bool dot) {  /* where the name begins, or its .xxx (the end if there is none) */
    u32 name = 0, point = ~0u, n = 0;
    for (; s[n]; n++) { if (s[n] == '\\' || s[n] == '/') { name = n + 1; point = ~0u; } else if (s[n] == '.') point = n; }
    return !dot ? name : point == ~0u ? n : point;
}
u32 ce_PathFindExtension(u32 s) { return s ? P(G(const WCHAR, s) + last_of(G(const WCHAR, s), true)) : 0; }
u32 ce_PathFindFileName(u32 s) { return s ? P(G(const WCHAR, s) + last_of(G(const WCHAR, s), false)) : 0; }
u32 ce_PathIsRelative(u32 s) { WCHAR c = *G(const WCHAR, s); return c != '\\' && c != '/'; }
u32 ce_PathAddBackslash(u32 s) {
    WCHAR *p = G(WCHAR, s);
    u32 n = ce_wide_length(p);
    if (n > 258) return 0;
    if (n && p[n - 1] != '\\') { p[n++] = '\\'; p[n] = 0; }
    return P(p + n);
}
u32 ce_PathRemoveBackslash(u32 s) {
    WCHAR *p = G(WCHAR, s);
    u32 n = ce_wide_length(p);
    if (n > 1 && p[n - 1] == '\\') p[--n] = 0;
    return P(p + (n ? n - 1 : 0));
}
void ce_PathRemoveBlanks(u32 s) {
    WCHAR *p = G(WCHAR, s);
    u32 n = ce_wide_length(p), a = 0;
    while (n && p[n - 1] == ' ') n--;
    while (a < n && p[a] == ' ') a++;
    memmove(p, p + a, (n - a) * sizeof *p);
    p[n - a] = 0;
}
u32 ce_PathCombine(u32 to, u32 dir, u32 name) {
    const WCHAR *d = dir ? G(const WCHAR, dir) : u"", *f = name ? G(const WCHAR, name) : u"";
    WCHAR out[260];
    u32 n = 0;
    if (*f != '\\') for (; d[n] && n < 258; n++) out[n] = d[n];
    if (n && out[n - 1] != '\\' && *f) out[n++] = '\\';
    for (; *f && n < 259; f++) out[n++] = *f;
    out[n] = 0;
    memcpy(G(WCHAR, to), out, (n + 1) * sizeof *out);
    return to;
}
u32 ce_StrStrI(u32 in, u32 what) {
    const WCHAR *s = G(const WCHAR, in), *w = G(const WCHAR, what);
    u32 n = ce_wide_length(w);
    for (; n && *s; s++) {
        u32 i = 0;
        while (i < n && ce_CharUpperW(s[i]) == ce_CharUpperW(w[i])) i++;
        if (i == n) return P(s);
    }
    return 0;
}
