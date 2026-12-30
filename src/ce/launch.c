/*
 * pico-pxa: to start another program: CreateProcess, ShellExecuteEx.
 * SPDX-License-Identifier: MIT
 *
 * There is room for one program at a time. So one that starts another gets a WM_CLOSE, as CE does it
 * when memory runs short; the other one runs, and then the first is started again as it was. A program
 * that ends by itself after it has started another does not come back: that was all it is for.
 */
#include <string.h>

#include "common.h"
#include "ff.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

typedef uint32_t u32;
enum { MAX_PATH = CE_ARGS, DEEP = 4, MB_ICONEXCLAMATION = 0x30 };
enum { ERROR_FILE_NOT_FOUND = 2, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_BAD_EXE_FORMAT = 193, ERROR_FILENAME_EXCED_RANGE = 206, ERROR_NO_ASSOCIATION = 1155 };
static struct { ce_start_t now, next, back[DEEP]; u32 n; bool wanted, asked, closes; } L CE_COLD_BSS;   /* asked: to close; closes: it has taken the message */
static u32 fail(u32 error) { ce_last_error = error; return 0; }
u32 ce_CreateEventW(u32 security, u32 manual, u32 set, u32 name);
u32 ce_MessageBoxW(u32 owner, u32 text, u32 title, u32 type);
u32 ce_SHGetShortcutTarget(u32 name, u32 to, int32_t cap);

/* ---- one after the other ---- */

static void put(WCHAR *to, const WCHAR *s, u32 cap) { u32 n = s ? ce_wide_length(s) : 0; if (n >= cap) n = cap - 1; memcpy(to, s, n * 2); to[n] = 0; }
const WCHAR *ce_starts(const WCHAR *path, const WCHAR *args) {
    ce_start_t s;                               /* they may be in `next` */
    put(s.path, path, MAX_PATH);
    put(s.args, args, CE_ARGS);
    L.now = s;
    L.wanted = L.asked = L.closes = false;
    return L.now.args;
}
const ce_start_t *ce_next(void) {
    if (L.wanted) {
        if (L.closes && L.n < DEEP) L.back[L.n++] = L.now;
        L.wanted = false;
        return &L.next;
    }
    return L.n ? &L.back[--L.n] : NULL;
}
void launch_closes(void) { if (L.asked) L.closes = true; }

/* ---- which file ---- */

static bool arm(const char *path) {             /* a program for this processor */
    uint8_t h[64];
    UINT got = 0;
    u32 pe = 0;
    FIL *f = plat_alloc(sizeof *f, 8);
    bool ok = f && f_open(f, path, FA_READ) == FR_OK;
    if (ok) {
        ok = f_read(f, h, 64, &got) == FR_OK && got == 64 && h[0] == 'M' && h[1] == 'Z';
        memcpy(&pe, h + 60, 4);
        ok = ok && f_lseek(f, pe) == FR_OK && f_read(f, h, 24, &got) == FR_OK && got == 24 && !memcmp(h, "PE\0", 4) && (h[4] == 0xc0 || h[4] == 0xc2) && h[5] == 1 && !(h[23] & 0x20);
        f_close(f);
    }
    if (f) plat_free(f);
    return ok;
}
static bool exists(const WCHAR *name, WCHAR *where, char *at) {         /* .exe may be left out */
    WCHAR full[MAX_PATH];
    u32 n = ce_wide_length(name);
    if (ce_find_file(name, where, at)) return true;
    if (!n || n + 4 >= MAX_PATH) return false;
    memcpy(full, name, n * 2);
    memcpy(full + n, u".exe", 10);
    return ce_find_file(full, where, at);
}
/* The first word of a line, or what is in quotes; the rest of the line */
static const WCHAR *word(const WCHAR *s, WCHAR *to) {
    u32 n = 0;
    while (*s == ' ') s++;
    const WCHAR end = *s == '"' ? '"' : ' ';
    s += end == '"';
    for (; *s && *s != end; s++) if (n < MAX_PATH - 1) to[n++] = *s;
    to[n] = 0;
    s += end == '"' && *s;
    while (*s == ' ') s++;
    return s;
}

/* ---- the functions ---- */

bool ce_is_cab(const WCHAR *name) { const WCHAR *ext = shell_last(name, '.'); return ext && !ce_wide_compare(ext, u".cab", ~0u); }
static u32 start(const WCHAR *name, const WCHAR *args) {
    const WCHAR *last = shell_last(name, '\\');
    last = last ? last + 1 : name;
    if (!ce_wide_compare(last, u"wceload.exe", ~0u) || !ce_wide_compare(last, u"wceload", ~0u)) {           /* the system's own, which we are: /options, the CAB */
        WCHAR cab[MAX_PATH];
        do args = word(args ? args : u"", cab); while (cab[0] == '/');
        return ce_is_cab(cab) ? start(cab, NULL) : fail(ERROR_FILE_NOT_FOUND);
    }
    WCHAR where[MAX_PATH];
    char at[CE_PATH_BYTES], s[96];
    if (!exists(name, where, at)) {
        ce_to_utf8(s, sizeof s, name);
        plat_debug("[ce] there is no ");
        plat_debug(s);
        plat_debug(" to start\n");
        return fail(ERROR_FILE_NOT_FOUND);
    }
    if (!ce_is_cab(where) && !arm(at)) return fail(ERROR_BAD_EXE_FORMAT);
    if (args && ce_wide_length(args) >= CE_ARGS) return fail(ERROR_FILENAME_EXCED_RANGE);
    if (L.wanted && !L.closes) return fail(ERROR_NOT_ENOUGH_MEMORY);        /* one is enough; but it may have been asked to close, and has not */
    put(L.next.path, where, MAX_PATH);
    put(L.next.args, args, CE_ARGS);
    L.wanted = true;
    L.closes = false;
    window_t *w = active ? window_root(active) : NULL;
    for (window_t *c = !w && desktop ? desktop->child : NULL; c && !w; c = c->next) if (c->style & WS_VISIBLE && c->thread) w = c;
    while (w && w->owner) w = w->owner;
    if (w) L.asked = gwe_post(w->h, WM_CLOSE, LAUNCH_CLOSE, 0);
    return 1;
}
u32 ce_CreateProcessW(u32 name, u32 args, u32 security, u32 thread, u32 inherit, u32 flags, u32 environment, u32 folder, u32 how, u32 to) {
    WCHAR first[MAX_PATH];
    const WCHAR *file = G(const WCHAR, name), *rest = G(const WCHAR, args);
    (void)security; (void)thread; (void)inherit; (void)flags; (void)environment; (void)folder; (void)how;
    if (!name) { if (!args) return fail(87); rest = word(rest, first); file = first; }
    if (!start(file, args ? rest : NULL)) return 0;
    if (to) {                                   /* a PROCESS_INFORMATION; who waits for its end does not wait: it comes after this one */
        G(u32, to)[0] = ce_CreateEventW(0, 1, 1, 0);
        G(u32, to)[1] = ce_CreateEventW(0, 1, 1, 0);
        G(u32, to)[2] = G(u32, to)[3] = 0x101;
    }
    return 1;
}

static u32 open_file(const WCHAR *file, const WCHAR *args) {
    WCHAR line[2 * MAX_PATH], where[MAX_PATH], class[128];
    char at[CE_PATH_BYTES];
    const WCHAR *ext = shell_last(file, '.');
    if (ext && !ce_wide_compare(ext, u".lnk", ~0u)) {
        if (!ce_SHGetShortcutTarget(P(file), P(line), MAX_PATH)) return fail(ERROR_FILE_NOT_FOUND);
        if (ce_file_at(line, at)) { put(where, line, MAX_PATH); return open_file(where, args); }
        const WCHAR *rest = word(line, where);
        ext = shell_last(where, '.');
        return ext && !ce_wide_compare(ext, u".lnk", ~0u) ? fail(ERROR_FILE_NOT_FOUND) : open_file(where, *rest ? rest : args);
    }
    if (!ext || !ce_wide_compare(ext, u".exe", ~0u) || ce_is_cab(file)) return start(file, args);
    if (!ce_file_at(file, at)) return fail(ERROR_FILE_NOT_FOUND);
    if (!shell_class(ext, u"", class, 128) || !shell_class(class, u"\\Shell\\Open\\Command", line, MAX_PATH)) return fail(ERROR_NO_ASSOCIATION);
    const WCHAR *s = word(line, where);         /* "\a folder\a.exe" "%1" */
    WCHAR out[2 * MAX_PATH];
    u32 n = 0, k = ce_wide_length(file);
    bool in = false, quotes = false, spaces = false;
    for (u32 i = 0; i < k; i++) spaces |= file[i] == ' ';
    if (!*s) s = u"%1";
    for (; *s && n + k + 3 < 2 * MAX_PATH; s++) {
        if (*s == '"') quotes = !quotes;
        if (*s != '%' || s[1] != '1') { out[n++] = *s; continue; }
        s++;
        in = spaces && !quotes;
        if (in) out[n++] = '"';
        memcpy(out + n, file, k * 2);
        n += k;
        if (in) out[n++] = '"';
    }
    out[n] = 0;
    return start(where, out);
}
bool ce_shortcut(const WCHAR *name, ce_start_t *to) {
    WCHAR line[MAX_PATH];
    char at[CE_PATH_BYTES];
    ce_nobody_init();
    if (!ce_SHGetShortcutTarget(P(name), P(line), MAX_PATH)) return false;
    to->args[0] = 0;
    if (ce_file_at(line, at)) put(to->path, line, MAX_PATH); else put(to->args, word(line, to->path), CE_ARGS);
    return ce_file_at(to->path, at);
}
u32 ce_ShellExecuteEx(u32 info) {
    enum { NOCLOSEPROCESS = 0x40, NO_UI = 0x400, SE_ERR_NOASSOC = 31 };
    struct { u32 size, mask, owner, verb, file, args, folder, show, instance, list, class, key, hot, icon, process; } *i = G(void, info);
    if (i->mask & NOCLOSEPROCESS) i->process = 0;
    if (i->file && open_file(G(const WCHAR, i->file), G(const WCHAR, i->args))) {
        i->instance = 0x101;                    /* more than 32: well */
        if (i->mask & NOCLOSEPROCESS) i->process = ce_CreateEventW(0, 1, 1, 0);
        return 1;
    }
    const u32 error = ce_last_error;
    i->instance = error == ERROR_NO_ASSOCIATION ? SE_ERR_NOASSOC : error;
    if (!(i->mask & NO_UI) && i->file && gwe_start()) ce_MessageBoxW(window_of(i->owner) ? i->owner : 0, P(error == ERROR_NO_ASSOCIATION ? u"There is no program for this kind of file." :
        error == ERROR_BAD_EXE_FORMAT ? u"This is no program for Windows CE on an ARM processor." : error == ERROR_FILE_NOT_FOUND ? u"This file is not there." : u"This cannot be started now."), i->file, MB_ICONEXCLAMATION);
    return fail(error);
}
