/*
 * pico-pxa: the dialogs that ask for a file's name, GetOpenFileName and GetSaveFileName: a folder's
 * path, what is in it as a list view, the name, the kinds of files. A folder is opened by a double
 * click or Enter, Up goes out of it. Not there: more than one file, the program's own hook.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "api.h"
#include "common.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

typedef uint32_t u32;

enum { OFN_OVERWRITEPROMPT = 2, OFN_NOCHANGEDIR = 8, OFN_PATHMUSTEXIST = 0x800, OFN_FILEMUSTEXIST = 0x1000, OFN_CREATEPROMPT = 0x2000, OFN_PROJECT = 0x400000 };
enum { IDOK = 1, IDCANCEL, IDYES = 6, ID_PATH = 0x440, ID_UP, ID_LIST, ID_NAME, ID_KIND, MAX = 260, FOLDER = 0x10, HIDDEN = 2, SMALLEST = 0x2000 };
enum { LVM_DELETEALLITEMS = 0x1009, LVM_GETNEXTITEM = 0x100c, LVM_GETITEM = 0x104b, LVM_INSERTITEM = 0x104d, LVM_SETITEMSTATE = 0x102b, LVM_SETIMAGELIST = 0x1003, LVN_ITEMCHANGED = -101, LVN_ITEMACTIVATE = -114 };
enum { CB_ADDSTRING = 0x143, CB_GETCURSEL = 0x147, CB_SETCURSEL = 0x14e, CBN_SELCHANGE = 1 };
typedef struct {                                /* an OPENFILENAME */
    u32 size, owner, instance, filter, own_filter, own_max, index, file, max, name, max_name, folder, title, flags;
    uint16_t name_at, ext_at;
    u32 ext, data, hook, template;
} ofn_t;
typedef struct { u32 mask; int32_t item, sub; u32 state, state_mask, text; int32_t cap, image; u32 param; } lvitem_t;           /* the begin of a LVITEM */
typedef struct { u32 attributes, times[6], high, low, object; WCHAR name[MAX]; } found_t;                       /* CE's WIN32_FIND_DATA */
typedef struct { ofn_t *q; bool save; u32 images; WCHAR folder[MAX], path[MAX], kind[MAX]; } ask_t;             /* folder: with \ at its end; kind: the patterns, with ; between */

u32 ce_FindFirstFileW(u32 name, u32 to);
u32 ce_FindNextFileW(u32 h, u32 to);
u32 ce_FindClose(u32 h);
u32 ce_GetFileAttributesW(u32 name);
u32 ce_GetModuleFileNameW(u32 module, u32 to, u32 cap);
u32 ce_MessageBoxW(u32 owner, u32 text, u32 title, u32 type);
u32 ce_SetDlgItemTextW(u32 h, u32 id, u32 text);
u32 ce_GetDlgItemTextW(u32 h, u32 id, u32 to, u32 cap);
static WCHAR last[MAX] CE_COLD_BSS;                         /* the folder that was looked at */

static ask_t *state(u32 h) { window_t *w = gwe_get(h, OBJ_WINDOW); return w ? (ask_t *)(uintptr_t)w->extra[2] : NULL; }         /* DWL_USER */
static u32 item(u32 h, u32 id) { return ce_GetDlgItem(h, id); }
static u32 cut(const WCHAR *s) { u32 n = ce_wide_length(s); while (n && s[n - 1] != '\\' && s[n - 1] != '/') n--; return n; }  /* where the name begins */
static bool put(WCHAR *to, const WCHAR *a, const WCHAR *b) {    /* one after the other */
    u32 n = ce_wide_length(a), k = ce_wide_length(b);
    if (n + k >= MAX) return false;
    memmove(to, a, n * 2);
    memmove(to + n, b, (k + 1) * 2);
    return true;
}
static bool is_folder(const WCHAR *s) {
    WCHAR t[MAX];
    u32 n = ce_wide_length(s);
    while (n > 1 && (s[n - 1] == '\\' || s[n - 1] == '/')) n--;
    if (n == 1 && (*s == '\\' || *s == '/')) return true;
    if (!n || n >= MAX) return false;
    memcpy(t, s, n * 2);
    t[n] = 0;
    u32 a = ce_GetFileAttributesW(P(t));
    return a != ~0u && a & FOLDER;
}
static bool wanted(const WCHAR *kind, const WCHAR *name) {
    WCHAR one[MAX];
    if (!*kind) return true;
    while (*kind) {
        u32 n = 0;
        while (kind[n] && kind[n] != ';') n++;
        memcpy(one, kind, n * 2);
        one[n] = 0;
        if (!ce_wide_compare(one, u"*.*", 4)) one[1] = 0;
        if (ce_name_fits(one, name)) return true;
        kind += n;
        while (*kind == ';' || *kind == ' ') kind++;
    }
    return false;
}
static void take_kind(ask_t *a, u32 index) {    /* pairs: what it is called, the patterns; an empty one is the end */
    const WCHAR *s = a->q->filter ? G(const WCHAR, a->q->filter) : u"\0";
    a->kind[0] = 0;
    for (u32 i = 0; *s; i++) {
        s += ce_wide_length(s) + 1;
        if (i == index) { if (ce_wide_length(s) < MAX) memcpy(a->kind, s, (ce_wide_length(s) + 1) * 2); return; }
        s += ce_wide_length(s) + 1;
    }
}
static int32_t place(u32 list, int32_t low, int32_t high, const WCHAR *name) {          /* in the order of the names */
    WCHAR other[MAX];
    while (low < high) {
        lvitem_t t = { .mask = 1, .item = (low + high) / 2, .text = P(other), .cap = MAX };
        gwe_send(list, LVM_GETITEM, 0, P(&t));
        if (ce_wide_compare(name, other, ~0u) < 0) high = t.item; else low = t.item + 1;
    }
    return low;
}
static void show(u32 h) {                       /* what is in the folder: folders first, each by its name */
    ask_t *a = state(h);
    const u32 list = item(h, ID_LIST);
    WCHAR all[MAX];
    ce_SetDlgItemTextW(h, ID_PATH, P(a->folder));
    ce_EnableWindow(item(h, ID_UP), a->folder[1] != 0);
    gwe_send(list, WM_SETREDRAW, 0, 0);
    gwe_send(list, LVM_DELETEALLITEMS, 0, 0);
    found_t *f = plat_alloc(sizeof *f, 8);
    int32_t n = 0, first = 0;
    if (f && put(all, a->folder, u"*")) for (int32_t folders = 1; folders >= 0; folders--, first = n) {
        u32 find = ce_FindFirstFileW(P(all), P(f));
        if (find == ~0u) break;
        do {
            const bool folder = f->attributes & FOLDER;
            if (folder != folders || f->attributes & HIDDEN || (!folder && !wanted(a->kind, f->name))) continue;
            lvitem_t t = { .mask = 7, .item = place(list, first, n, f->name), .text = P(f->name), .image = folder ? 7 : 6, .param = folder };     /* STD_FILEOPEN, STD_FILENEW */
            if (gwe_send(list, LVM_INSERTITEM, 0, P(&t)) != ~0u) n++;
        } while (ce_FindNextFileW(find, P(f)));
        ce_FindClose(find);
    }
    if (f) plat_free(f);
    gwe_send(list, WM_SETREDRAW, 1, 0);
}
static bool enter(u32 h, const WCHAR *folder) {
    ask_t *a = state(h);
    WCHAR to[MAX];
    if (!is_folder(folder)) return false;
    u32 n = ce_wide_length(folder);
    if (!put(to, folder, n && folder[n - 1] == '\\' ? u"" : u"\\")) return false;
    memcpy(a->folder, to, sizeof to);
    show(h);
    ce_SetDlgItemTextW(h, ID_NAME, P(u""));
    return true;
}
static void up(u32 h) {
    WCHAR to[MAX];
    memcpy(to, state(h)->folder, sizeof to);
    to[ce_wide_length(to) - 1] = 0;
    to[cut(to)] = 0;
    if (*to) enter(h, to);
}
static bool chosen(u32 h, WCHAR *name, bool *folder) {          /* in the list */
    const u32 list = item(h, ID_LIST);
    lvitem_t t = { .mask = 5, .text = P(name), .cap = MAX };
    t.item = (int32_t)gwe_send(list, LVM_GETNEXTITEM, ~0u, 2);  /* LVNI_SELECTED */
    if (t.item < 0 || !gwe_send(list, LVM_GETITEM, 0, P(&t))) return false;
    *folder = t.param;
    return true;
}
static u32 ask(u32 h, const WCHAR *name, const WCHAR *what, u32 type) {
    WCHAR s[MAX + 40];
    u32 n = ce_wide_length(name), k = ce_wide_length(what);
    memcpy(s, name, n * 2);
    memcpy(s + n, what, (k + 1) * 2);
    ask_t *a = state(h);
    return ce_MessageBoxW(h, P(s), a->q->title ? a->q->title : P(a->save ? u"Save As" : u"Open"), type);
}
static void accept(u32 h) {
    ask_t *a = state(h);
    ofn_t *q = a->q;
    WCHAR name[MAX], *path = a->path;
    ce_GetDlgItemTextW(h, ID_NAME, P(name), MAX);
    u32 n = ce_wide_length(name);
    while (n && name[n - 1] == ' ') name[--n] = 0;
    if (!n) { bool folder; if (chosen(h, name, &folder) && folder && put(path, a->folder, name)) enter(h, path); return; }
    if (!ce_wide_compare(name, u"..", 3)) { up(h); return; }
    for (u32 i = 0; i < n; i++) if (name[i] == '*' || name[i] == '?') { memcpy(a->kind, name, (n + 1) * 2); show(h); return; }             /* a pattern of the user's own */
    if (!put(path, name[0] == '\\' || name[0] == '/' ? u"" : a->folder, name)) return;
    if (enter(h, path)) return;
    u32 there = ce_GetFileAttributesW(P(path));
    bool dot = false;
    for (u32 i = cut(path); path[i]; i++) dot |= path[i] == '.';
    if (there == ~0u && !dot) {                 /* the program's extension, or that of the kind */
        WCHAR ext[16] = u".";
        const WCHAR *e = q->ext ? G(const WCHAR, q->ext) : a->kind[0] == '*' && a->kind[1] == '.' ? a->kind + 2 : u"";
        u32 k = 0;
        while (k < 14 && e[k] && e[k] != ';' && e[k] != '*' && e[k] != '?') { ext[k + 1] = e[k]; k++; }
        ext[k + 1] = 0;
        if (k && (a->save || q->ext) && put(path, path, ext)) there = ce_GetFileAttributesW(P(path));
    }
    if (there == ~0u && !a->save && q->flags & OFN_FILEMUSTEXIST) { ask(h, name, u"\nThere is no such file.", 0x30); return; }
    if (there == ~0u && !a->save && q->flags & OFN_CREATEPROMPT && ask(h, name, u"\nIt is not there. Make it?", 0x24) != IDYES) return;
    if (there != ~0u && a->save && q->flags & OFN_OVERWRITEPROMPT && ask(h, name, u"\nIt is there already. Replace it?", 0x134) != IDYES) return;
    WCHAR folder[MAX];
    memcpy(folder, path, sizeof folder);
    folder[cut(folder)] = 0;
    if (!is_folder(folder)) { ask(h, folder, u"\nThere is no such folder.", 0x30); return; }
    if (state(h)) ce_EndDialog(h, IDOK);
}
static void arrange(u32 h) {
    const rect_t r = control_rect(window_of(h));
    const int32_t line = 20, y = r.b - 2 * (line + 3);
    static const struct { uint16_t id; int8_t row; } what[] = { { ID_PATH, 0 }, { ID_UP, 0 }, { ID_LIST, 1 }, { 0x450, 2 }, { ID_NAME, 2 }, { IDOK, 2 }, { 0x451, 3 }, { ID_KIND, 3 }, { IDCANCEL, 3 } };
    for (u32 i = 0; i < sizeof what / sizeof *what; i++) {
        const u32 e = item(h, what[i].id), side = i == 1 || i == 5 || i == 8, label = i == 3 || i == 6;
        const int32_t t = what[i].row == 0 ? 3 : what[i].row == 1 ? line + 6 : y + (what[i].row - 2) * (line + 3), button = 52;
        rect_t p = { i == 0 || i == 2 || label ? 4 : 40, t, r.r - button - 8, t + line };
        if (label) { p.r = 38; p.t += 4; } else if (side) p = (rect_t){ r.r - button - 4, t, r.r - 4, t + line }; else if (i == 2) p = (rect_t){ 4, t, r.r - 4, y - 4 }; else if (i == 0) p.t += 4;
        ce_SetWindowPos(e, 0, p.l, p.t, p.r - p.l, i == 7 ? 120 : p.b - p.t, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
static u32 file_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    ask_t *a = state(h);
    if (!a) return 0;
    switch (message) {
    case WM_INITDIALOG: ce_SetFocus(item(h, ID_NAME)); gwe_send(item(h, ID_NAME), EM_SETSEL, 0, ~0u); return 0;
    case WM_SIZE: arrange(h); return 1;
    case WM_COMMAND:
        if (wparam == IDCANCEL) ce_EndDialog(h, 0);
        else if (wparam == IDOK) {
            WCHAR name[MAX];
            bool folder;
            if (focus && focus->h == item(h, ID_LIST) && chosen(h, name, &folder) && folder) { if (put(a->path, a->folder, name)) enter(h, a->path); } else accept(h);
        } else if (wparam == ID_UP) up(h);
        else if (wparam == (ID_KIND | CBN_SELCHANGE << 16)) { take_kind(a, gwe_send(lparam, CB_GETCURSEL, 0, 0)); show(h); }
        return 1;
    case WM_NOTIFY: {
        const nmhdr_t *n = G(const nmhdr_t, lparam);
        WCHAR name[MAX];
        bool folder;
        if (n->id != ID_LIST || (n->code != LVN_ITEMCHANGED && n->code != LVN_ITEMACTIVATE) || !chosen(h, name, &folder)) return 0;
        if (n->code == LVN_ITEMCHANGED) { if (!folder) ce_SetDlgItemTextW(h, ID_NAME, P(name)); }
        else if (!folder) accept(h);
        else if (put(a->path, a->folder, name)) enter(h, a->path);
        return 0;
    }
    default: return 0;
    }
}
static u32 file_dialog(u32 from, bool save) {
    ofn_t *q = G(ofn_t, from);
    if (!q || q->size < 76 || !gwe_start()) { ce_last_error = 87; return 0; }
    common_start();
    ask_t *a = plat_alloc(sizeof *a, 8);
    if (!a) return 0;
    memset(a, 0, sizeof *a);
    a->q = q;
    a->save = save;
    /* The folder: the program's word, that of the name it gives, the last one, the program's own */
    const WCHAR *file = q->file ? G(const WCHAR, q->file) : u"";
    const u32 at = ce_wide_length(file) < MAX ? cut(file) : 0;
    if (at) { memcpy(a->folder, file, at * 2); if (!is_folder(a->folder)) a->folder[0] = 0; }
    if (!a->folder[0] && q->folder && is_folder(G(const WCHAR, q->folder)) && !put(a->folder, G(const WCHAR, q->folder), u"")) a->folder[0] = 0;
    if (!a->folder[0] && last[0] && is_folder(last)) memcpy(a->folder, last, sizeof last);
    if (!a->folder[0]) { ce_GetModuleFileNameW(0, P(a->folder), MAX); a->folder[cut(a->folder)] = 0; }
    if (!a->folder[0]) a->folder[0] = '\\';
    if (a->folder[ce_wide_length(a->folder) - 1] != '\\') put(a->folder, a->folder, u"\\");

    const int32_t top = shell_top(), w = gdi_screen_rect.r, high = gdi_screen_rect.b;
    rect_t r = top ? (rect_t){ 0, top, w, high } : (rect_t){ 6, 10, w - 6, high - 10 };
    const u32 title = q->title ? q->title : P(save ? u"Save As" : u"Open");
    const u32 h = dialog_new(gwe_get(q->owner, OBJ_WINDOW) ? q->owner : 0, 0, title, (u32)WS_POPUP | (top ? 0 : (u32)(WS_CAPTION | WS_SYSMENU)), top ? 0 : WS_EX_DLGMODALFRAME, &r, P(file_proc), true);
    if (!h) { plat_free(a); return 0; }
    window_of(h)->extra[2] = P(a);
    a->images = ce_ImageList_LoadImage(~0u, 0, 16, 1, 0xc0c0c0, 0, 0);          /* HINST_COMMCTRL, IDB_STD_SMALL_COLOR */
    const rect_t none = { 0, 0, 10, 10 };
    dialog_add(h, P(u"STATIC"), 0, WS_VISIBLE | 0x8000, &none, ID_PATH);        /* SS_PATHELLIPSIS */
    dialog_add(h, P(u"BUTTON"), P(u"&Up"), WS_VISIBLE | WS_TABSTOP, &none, ID_UP);
    dialog_add(h, P(u"SysListView32"), 0, WS_VISIBLE | WS_TABSTOP | WS_BORDER | 3 | 4 | 8, &none, ID_LIST);     /* LVS_LIST, SINGLESEL, SHOWSELALWAYS */
    dialog_add(h, P(u"STATIC"), P(u"&Name:"), WS_VISIBLE, &none, 0x450);
    dialog_add(h, P(u"EDIT"), P(file + at), WS_VISIBLE | WS_TABSTOP | WS_BORDER | 0x80, &none, ID_NAME);        /* ES_AUTOHSCROLL */
    dialog_add(h, P(u"BUTTON"), P(u"OK"), WS_VISIBLE | WS_TABSTOP | 1, &none, IDOK);
    dialog_add(h, P(u"STATIC"), P(u"&Type:"), WS_VISIBLE, &none, 0x451);
    dialog_add(h, P(u"COMBOBOX"), 0, WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | 3, &none, ID_KIND);                 /* CBS_DROPDOWNLIST */
    dialog_add(h, P(u"BUTTON"), P(u"Cancel"), WS_VISIBLE | WS_TABSTOP, &none, IDCANCEL);
    gwe_send(item(h, ID_LIST), LVM_SETIMAGELIST, 1, a->images);
    const WCHAR *f = q->filter ? G(const WCHAR, q->filter) : u"\0";
    u32 kinds = 0;
    for (; *f; kinds++) { gwe_send(item(h, ID_KIND), CB_ADDSTRING, 0, P(f)); f += ce_wide_length(f) + 1; f += ce_wide_length(f) + 1; }
    const u32 kind = q->index && q->index <= kinds ? q->index - 1 : 0;
    if (kinds) gwe_send(item(h, ID_KIND), CB_SETCURSEL, kind, 0); else ce_EnableWindow(item(h, ID_KIND), 0);
    take_kind(a, kind);
    arrange(h);
    show(h);
    u32 ok = dialog_start(h, 0, true) == IDOK;
    if (ok) {
        const u32 n = ce_wide_length(a->path), name = cut(a->path);
        if (q->file && n < q->max) {
            memcpy(G(WCHAR, q->file), a->path, (n + 1) * 2);
            q->name_at = (uint16_t)name;
            q->ext_at = 0;
            for (u32 i = name; i < n; i++) if (a->path[i] == '.') q->ext_at = (uint16_t)(i + 1);
        } else ok = 0;
        if (ok && q->name && q->max_name > n - name) memcpy(G(WCHAR, q->name), a->path + name, (n - name + 1) * 2);
        memcpy(last, a->path, name * 2);
        last[name] = 0;
    }
    if (a->images) ce_ImageList_Destroy(a->images);
    plat_free(a);
    return ok;
}
u32 ce_GetOpenFileNameW(u32 from) { return file_dialog(from, false); }
u32 ce_GetSaveFileNameW(u32 from) { return file_dialog(from, true); }
