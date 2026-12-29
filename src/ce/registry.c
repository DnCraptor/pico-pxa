/*
 * pico-pxa: the registry. In memory while a program runs, on the card as \registry.reg, the text
 * that CE's own tools and regedit read and write: it can be changed by hand.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "api.h"

typedef uint32_t u32;

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
enum { ERROR_SUCCESS = 0, ERROR_FILE_NOT_FOUND = 2, ERROR_INVALID_HANDLE = 6, ERROR_OUTOFMEMORY = 14, ERROR_INVALID_PARAMETER = 87,
       ERROR_MORE_DATA = 234, ERROR_NO_MORE_ITEMS = 259 };
enum { REG_SZ = 1, REG_BINARY = 3, REG_DWORD = 4 };
enum { OPEN_KEYS = 256, SAVE_EVERY = 2000 };    /* ms: a program that sets value after value is not to wait for the card each time */

typedef struct value {
    struct value *next;
    u32 type, bytes;
    uint8_t *data;
    WCHAR name[];                               /* "": the default one */
} value_t;
typedef struct key {
    struct key *next, *keys, *parent;
    value_t *values;
    const WCHAR *name;
} key_t;

static const WCHAR *const root_names[] = { u"HKEY_CLASSES_ROOT", u"HKEY_CURRENT_USER", u"HKEY_LOCAL_MACHINE", u"HKEY_USERS" };
static key_t roots[4];
static key_t *open_keys[OPEN_KEYS] CE_COLD_BSS;
static bool loaded, dirty;
static bool unread;                             /* it is on the card but could not be read: not to be written over */
static u32 saved;                               /* when */
#define FILE_NAME u"\\registry.reg"
#define NEW_NAME u"\\registry.new"

/* ---- the tree ---- */

/* The key `path` under `k`. make: with all that is missing on the way; *made: the last one is new. */
static key_t *walk(key_t *k, const WCHAR *path, bool make, bool *made) {
    if (made) *made = false;
    while (k && path && *path) {
        u32 n = 0;
        while (path[n] && path[n] != '\\') n++;
        if (n) {
            key_t **p = &k->keys, *parent = k;
            while (*p && !(ce_wide_length((*p)->name) == n && !ce_wide_compare((*p)->name, path, n))) p = &(*p)->next;
            if (!*p) {
                if (!make) return NULL;
                key_t *new = plat_alloc(sizeof *new + (n + 1) * sizeof *path, 8);
                if (!new) return NULL;
                WCHAR *name = (WCHAR *)(new + 1);
                memcpy(name, path, n * sizeof *path);
                name[n] = 0;
                *new = (key_t){ .parent = parent, .name = name };
                *p = new;
                dirty = true;
                if (made) *made = true;
            }
            k = *p;
        }
        path += n + (path[n] != 0);
    }
    return k;
}
static value_t **find(key_t *k, const WCHAR *name) {
    value_t **p = &k->values;
    if (!name) name = u"";
    while (*p && ce_wide_compare((*p)->name, name, ~0u)) p = &(*p)->next;
    return p;
}
static void remove_value(value_t **p) {
    value_t *v = *p;
    *p = v->next;
    if (v->data) plat_free(v->data);
    plat_free(v);
    dirty = true;
}
static bool set(key_t *k, const WCHAR *name, u32 type, const void *data, u32 n) {
    value_t **p = find(k, name), *v = *p;
    uint8_t *copy = NULL;
    if (n && !(copy = plat_alloc(n, 8))) return false;
    if (n) memcpy(copy, data, n);
    if (!v) {
        u32 length = name ? ce_wide_length(name) : 0;
        v = plat_alloc(sizeof *v + (length + 1) * sizeof *name, 8);
        if (!v) { if (copy) plat_free(copy); return false; }
        *v = (value_t){ 0 };
        if (length) memcpy(v->name, name, length * sizeof *name);
        v->name[length] = 0;
        *p = v;
    } else if (v->type == type && v->bytes == n && (!n || !memcmp(v->data, data, n))) { if (copy) plat_free(copy); return true; }   /* the same */
    if (v->data) plat_free(v->data);
    v->type = type;
    v->bytes = n;
    v->data = copy;
    dirty = true;
    return true;
}
static void remove_key(key_t *k) {              /* with all that is in it */
    while (k->keys) remove_key(k->keys);
    while (k->values) remove_value(&k->values);
    for (u32 i = 0; i < OPEN_KEYS; i++) if (open_keys[i] == k) open_keys[i] = NULL;
    dirty = true;
    if (!k->parent) return;
    for (key_t **p = &k->parent->keys; *p; p = &(*p)->next) if (*p == k) { *p = k->next; break; }
    plat_free(k);
}

/* ---- as text ---- */

typedef struct { char *p; u32 n, cap; bool bad; } text_t;
static void add(text_t *t, const char *s, u32 n) {
    if (t->n + n > t->cap) {
        u32 cap = (t->n + n) * 2 + 1024;
        char *p = t->bad ? NULL : plat_alloc(cap, 8);
        if (!p) { t->bad = true; return; }
        if (t->p) { memcpy(p, t->p, t->n); plat_free(t->p); }
        t->p = p;
        t->cap = cap;
    }
    memcpy(t->p + t->n, s, n);
    t->n += n;
}
#define ADD(t, literal) add(t, literal, sizeof literal - 1)
static void add_wide(text_t *t, const WCHAR *s, bool quoted) {
    char b[5];
    WCHAR one[3] = { 0 };
    for (; *s; s++) {
        one[0] = *s;
        one[1] = *s >> 10 == 0x36 ? *++s : 0;   /* the first half of a pair */
        if (quoted && (one[0] == '\\' || one[0] == '"')) ADD(t, "\\");
        add(t, b, ce_to_utf8(b, sizeof b, one));
        if (!*s) break;
    }
}
static void add_hex(text_t *t, u32 v, u32 digits) {
    char b[8];
    for (u32 i = digits; i--; v >>= 4) b[i] = "0123456789abcdef"[v & 15];
    add(t, b, digits);
}
/* A string that comes back the same out of quotes */
static bool plain(const value_t *v) {
    const WCHAR *s = (const WCHAR *)v->data;
    u32 n = v->bytes / 2;
    if (v->type != REG_SZ || v->bytes % 2 || !n || s[n - 1]) return false;
    for (u32 i = 0; i < n - 1; i++) if (s[i] < 32 || s[i] >> 11 == 0x1b) return false;
    return true;
}
static void write_key(text_t *t, const key_t *k) {
    if (k->values || !k->keys) {
        const key_t *way[64];
        u32 n = 0;
        for (const key_t *u = k; u && n < 64; u = u->parent) way[n++] = u;
        ADD(t, "\r\n[");
        while (n--) { add_wide(t, way[n]->name, false); if (n) ADD(t, "\\"); }
        ADD(t, "]\r\n");
    }
    for (const value_t *v = k->values; v; v = v->next) {
        if (v->name[0]) { ADD(t, "\""); add_wide(t, v->name, true); ADD(t, "\"="); } else ADD(t, "@=");
        if (plain(v)) { ADD(t, "\""); add_wide(t, (const WCHAR *)v->data, true); ADD(t, "\""); }
        else if (v->type == REG_DWORD && v->bytes == 4) { ADD(t, "dword:"); add_hex(t, *(const u32 *)v->data, 8); }
        else {
            ADD(t, "hex");
            if (v->type != REG_BINARY) { ADD(t, "("); add_hex(t, v->type, v->type > 15 ? 8 : 1); ADD(t, ")"); }
            ADD(t, ":");
            for (u32 i = 0; i < v->bytes; i++) { if (i) ADD(t, ","); add_hex(t, v->data[i], 2); }
        }
        ADD(t, "\r\n");
    }
    for (const key_t *s = k->keys; s; s = s->next) write_key(t, s);
}
static void save(void) {
    text_t t = { 0 };
    u32 error = ce_last_error, put;
    saved = plat_ticks();
    if (unread) return;
    ADD(&t, "REGEDIT4\r\n");
    for (u32 i = 0; i < 4; i++) if (roots[i].keys || roots[i].values) write_key(&t, &roots[i]);
    if (!t.bad) {                               /* the old one stays until the new one is whole */
        u32 h = ce_CreateFileW((u32)(uintptr_t)NEW_NAME, CE_WRITE_ACCESS, 0, 0, 2, 0x80, 0);
        bool ok = h != ~0u && ce_WriteFile(h, (u32)(uintptr_t)t.p, t.n, (u32)(uintptr_t)&put, 0);
        if (h != ~0u) ce_CloseHandle(h);
        if (ok) {
            ce_DeleteFileW((u32)(uintptr_t)FILE_NAME);
            if (ce_MoveFileW((u32)(uintptr_t)NEW_NAME, (u32)(uintptr_t)FILE_NAME)) dirty = false;
        }
    }
    if (t.p) plat_free(t.p);
    ce_last_error = error;
}

/* "..." at *p, unpacked in place: its characters, *p after it */
static char *quoted(char **p) {
    char *s = ++*p, *to = s;
    while (**p && **p != '"') {
        if (**p == '\\' && (*p)[1]) ++*p;
        *to++ = *(*p)++;
    }
    if (**p) ++*p;
    *to = 0;
    return s;
}
static WCHAR *wide(const char *s) {
    u32 n = strlen(s) + 1;
    WCHAR *w = plat_alloc(n * sizeof *w, 8);
    if (w) ce_to_utf16(w, n, s);
    return w;
}
static u32 hex(char **p) {
    u32 v = 0;
    for (;; ++*p) {
        char c = **p | 32;
        if (**p >= '0' && **p <= '9') v = v << 4 | (u32)(**p - '0'); else if (c >= 'a' && c <= 'f') v = v << 4 | (u32)(c - 'a' + 10); else return v;
    }
}
static void read_value(key_t *k, char *p) {
    WCHAR *name = NULL;
    if (*p == '"') name = wide(quoted(&p)); else if (*p == '@') p++; else return;
    while (*p == ' ' || *p == '=') p++;
    if (*p == '"') {
        WCHAR *s = wide(quoted(&p));
        if (s) { set(k, name, REG_SZ, s, (ce_wide_length(s) + 1) * sizeof *s); plat_free(s); }
    } else if (!strncmp(p, "dword:", 6)) {
        p += 6;
        u32 v = hex(&p);
        set(k, name, REG_DWORD, &v, 4);
    } else if (!strncmp(p, "hex", 3)) {
        u32 type = REG_BINARY, n = 0;
        p += 3;
        if (*p == '(') { p++; type = hex(&p); if (*p) p++; }
        if (*p == ':') p++;
        uint8_t *b = (uint8_t *)p;              /* in place: a byte is shorter than its text */
        while (*p) {
            if ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f')) b[n++] = (uint8_t)hex(&p); else p++;
        }
        set(k, name, type, b, n);
    } else if (*p == '-') { value_t **v = find(k, name); if (*v) remove_value(v); }
    if (name) plat_free(name);
}
static void read_all(char *p) {
    key_t *k = NULL;
    while (*p) {
        char *line = p;
        while (*p && *p != '\n') {              /* a line ending with \ goes on */
            if (*p == '\\' && (p[1] == '\n' || (p[1] == '\r' && p[2] == '\n'))) { p[0] = ' '; if (p[1] == '\r') p[1] = ' '; p += p[1] == '\n' ? 1 : 2; *p = ' '; }
            p++;
        }
        if (*p) *p++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        if (*line == '[') {
            bool gone = line[1] == '-';
            char *name = line + 1 + gone, *end = strrchr(line, ']');
            if (!end) continue;
            *end = 0;
            WCHAR *path = wide(name);
            k = NULL;
            if (!path) continue;
            for (u32 i = 0; i < 4; i++) {
                u32 n = ce_wide_length(root_names[i]);
                if (!ce_wide_compare(path, root_names[i], n) && (!path[n] || path[n] == '\\')) k = walk(&roots[i], path + n, !gone, NULL);
            }
            if (gone && k) { if (k->parent) remove_key(k); k = NULL; }
            plat_free(path);
        } else if (k) read_value(k, line);
    }
}
static void load(void) {
    u32 error = ce_last_error, got = 0;
    loaded = true;
    u32 h = ce_CreateFileW((u32)(uintptr_t)FILE_NAME, (u32)CE_READ_ACCESS, 1, 0, 3, 0, 0);
    if (h == ~0u && ce_last_error == ERROR_FILE_NOT_FOUND) h = ce_CreateFileW((u32)(uintptr_t)NEW_NAME, (u32)CE_READ_ACCESS, 1, 0, 3, 0, 0);  /* the power went between the two */
    unread = h != ~0u || ce_last_error != ERROR_FILE_NOT_FOUND;
    if (h != ~0u) {
        u32 n = ce_GetFileSize(h, 0);
        char *b = n < 4 << 20 ? plat_alloc(n + 2, 8) : NULL, *t = b;
        if (b && ce_ReadFile(h, (u32)(uintptr_t)b, n, (u32)(uintptr_t)&got, 0)) {
            b[got] = b[got + 1] = 0;
            if (got > 1 && (uint8_t)b[0] == 0xff && (uint8_t)b[1] == 0xfe) {        /* UTF-16, as regedit saves */
                t = plat_alloc(got * 2, 8);
                if (t) { ce_to_utf8(t, got * 2, (const WCHAR *)b + 1); read_all(t); plat_free(t); unread = false; }
            } else { read_all(t); unread = false; }
        }
        if (b) plat_free(b);
        ce_CloseHandle(h);
    }
    if (unread) plat_debug("[ce] registry.reg cannot be read: changes will not be kept\n");
    dirty = false;
    saved = plat_ticks();
    ce_last_error = error;
}

void ce_registry_init(void) {                   /* what the last program had is freed with its memory */
    memset(open_keys, 0, sizeof open_keys);
    for (u32 i = 0; i < 4; i++) roots[i] = (key_t){ .name = root_names[i] };
    loaded = dirty = unread = false;
}
void ce_registry_end(void) { if (dirty) save(); }

/* ---- the API: it returns the error itself ---- */

static key_t *key(u32 h) {
    if (!loaded) load();
    if (h - 0x80000000u < 4) return &roots[h - 0x80000000u];
    u32 i = (h - 0x52000000u) / 4;
    return h % 4 || i >= OPEN_KEYS ? NULL : open_keys[i];
}
static u32 open_key(key_t *k, u32 to) {
    for (u32 i = 0; i < OPEN_KEYS; i++) if (!open_keys[i]) { open_keys[i] = k; *G(u32, to) = 0x52000000u + i * 4; return ERROR_SUCCESS; }
    return ERROR_OUTOFMEMORY;
}
static const WCHAR *text(u32 p) { return p ? G(WCHAR, p) : NULL; }
/* The caller's buffer of *length characters gets a name, *length its own length */
static u32 give_name(const WCHAR *name, u32 to, u32 length) {
    u32 n = ce_wide_length(name), *cap = G(u32, length);
    if (n >= *cap) return ERROR_MORE_DATA;
    memcpy(G(void, to), name, (n + 1) * sizeof *name);
    *cap = n;
    return ERROR_SUCCESS;
}
static u32 give_data(const value_t *v, u32 type, u32 to, u32 bytes) {
    if (type) *G(u32, type) = v->type;
    if (to && !bytes) return ERROR_INVALID_PARAMETER;
    if (!bytes) return ERROR_SUCCESS;
    u32 cap = *G(u32, bytes);
    *G(u32, bytes) = v->bytes;
    if (!to) return ERROR_SUCCESS;
    if (cap < v->bytes) return ERROR_MORE_DATA;
    if (v->bytes) memcpy(G(void, to), v->data, v->bytes);
    return ERROR_SUCCESS;
}

u32 ce_RegOpenKeyExW(u32 h, u32 name, u32 options, u32 access, u32 to) {
    key_t *k = key(h);
    (void)options; (void)access;
    if (!k) return ERROR_INVALID_HANDLE;
    k = walk(k, text(name), false, NULL);
    return k ? open_key(k, to) : ERROR_FILE_NOT_FOUND;
}
u32 ce_RegCreateKeyExW(u32 h, u32 name, u32 reserved, u32 class, u32 options, u32 access, u32 security, u32 to, u32 how) {
    key_t *k = key(h);
    bool made;
    (void)reserved; (void)class; (void)options; (void)access; (void)security;
    if (!k) return ERROR_INVALID_HANDLE;
    k = walk(k, text(name), true, &made);
    if (!k) return ERROR_OUTOFMEMORY;
    if (how) *G(u32, how) = made ? 1 : 2;       /* REG_CREATED_NEW_KEY, REG_OPENED_EXISTING_KEY */
    return open_key(k, to);
}
u32 ce_RegFlushKey(u32 h) { if (!key(h)) return ERROR_INVALID_HANDLE; if (dirty) save(); return ERROR_SUCCESS; }
u32 ce_RegCloseKey(u32 h) {
    if (!key(h)) return ERROR_INVALID_HANDLE;
    if (h - 0x80000000u >= 4) open_keys[(h - 0x52000000u) / 4] = NULL;
    if (dirty && plat_ticks() - saved > SAVE_EVERY) save();
    return ERROR_SUCCESS;
}
u32 ce_RegDeleteKeyW(u32 h, u32 name) {
    key_t *k = key(h);
    if (!k || !name) return k ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE;
    key_t *child = walk(k, text(name), false, NULL);
    if (!child || child == k) return ERROR_FILE_NOT_FOUND;
    remove_key(child);
    return ERROR_SUCCESS;
}
u32 ce_RegQueryValueExW(u32 h, u32 name, u32 reserved, u32 type, u32 to, u32 bytes) {
    key_t *k = key(h);
    (void)reserved;
    if (!k) return ERROR_INVALID_HANDLE;
    const value_t *v = *find(k, text(name));
    return v ? give_data(v, type, to, bytes) : ERROR_FILE_NOT_FOUND;
}
u32 ce_RegSetValueExW(u32 h, u32 name, u32 reserved, u32 type, u32 data, u32 bytes) {
    key_t *k = key(h);
    (void)reserved;
    if (!k) return ERROR_INVALID_HANDLE;
    if (bytes && !data) return ERROR_INVALID_PARAMETER;
    return set(k, text(name), type, G(void, data), bytes) ? ERROR_SUCCESS : ERROR_OUTOFMEMORY;
}
u32 ce_RegDeleteValueW(u32 h, u32 name) {
    key_t *k = key(h);
    if (!k) return ERROR_INVALID_HANDLE;
    value_t **v = find(k, text(name));
    if (!*v) return ERROR_FILE_NOT_FOUND;
    remove_value(v);
    return ERROR_SUCCESS;
}
u32 ce_RegEnumValueW(u32 h, u32 i, u32 name, u32 length, u32 reserved, u32 type, u32 to, u32 bytes) {
    key_t *k = key(h);
    (void)reserved;
    if (!k) return ERROR_INVALID_HANDLE;
    const value_t *v = k->values;
    while (v && i--) v = v->next;
    if (!v) return ERROR_NO_MORE_ITEMS;
    u32 r = give_name(v->name, name, length);
    return r ? r : give_data(v, type, to, bytes);
}
u32 ce_RegEnumKeyExW(u32 h, u32 i, u32 name, u32 length, u32 reserved, u32 class, u32 class_length, u32 time) {
    key_t *k = key(h);
    (void)reserved;
    if (!k) return ERROR_INVALID_HANDLE;
    for (k = k->keys; k && i--; k = k->next) { }
    if (!k) return ERROR_NO_MORE_ITEMS;
    if (class && class_length && *G(u32, class_length)) { *G(WCHAR, class) = 0; *G(u32, class_length) = 0; }
    if (time) memset(G(void, time), 0, 8);
    return give_name(k->name, name, length);
}
u32 ce_RegQueryInfoKeyW(u32 h, u32 class, u32 class_length, u32 reserved, u32 keys, u32 key_name, u32 class_max, u32 values,
                        u32 value_name, u32 value_data, u32 security, u32 time) {
    key_t *k = key(h);
    u32 n[5] = { 0 };
    const u32 to[5] = { keys, key_name, values, value_name, value_data };
#define MOST(i, v) do { u32 v_ = (v); if (n[i] < v_) n[i] = v_; } while (0)
    (void)reserved;
    if (!k) return ERROR_INVALID_HANDLE;
    for (const key_t *s = k->keys; s; s = s->next) { n[0]++; MOST(1, ce_wide_length(s->name)); }
    for (const value_t *v = k->values; v; v = v->next) { n[2]++; MOST(3, ce_wide_length(v->name)); MOST(4, v->bytes); }
    for (u32 i = 0; i < 5; i++) if (to[i]) *G(u32, to[i]) = n[i];
    if (class && class_length && *G(u32, class_length)) { *G(WCHAR, class) = 0; *G(u32, class_length) = 0; }
    if (class_max) *G(u32, class_max) = 0;
    if (security) *G(u32, security) = 0;
    if (time) memset(G(void, time), 0, 8);
    return ERROR_SUCCESS;
}
