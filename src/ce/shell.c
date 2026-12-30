/*
 * pico-pxa: what the shell knows about files: the system's two lists of icons, SHGetFileInfo, icons out of
 * EXE files and DLLs, shortcuts. The icon of a kind of file is what HKEY_CLASSES_ROOT says of it.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "ff.h"

typedef uint32_t u32;
enum { ERROR_FILE_NOT_FOUND = 2, ERROR_ALREADY_EXISTS = 183, ERROR_INSUFFICIENT_BUFFER = 122, DIRECTORY = 0x10, HKCR = (int)0x80000000 };
enum { MAX_PATH = 260 };
enum { DOCUMENT, FOLDER, PROGRAM, VOLUME, OWN };        /* the pictures of icons.c, in this order, are first in both lists */
static u32 fail(u32 error) { ce_last_error = error; return 0; }
u32 ce_GetFileAttributesW(u32 name);
u32 ce_RegOpenKeyExW(u32 h, u32 name, u32 options, u32 access, u32 to);
u32 ce_RegQueryValueExW(u32 h, u32 name, u32 reserved, u32 type, u32 to, u32 bytes);
u32 ce_RegCloseKey(u32 h);

static u32 lists[2];                            /* 32x32, 16x16; the same icons in both */
static struct { u32 n, room; struct { u32 hash, index; } *at; } found;          /* which file's icon is where */
void shell_icons_end(void) { lists[0] = lists[1] = 0; memset(&found, 0, sizeof found); }

/* ---- the lists ---- */

static bool lists_start(void) {
    if (lists[1]) return true;
    u32 hdc = ce_GetDC(0), from = icons_bitmap(SHELL_ICONS, OWN), a = ce_CreateCompatibleDC(0), b = ce_CreateCompatibleDC(0);
    if (from) ce_SelectObject(a, from);
    for (int32_t i = 0, k = 2; i < 2 && from; i++, k--) {
        u32 to = ce_CreateCompatibleBitmap(hdc, 16 * OWN * k, 16 * k), was = ce_SelectObject(b, to);
        gdi_fill(gdi_dc(b), &(rect_t){ 0, 0, 16 * OWN * k, 16 * k }, 0xc0c0c0);
        ce_StretchBlt(b, 0, 0, 16 * OWN * k, 15 * k, a, 0, 0, 16 * OWN, 15, 0xcc0020);
        ce_SelectObject(b, was);
        if ((lists[i] = ce_ImageList_Create(16 * k, 16 * k, 1, 16, 16))) { ce_ImageList_AddMasked(lists[i], to, 0xc0c0c0); images_keep(lists[i]); }
        ce_DeleteObject(to);
    }
    ce_DeleteDC(a);
    ce_DeleteDC(b);
    if (from) ce_DeleteObject(from);
    ce_ReleaseDC(0, hdc);
    return lists[0] && lists[1];
}

/* The icon `index` of a file: its place in the lists, which it gets with the first question; 0: it has none */
static u32 icon_at(const WCHAR *path, int32_t index) {
    enum { MOST = 1000 };
    char at[CE_PATH_BYTES];
    u32 hash = 2166136261u ^ (u32)index, place = 0;
    for (const WCHAR *s = path; *s; s++) hash = (hash ^ (ce_CharLowerW(*s) & 0xffff)) * 16777619u;
    for (u32 i = 0; i < found.n; i++) if (found.at[i].hash == hash) return found.at[i].index;
    if (found.n == found.room) {
        void *p = found.n < MOST ? plat_alloc((found.room + 32) * sizeof *found.at, 8) : NULL;
        if (!p) return 0;
        if (found.at) { memcpy(p, found.at, found.n * sizeof *found.at); plat_free(found.at); }
        found.at = p;
        found.room += 32;
    }
    if (ce_file_at(path, at)) {
        u32 big = resource_file_icon(at, index, 32, NULL), small = big ? resource_file_icon(at, index, 16, NULL) : 0;
        if (big && small) { place = ce_ImageList_ReplaceIcon(lists[0], ~0u, big); if (ce_ImageList_ReplaceIcon(lists[1], ~0u, small) != place || place == ~0u) place = 0; }
        if (big) ce_DestroyIcon(big);
        if (small) ce_DestroyIcon(small);
    }
    found.at[found.n].hash = hash;
    found.at[found.n++].index = place;
    return place;
}

/* ---- what HKEY_CLASSES_ROOT says ---- */

bool shell_class(const WCHAR *key, const WCHAR *below, WCHAR *to, u32 cap) {             /* the nameless value, a string */
    WCHAR name[128];
    u32 h, type = 0, bytes = (cap - 1) * 2, n = ce_wide_length(key), k = ce_wide_length(below);
    if (!n || n + k >= 128) return false;
    memcpy(name, key, n * 2);
    memcpy(name + n, below, (k + 1) * 2);
    if (ce_RegOpenKeyExW((u32)HKCR, P(name), 0, 0, P(&h))) return false;
    bool ok = !ce_RegQueryValueExW(h, 0, 0, P(&type), P(to), P(&bytes)) && (type == 1 || type == 2);
    ce_RegCloseKey(h);
    to[ok ? bytes / 2 : 0] = 0;
    return ok && *to;
}
const WCHAR *shell_last(const WCHAR *s, WCHAR c) { const WCHAR *r = NULL; for (; *s; s++) { if (*s == c) r = s; else if (*s == '\\') r = c == '.' ? NULL : r; } return r; }
static u32 place_of(const WCHAR *path, u32 attributes, bool there) {
    if (attributes & DIRECTORY) return attributes & 0x100 ? VOLUME : FOLDER;    /* CE's FILE_ATTRIBUTE_TEMPORARY of a folder: a card */
    WCHAR class[128], where[MAX_PATH + 16];
    const WCHAR *ext = shell_last(path, '.');
    if (!ext) return DOCUMENT;
    if (!ce_wide_compare(ext, u".exe", ~0u)) { u32 i = there ? icon_at(path, 0) : 0; return i ? i : PROGRAM; }
    if (!shell_class(ext, u"", class, 128) || !shell_class(class, u"\\DefaultIcon", where, MAX_PATH + 16)) return DOCUMENT;
    WCHAR *s = *where == '"' ? where + 1 : where, *comma = (WCHAR *)shell_last(s, ',');            /* "\a folder\a.exe",-102 */
    int32_t index = 0, sign = 1;
    if (comma) {
        const WCHAR *p = comma + 1;
        while (*p == ' ') p++;
        if (*p == '-') { sign = -1; p++; }
        for (; (u32)*p - '0' < 10; p++) index = index * 10 + *p - '0';
        *comma = 0;
    }
    for (u32 n = ce_wide_length(s); n && (s[n - 1] == '"' || s[n - 1] == ' '); ) s[--n] = 0;
    return icon_at(s, sign * index);
}

/* ---- the functions ---- */

typedef struct { u32 icon; int32_t index; u32 attributes; WCHAR name[MAX_PATH], type[80]; } fileinfo_t;
u32 ce_SHGetFileInfo(u32 name, u32 attributes, u32 to, u32 bytes, u32 flags) {
    enum { SMALL = 1, GIVEN = 0x10, ICON = 0x100, NAME = 0x200, TYPE = 0x400, ATTRIBUTES = 0x800, EXETYPE = 0x2000, INDEX = 0x4000 };
    const WCHAR *path = G(const WCHAR, name);
    fileinfo_t *f = G(fileinfo_t, to);
    if (!name || !gwe_start() || !lists_start()) return 0;
    if (!(flags & GIVEN)) {
        if ((attributes = ce_GetFileAttributesW(name)) == ~0u) return 0;
        const WCHAR *s = path + (*path == '\\');
        if (attributes & DIRECTORY && *s && !shell_last(s, '\\') && (!ce_wide_compare(s, u"Storage Card", ~0u) || !ce_wide_compare(s, u"USB Disk", ~0u))) attributes |= 0x100;
    }
    if (flags & EXETYPE) return flags == EXETYPE && !(attributes & DIRECTORY) && shell_last(path, '.') && !ce_wide_compare(shell_last(path, '.'), u".exe", ~0u) ? 0x4550 : 0;    /* "PE" */
    if (!to || bytes < sizeof *f) return flags & INDEX ? lists[flags & SMALL] : 0;
    u32 i = flags & (ICON | INDEX) ? place_of(path, attributes, !(flags & GIVEN)) : 0;
    f->index = (int32_t)i;
    f->icon = flags & ICON ? ce_ImageList_GetIcon(lists[flags & SMALL], i, 1) : 0;
    if (flags & ATTRIBUTES) f->attributes = attributes & DIRECTORY ? 0x20000000 : 0x40000000;   /* SFGAO_FOLDER, SFGAO_FILESYSTEM */
    const WCHAR *last = shell_last(path, '\\'), *ext = shell_last(path, '.');
    if (flags & NAME) {
        last = last && last[1] ? last + 1 : path;
        u32 n = ce_wide_length(last);
        if (n >= MAX_PATH) n = MAX_PATH - 1;
        memcpy(f->name, last, n * 2);
        f->name[n] = 0;
    }
    if (flags & TYPE) {
        WCHAR class[128];
        const WCHAR *s = attributes & DIRECTORY ? u"File Folder" : !ext ? u"File" : !ce_wide_compare(ext, u".exe", ~0u) ? u"Application" : NULL;
        if (s) memcpy(f->type, s, (ce_wide_length(s) + 1) * 2);
        else if (!shell_class(ext, u"", class, 128) || !shell_class(class, u"", f->type, 80)) {         /* "TXT File" */
            u32 n = 0;
            while (*++ext && n < 70) f->type[n++] = (WCHAR)ce_CharUpperW(*ext);
            memcpy(f->type + n, u" File", 12);
        }
    }
    return flags & INDEX ? lists[flags & SMALL] : 1;
}

/* index -1 and nowhere to put one: how many there are */
u32 ce_ExtractIconExW(u32 name, int32_t index, u32 large, u32 small, u32 n) {
    char at[CE_PATH_BYTES];
    u32 all = 0;
    if (large) *G(u32, large) = 0;
    if (small) *G(u32, small) = 0;
    if (!name || !gwe_start() || !ce_file_at(G(const WCHAR, name), at)) return 0;
    if (index == -1 && !large && !small) { resource_file_icon(at, 0, 0, &all); return all; }
    if (!n) return 0;
    u32 a = large ? resource_file_icon(at, index, 32, NULL) : 0, b = small ? resource_file_icon(at, index, 16, NULL) : 0;
    if (a) *G(u32, large) = a;
    if (b) *G(u32, small) = b;
    return a || b;
}

/* A shortcut is a text file: 14#\Windows\a.exe, the number is that of the characters behind the # */
u32 ce_SHGetShortcutTarget(u32 name, u32 to, int32_t cap) {
    char at[CE_PATH_BYTES], s[1024], *p = s;
    UINT got = 0;
    if (!name || !to || cap < 1 || !ce_file_at(G(const WCHAR, name), at)) return 0;
    FIL *f = plat_alloc(sizeof *f, 8);
    if (!f) return 0;
    if (f_open(f, at, FA_READ) == FR_OK) { f_read(f, s, sizeof s - 1, &got); f_close(f); }
    plat_free(f);
    s[got] = 0;
    while ((u32)*p - '0' < 10) p++;
    if (p == s || *p++ != '#') return fail(ERROR_FILE_NOT_FOUND);
    p[strcspn(p, "\r\n")] = 0;
    WCHAR wide[sizeof s];
    ce_to_utf16(wide, sizeof s, p);
    if (ce_wide_length(wide) >= (u32)cap) return fail(ERROR_INSUFFICIENT_BUFFER);
    memcpy(G(WCHAR, to), wide, (ce_wide_length(wide) + 1) * 2);
    return 1;
}
u32 ce_CreateFileW(u32 name, u32 access, u32 share, u32 security, u32 how, u32 flags, u32 template);
u32 ce_WriteFile(u32 h, u32 from, u32 n, u32 done, u32 overlapped);
u32 ce_CloseHandle(u32 h);
u32 ce_SHCreateShortcut(u32 name, u32 target) {
    char s[1024], number[16];
    u32 n;
    if (!name || !target || (n = ce_to_utf8(s, sizeof s, G(const WCHAR, target))) == ~0u) return 0;
    u32 k = (u32)snprintf(number, sizeof number, "%lu#", (unsigned long)ce_wide_length(G(const WCHAR, target))), done = 0;
    u32 f = ce_CreateFileW(name, 0x40000000, 0, 0, 1, 0x80, 0);                 /* CREATE_NEW: not over another one */
    if (f == ~0u) return 0;
    bool ok = ce_WriteFile(f, P(number), k, P(&done), 0) && done == k && ce_WriteFile(f, P(s), strlen(s), P(&done), 0) && done == strlen(s);
    ce_CloseHandle(f);
    return ok;
}
