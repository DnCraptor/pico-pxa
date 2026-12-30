/*
 * pico-pxa: installs a program from its CAB, as wceload.exe does on a device.
 * SPDX-License-Identifier: MIT
 *
 * The CAB is Microsoft's cabinet; its files are called NAME.001, NAME.002... What they are, and where they
 * belong, is in NAME.000 ("MSCE"), with the shortcuts and the registry's values:
 * https://www.cabextract.org.uk/wince_cab_format/. For newer devices the same is in _setup.xml, and some CABs
 * made by hand have their shortcuts only there.
 *
 * No program runs meanwhile: all of the memory is free.
 */
#include <stdio.h>
#include <string.h>

#include "api.h"

typedef uint32_t u32;
#define P(p) ((u32)(uintptr_t)(p))
enum { MAX_PATH = 260, BLOCK = 32768, BLOCK_IN = BLOCK + 6144, ROW = 8, DEEP = 12, NO_NUMBER = 1000, SETUP_DLL = 999 };
enum { REG_SZ = 1, REG_BINARY = 3, REG_DWORD = 4, REG_MULTI_SZ = 7, HKLM = (int)0x80000002 };
u32 ce_CreateDirectoryW(u32 name, u32 security);
u32 ce_SetFileAttributesW(u32 name, u32 a);
u32 ce_GetFileAttributesW(u32 name);
u32 ce_GetFileAttributesExW(u32 name, u32 level, u32 to);
u32 ce_SetFileTime(u32 h, u32 made, u32 used, u32 written);
u32 ce_GetDiskFreeSpaceExW(u32 name, u32 mine, u32 all, u32 left);
u32 ce_SHCreateShortcut(u32 name, u32 target);
u32 ce_RegCreateKeyExW(u32 h, u32 name, u32 reserved, u32 class, u32 options, u32 access, u32 security, u32 to, u32 how);
u32 ce_RegQueryValueExW(u32 h, u32 name, u32 reserved, u32 type, u32 to, u32 bytes);
u32 ce_RegSetValueExW(u32 h, u32 name, u32 reserved, u32 type, u32 data, u32 bytes);
u32 ce_RegCloseKey(u32 h);

typedef struct { uint8_t *p; u32 n; } part_t;   /* what is behind its end reads as 0 */
typedef struct { u32 size, off, folder, when, number, h, got; const char *name; } file_t;       /* when: FAT's date and time; h: 0: not to be written */
typedef struct { uint16_t count[16], symbol[288]; } codes_t;
typedef struct cab {
    u32 h, size, folders, files, spare[2];      /* spare: bytes reserved in each folder and block */
    part_t list, head, xml;                     /* the cabinet's own tables; NAME.000; _setup.xml */
    file_t *file;
    bool stop, linked;                          /* linked: `program` is what a shortcut is for */
    WCHAR app[MAX_PATH], install[MAX_PATH], program[MAX_PATH], full[MAX_PATH], other[MAX_PATH], raw[2 * MAX_PATH], text[2048], quoted[MAX_PATH + 2];
    char say[3 * MAX_PATH + 80];
    codes_t lengths, distances;
    const uint8_t *data;                        /* the block, unpacked: in `in` or `out` */
    uint8_t in[BLOCK_IN], out[BLOCK];           /* out: also the window, as each block but the last is as long */
} cab_t;

static u32 r8(const part_t *a, u32 at) { return at < a->n ? a->p[at] : 0; }
static u32 r16(const part_t *a, u32 at) { return r8(a, at) | r8(a, at + 1) << 8; }
static u32 r32(const part_t *a, u32 at) { return r16(a, at) | r16(a, at + 2) << 16; }

static void say(cab_t *c, const char *before, const WCHAR *what, const char *after) {
    int n = snprintf(c->say, sizeof c->say, "%s", before);
    u32 k = what ? ce_to_utf8(c->say + n, sizeof c->say - (u32)n - 60, what) : 0;
    if (k == ~0u) k = strlen(c->say + n);
    snprintf(c->say + n + k, sizeof c->say - (u32)n - k, "%s", after);
    plat_debug(c->say);
}
static bool bad(cab_t *c, const char *why) { say(c, "cannot install: ", NULL, why); plat_debug("\n"); return false; }

/* ---- MSZIP: each block is a deflate stream, and may copy from the block before ---- */

typedef struct { const uint8_t *p, *end; u32 bits, n; bool bad; } bits_t;
static u32 take(bits_t *b, u32 n) {
    while (b->n < n) {
        if (b->p == b->end) { b->bad = true; return 0; }
        b->bits |= (u32)*b->p++ << b->n;
        b->n += 8;
    }
    const u32 v = b->bits & ((1u << n) - 1);
    b->bits >>= n;
    b->n -= n;
    return v;
}
static bool codes(codes_t *t, const uint8_t *length, u32 n) {
    uint16_t at[16];
    int32_t left = 1;
    memset(t->count, 0, sizeof t->count);
    for (u32 i = 0; i < n; i++) t->count[length[i]]++;
    for (u32 i = 1; i < 16; i++) if ((left = left * 2 - t->count[i]) < 0) return false;
    at[1] = 0;
    for (u32 i = 1; i < 15; i++) at[i + 1] = at[i] + t->count[i];
    for (u32 i = 0; i < n; i++) if (length[i]) t->symbol[at[length[i]]++] = (uint16_t)i;
    return true;
}
static u32 symbol(bits_t *b, const codes_t *t) {
    int32_t code = 0, first = 0, index = 0;
    for (u32 i = 1; i < 16 && !b->bad; i++) {
        code |= (int32_t)take(b, 1);
        const int32_t n = t->count[i];
        if (code - n < first) return t->symbol[index + code - first];
        index += n;
        first = (first + n) << 1;
        code <<= 1;
    }
    b->bad = true;
    return 0;
}
static bool tables(cab_t *c, bits_t *b, u32 kind) {
    uint8_t length[320];
    if (kind == 1) {
        for (u32 i = 0; i < 288; i++) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        codes(&c->lengths, length, 288);
        memset(length, 5, 30);
        return codes(&c->distances, length, 30);
    }
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    const u32 n = take(b, 5) + 257, all = n + take(b, 5) + 1, k = take(b, 4) + 4;
    if (n > 286 || all - n > 30) return false;
    memset(length, 0, 19);
    for (u32 i = 0; i < k; i++) length[order[i]] = (uint8_t)take(b, 3);
    if (!codes(&c->lengths, length, 19)) return false;
    for (u32 i = 0; i < all && !b->bad; ) {
        const u32 s = symbol(b, &c->lengths);
        if (s < 16) { length[i++] = (uint8_t)s; continue; }
        if (s == 16 && !i) return false;
        const uint8_t v = s == 16 ? length[i - 1] : 0;
        u32 times = s == 16 ? 3 + take(b, 2) : s == 17 ? 3 + take(b, 3) : 11 + take(b, 7);
        if (i + times > all) return false;
        while (times--) length[i++] = v;
    }
    return !b->bad && codes(&c->lengths, length, n) && codes(&c->distances, length + n, all - n);
}
static bool unzip(cab_t *c, u32 n, u32 want) {
    static const uint16_t base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t more[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t far[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    if (n < 2 || c->in[0] != 'C' || c->in[1] != 'K') return false;
    bits_t b = { .p = c->in + 2, .end = c->in + n };
    u32 at = 0, last;
    do {
        last = take(&b, 1);
        const u32 kind = take(&b, 2);
        if (!kind) {                            /* as it is */
            b.bits = b.n = 0;
            if (b.end - b.p < 4) return false;
            const u32 k = b.p[0] | (u32)b.p[1] << 8;
            if ((k ^ (b.p[2] | (u32)b.p[3] << 8)) != 0xffff || k > (u32)(b.end - b.p) - 4 || k > want - at) return false;
            memcpy(c->out + at, b.p + 4, k);
            b.p += 4 + k;
            at += k;
            continue;
        }
        if (kind == 3 || !tables(c, &b, kind)) return false;
        for (;;) {
            u32 s = symbol(&b, &c->lengths);
            if (b.bad) return false;
            if (s == 256) break;
            if (s < 256) { if (at == want) return false; c->out[at++] = (uint8_t)s; continue; }
            if ((s -= 257) > 28) return false;
            u32 k = base[s] + take(&b, more[s]);
            s = symbol(&b, &c->distances);
            if (s > 29) return false;
            const u32 back = far[s] + take(&b, s < 4 ? 0 : s / 2 - 1);
            if (b.bad || k > want - at) return false;
            for (; k--; at++) c->out[at] = c->out[(at - back) % BLOCK];
        }
    } while (!last && !b.bad);
    return !b.bad && at == want;
}

/* ---- the cabinet ---- */

static bool get(cab_t *c, u32 at, void *to, u32 n) {
    u32 got = 0;
    return at <= c->size && n <= c->size - at && ce_SetFilePointer(c->h, at, 0, 0) == at && ce_ReadFile(c->h, P(to), n, P(&got), 0) && got == n;
}
static u32 sum(const uint8_t *p, u32 n, u32 s) {
    for (; n >= 4; n -= 4, p += 4) s ^= p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    u32 rest = 0;
    while (n--) rest = rest << 8 | *p++;
    return s ^ rest;
}
/* All of a folder, block by block, to those files for which `want` is true; until c->stop */
typedef bool (*want_t)(const file_t *f);
typedef bool (*put_t)(cab_t *c, file_t *f, const uint8_t *p, u32 n);
static bool unpack(cab_t *c, u32 folder, want_t want, put_t put) {
    const u32 at = 36 + (r16(&c->list, 30) & 4 ? 4 + r16(&c->list, 36) : 0) + folder * (8 + c->spare[0]);
    const u32 blocks = r16(&c->list, at + 4), kind = r16(&c->list, at + 6) & 15;
    u32 from = r32(&c->list, at), off = 0;
    bool any = false;
    for (u32 i = 0; i < c->files; i++) any |= c->file[i].folder == folder && want(&c->file[i]);
    if (!any) return true;
    if (kind > 1) return bad(c, "the CAB is packed with LZX or Quantum, which is not supported; repack it without compression");
    for (u32 b = 0; b < blocks && !c->stop; b++) {
        uint8_t h[8];
        if (!get(c, from, h, 8)) return bad(c, "the CAB is cut short or cannot be read");
        const u32 check = h[0] | (u32)h[1] << 8 | (u32)h[2] << 16 | (u32)h[3] << 24, n = h[4] | (u32)h[5] << 8, whole = h[6] | (u32)h[7] << 8;
        if (n > BLOCK_IN || whole > BLOCK || !whole || (!kind && n != whole) || (kind && whole != BLOCK && b + 1 != blocks)) return bad(c, "the CAB is damaged");
        bool here = kind;                       /* the next block may need this one */
        for (u32 i = 0; i < c->files && !here; i++) here = c->file[i].folder == folder && want(&c->file[i]) && c->file[i].off < off + whole && c->file[i].off + c->file[i].size > off;
        if (here) {
            if (!get(c, from + 8 + c->spare[1], c->in, n)) return bad(c, "the CAB is cut short or cannot be read");
            if (check && !c->spare[1] && sum(h + 4, 4, sum(c->in, n, 0)) != check) return bad(c, "the CAB is damaged: a checksum is wrong");
            if (kind && !unzip(c, n, whole)) return bad(c, "the CAB is damaged");
            c->data = kind ? c->out : c->in;
            for (u32 i = 0; i < c->files && !c->stop; i++) {
                file_t *f = &c->file[i];
                if (f->folder != folder || !f->size || !want(f) || f->off >= off + whole || f->off + f->size <= off) continue;
                const u32 lo = f->off > off ? f->off - off : 0, hi = f->off + f->size - off < whole ? f->off + f->size - off : whole;
                if (!put(c, f, c->data + lo, hi - lo)) return false;
                f->got += hi - lo;
            }
        }
        from += 8 + c->spare[1] + n;
        off += whole;
    }
    for (u32 i = 0; i < c->files && !c->stop; i++) if (c->file[i].folder == folder && want(&c->file[i]) && c->file[i].got != c->file[i].size) return bad(c, "the CAB is damaged");
    return true;
}
static bool open_cab(cab_t *c) {
    uint8_t h[40] = { 0 };
    part_t p = { h, sizeof h };
    if (!get(c, 0, h, 36) || memcmp(h, "MSCF", 4)) return bad(c, "this is no CAB");
    const u32 flags = r16(&p, 30), from = r32(&p, 16);
    if (flags & 3) return bad(c, "the CAB is only a part of a set");
    if (flags & 4 && !get(c, 36, h + 36, 4)) return bad(c, "this is no CAB");
    c->folders = r16(&p, 26);
    c->files = r16(&p, 28);
    c->spare[0] = r8(&p, 38);
    c->spare[1] = r8(&p, 39);
    const u32 folders = 36 + (flags & 4 ? 4 + r16(&p, 36) : 0), step = 8 + c->spare[0], end = folders + c->folders * step;
    if (!c->folders || !c->files || from < end || from >= c->size) return bad(c, "the CAB is damaged");
    c->list.n = c->size < 1 << 20 ? c->size : 1 << 20;          /* the names end where the first block starts */
    for (u32 i = 0; i < c->folders; i++) {
        uint8_t w[4];
        if (!get(c, folders + i * step, w, 4)) return bad(c, "the CAB cannot be read");
        const u32 at = w[0] | (u32)w[1] << 8 | (u32)w[2] << 16 | (u32)w[3] << 24;
        if (at > from && at < c->list.n) c->list.n = at;
    }
    c->list.p = plat_alloc(c->list.n + 1, 8);
    c->file = plat_alloc(c->files * sizeof *c->file, 8);
    if (!c->list.p || !c->file) return bad(c, "no memory");
    if (!get(c, 0, c->list.p, c->list.n)) return bad(c, "the CAB cannot be read");
    c->list.p[c->list.n] = 0;
    for (u32 i = 0, at = from; i < c->files; i++) {
        if (at + 17 > c->list.n) return bad(c, "the CAB is damaged");
        const char *name = (const char *)c->list.p + at + 16;
        const u32 n = strlen(name);
        c->file[i] = (file_t){ .size = r32(&c->list, at), .off = r32(&c->list, at + 4), .folder = r16(&c->list, at + 8),
                               .when = r16(&c->list, at + 10) << 16 | r16(&c->list, at + 12), .number = NO_NUMBER, .name = name };
        if (c->file[i].folder >= c->folders || c->file[i].size > 1u << 30 || c->file[i].off > 1u << 30) return bad(c, "the CAB is damaged");
        if (n > 3 && name[n - 4] == '.') {
            u32 v = 0, k = n - 3;
            while (k < n && (u32)name[k] - '0' < 10) v = v * 10 + (u32)name[k++] - '0';
            if (k == n) c->file[i].number = v;
        }
        at += 16 + n + 1;
    }
    return true;
}

/* ---- NAME.000 ---- */

static bool is_table(const file_t *f) { return !f->number || !strcmp(f->name, "_setup.xml"); }
static bool keep(cab_t *c, file_t *f, const uint8_t *p, u32 n) {
    part_t *to = f->number ? &c->xml : &c->head;
    if (!f->got) {
        if (to->p || f->size > 4u << 20) return true;
        if (!(to->p = plat_alloc(f->size + 1, 8))) return bad(c, "no memory");
        to->n = f->size;
        to->p[f->size] = 0;
    }
    if (to->n == f->size) memcpy(to->p + f->got, p, n);
    return true;
}

enum { STRINGS, DIRS, FILES, HIVES, KEYS, LINKS };
/* A row of a table: its number, `fixed` bytes in all, the last two of them the length of what follows */
static const uint8_t fixed[] = { 4, 4, 12, 8, 12, 12 };
static u32 rows(const cab_t *c, u32 table) { return r16(&c->head, 48 + table * 2); }
static u32 first(const cab_t *c, u32 table) { return r32(&c->head, 60 + table * 4); }
static u32 next(const cab_t *c, u32 table, u32 at) { return at + fixed[table] + r16(&c->head, at + fixed[table] - 2); }
static u32 row(const cab_t *c, u32 table, u32 id) {             /* where it is, 0: there is none */
    u32 at = first(c, table);
    for (u32 i = rows(c, table); i-- && at + fixed[table] <= c->head.n; at = next(c, table, at)) if (r16(&c->head, at) == id) return at;
    return 0;
}

/* The system's code page. A device of 125x is not told which: two letters of the upper half side by side are Russian */
static void widen(WCHAR *to, u32 cap, const part_t *a, u32 at, u32 n) {
    bool russian = false;
    if (at > a->n || n > a->n - at) n = at > a->n ? 0 : a->n - at;
    for (u32 i = 0; i + 1 < n && a->p[at + i]; i++) russian |= a->p[at + i] >= 0xc0 && a->p[at + i + 1] >= 0xc0;
    u32 k = 0;
    for (; k < n && k + 1 < cap && a->p[at + k]; k++) {
        const u32 b = a->p[at + k];
        to[k] = (WCHAR)(!russian || b < 0x80 ? b : b >= 0xc0 ? b + 0x350 : b == 0xa8 ? 0x401 : b == 0xb8 ? 0x451 : b == 0xb9 ? 0x2116 : b);
    }
    to[k] = 0;
}
static bool append(WCHAR *to, u32 cap, const WCHAR *s) {
    u32 n = ce_wide_length(to), k = ce_wide_length(s);
    if (n + k >= cap) return false;
    memcpy(to + n, s, (k + 1) * 2);
    return true;
}
/* %CE1%... and %InstallDir% */
static bool expand(const cab_t *c, WCHAR *to, u32 cap, const WCHAR *s) {
    static const WCHAR *const known[] = { u"\\Program Files", u"\\Windows", u"\\Windows\\Desktop", u"\\Windows\\StartUp", u"\\My Documents",
        u"\\Program Files\\Accessories", u"\\Program Files\\Communications", u"\\Program Files\\Games", u"\\Program Files\\Pocket Outlook", u"\\Program Files\\Office",
        u"\\Windows\\Programs", u"\\Windows\\Programs\\Accessories", u"\\Windows\\Programs\\Communications", u"\\Windows\\Programs\\Games", u"\\Windows\\Fonts",
        u"\\Windows\\Recent", u"\\Windows\\Favorites" };        /* as SHGetSpecialFolderPath() has them */
    u32 n = 0;
    for (to[0] = 0; *s; ) {
        const WCHAR *with = NULL;
        u32 k = 0;
        if (!ce_wide_compare(s, u"%InstallDir%", 12)) { with = c->install; k = 12; }
        else if (!ce_wide_compare(s, u"%CE", 3)) {
            u32 v = 0;
            for (k = 3; (u32)s[k] - '0' < 10 && k < 5; k++) v = v * 10 + s[k] - '0';
            if (s[k++] == '%' && v - 1 < sizeof known / sizeof *known) with = known[v - 1];
        }
        if (with) {
            if (!append(to, cap, with)) return false;
            n = ce_wide_length(to);
            s += k;
        } else {
            if (n + 1 >= cap) return false;
            to[n++] = *s++;
            to[n] = 0;
        }
    }
    return true;
}
/* Strings by their numbers, up to a 0, behind what is in `to` */
static bool join(cab_t *c, WCHAR *to, u32 cap, u32 at, u32 bytes) {
    c->raw[0] = 0;
    for (u32 i = 0, id; i + 1 < bytes && (id = r16(&c->head, at + i)); i += 2) {
        const u32 s = row(c, STRINGS, id);
        const u32 n = ce_wide_length(c->raw);
        if (!s || n + 2 >= sizeof c->raw / 2) return false;
        if (n && c->raw[n - 1] != '\\') { c->raw[n] = '\\'; c->raw[n + 1] = 0; }
        widen(c->text, sizeof c->text / 2, &c->head, s + 4, r16(&c->head, s + 2));
        const WCHAR *p = c->text;
        while (n && *p == '\\') p++;
        if (!append(c->raw, sizeof c->raw / 2, p)) return false;
    }
    if (!expand(c, c->text, sizeof c->text / 2, c->raw)) return false;
    const u32 n = ce_wide_length(to);
    if (n && to[n - 1] != '\\' && c->text[0] && !append(to, cap, u"\\")) return false;
    return append(to, cap, c->text + (n && c->text[0] == '\\'));
}
static bool folder_of(cab_t *c, WCHAR to[MAX_PATH], u32 id) {
    to[0] = 0;
    if (!id) return append(to, MAX_PATH, c->install);
    const u32 at = row(c, DIRS, id);
    return at && join(c, to, MAX_PATH, at + 4, r16(&c->head, at + 2)) && to[0];
}
static bool file_name(cab_t *c, WCHAR to[MAX_PATH], u32 at) {   /* of a row of FILES */
    if (!folder_of(c, to, r16(&c->head, at + 2))) return false;
    const u32 n = ce_wide_length(to);
    widen(c->text, MAX_PATH, &c->head, at + 12, r16(&c->head, at + 10));
    return c->text[0] && (to[n - 1] == '\\' || append(to, MAX_PATH, u"\\")) && append(to, MAX_PATH, c->text);
}

/* ---- _setup.xml ---- */

/* The attribute `name` of the tag that starts at s, in UTF-16; false: it has none */
static bool attribute(const char *s, const char *name, WCHAR *to, u32 cap) {
    static const struct { const char *s; char c; } marks[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
    const u32 n = strlen(name);
    char v[3 * MAX_PATH], quote = 0;
    u32 k = 0;
    for (; *s && (quote || *s != '>'); s++) {
        if (quote) { if (*s == quote) quote = 0; continue; }
        if (*s == '"' || *s == '\'') { quote = *s; continue; }
        if ((*s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') || strncmp(s + 1, name, n) || s[n + 1] != '=') continue;
        s += n + 2;
        if (*s != '"' && *s != '\'') return false;
        for (quote = *s++; *s && *s != quote && k + 1 < sizeof v; ) {
            u32 i = 0;
            while (i < 5 && strncmp(s, marks[i].s, strlen(marks[i].s))) i++;
            v[k++] = i < 5 ? marks[i].c : *s;
            s += i < 5 ? strlen(marks[i].s) : 1;
        }
        v[k] = 0;
        return ce_to_utf16(to, cap, v) != ~0u;
    }
    return false;
}
static bool link_to(cab_t *c);
/* links: makes the shortcuts, else looks for the folder %InstallDir% */
static u32 read_xml(cab_t *c, bool links) {
    const char *s = (const char *)c->xml.p, *open[DEEP];
    u32 deep = 0, made = 0;
    while (s && (s = strchr(s, '<'))) {
        const char *tag = s++;
        if (!strncmp(s, "!--", 3)) { s = strstr(s, "-->"); continue; }
        const char *end = strchr(s, '>');
        if (!end) break;
        if (!strncmp(s, "/characteristic", 15)) { if (deep) deep--; continue; }
        if (!strncmp(s, "characteristic", 14)) { if (end[-1] != '/') { if (deep < DEEP) open[deep] = tag; deep++; } continue; }
        if (strncmp(s, "parm", 4) || !attribute(tag, "name", c->other, MAX_PATH)) continue;
        if (!links) {
            if (!ce_wide_compare(c->other, u"InstallDir", ~0u) && attribute(tag, "value", c->raw, MAX_PATH)) { if (!expand(c, c->install, MAX_PATH, c->raw)) c->install[0] = 0; return 1; }
            continue;
        }
        if (deep < 3 || deep > DEEP || ce_wide_compare(c->other, u"Source", ~0u) || !attribute(open[deep - 1], "type", c->other, MAX_PATH) || ce_wide_compare(c->other, u"Shortcut", ~0u)) continue;
        if (!attribute(open[deep - 3], "type", c->raw, MAX_PATH) || !expand(c, c->full, MAX_PATH, c->raw) || !attribute(open[deep - 2], "type", c->raw, MAX_PATH) ||
            !append(c->full, MAX_PATH, u"\\") || !append(c->full, MAX_PATH, c->raw) || !attribute(tag, "value", c->raw, MAX_PATH) || !expand(c, c->other, MAX_PATH, c->raw)) continue;
        made += link_to(c);
    }
    return made;
}

/* ---- on the card ---- */

static bool is_exe(const WCHAR *name) { const u32 n = ce_wide_length(name); return n > 4 && !ce_wide_compare(name + n - 4, u".exe", ~0u); }
static void make_folders(WCHAR *path) {         /* all but the last name */
    for (u32 i = 1; path[i]; i++) if (path[i] == '\\') { path[i] = 0; ce_CreateDirectoryW(P(path), 0); path[i] = '\\'; }
}
static bool is_program(const file_t *f) { return f->number && f->number < SETUP_DLL; }
static bool put(cab_t *c, file_t *f, const uint8_t *p, u32 n) {
    enum { ONLY_NEW = 0x10, ONLY_OLD = 0x400, NOT_OVER_NEWER = 0x20000000, REGISTER = 0x10000000 };
    u32 done = 0;
    if (!f->got) {
        const u32 at = row(c, FILES, f->number), flags = r32(&c->head, at + 6);
        if (!at) return true;
        if (!file_name(c, c->full, at)) return bad(c, "a file's name is wrong");
        const bool there = ce_GetFileAttributesW(P(c->full)) != ~0u;
        bool skip = there ? flags & ONLY_NEW : flags & ONLY_OLD;
        if (there && flags & NOT_OVER_NEWER) {
            u32 a[9] = { 0 };                   /* WIN32_FILE_ATTRIBUTE_DATA: when it was written is behind two other times */
            if (ce_GetFileAttributesExW(P(c->full), 0, P(a))) skip = ((uint64_t)a[6] << 32 | a[5]) > ce_from_fat(f->when);
        }
        say(c, "  ", c->full, !skip ? "\n" : there ? ": left as it is\n" : ": only over an old one\n");
        if (!c->program[0] && is_exe(c->full)) memcpy(c->program, c->full, sizeof c->program);
        if (skip) return true;
        make_folders(c->full);
        if (there) ce_SetFileAttributesW(P(c->full), 0x80);
        f->h = ce_CreateFileW(P(c->full), CE_WRITE_ACCESS, 0, 0, 2, 0x80, 0);
        if (f->h == ~0u) { f->h = 0; return bad(c, "the file cannot be written"); }
        if (flags & REGISTER) plat_debug("    it is to register itself, and that is not done\n");
    }
    if (!f->h) return true;
    if (n && (!ce_WriteFile(f->h, P(p), n, P(&done), 0) || done != n)) return bad(c, "the card is full or cannot be written");
    if (f->got + n < f->size) return true;
    uint64_t when = ce_from_fat(f->when);
    if (f->when >> 16) ce_SetFileTime(f->h, 0, 0, P(&when));
    ce_CloseHandle(f->h);
    f->h = 0;
    return true;
}
static bool files(cab_t *c) {
    uint64_t left, need = 0;
    for (u32 i = 0; i < c->files; i++) { c->file[i].got = 0; if (is_program(&c->file[i])) need += c->file[i].size; }
    if (ce_GetDiskFreeSpaceExW(0, 0, 0, P(&left)) && left < need) return bad(c, "there is not enough room on the card");
    c->stop = false;
    bool ok = true;
    for (u32 i = 0; i < c->folders && ok; i++) ok = unpack(c, i, is_program, put);
    for (u32 i = 0; i < c->files && ok; i++) if (is_program(&c->file[i]) && !c->file[i].size) ok = put(c, &c->file[i], NULL, 0);
    for (u32 i = 0; i < c->files; i++) if (c->file[i].h) {      /* begun, and not whole */
        ce_CloseHandle(c->file[i].h);
        if (file_name(c, c->full, row(c, FILES, c->file[i].number))) ce_DeleteFileW(P(c->full));
    }
    return ok;
}

/* The shortcut c->full to c->other */
static bool link_to(cab_t *c) {
    bool space = false;
    for (const WCHAR *s = c->other; *s; s++) space |= *s == ' ';
    c->quoted[0] = 0;
    if (space) append(c->quoted, MAX_PATH + 2, u"\"");
    append(c->quoted, MAX_PATH + 2, c->other);
    if (space) append(c->quoted, MAX_PATH + 2, u"\"");
    make_folders(c->full);
    ce_DeleteFileW(P(c->full));
    const bool ok = ce_SHCreateShortcut(P(c->full), P(c->quoted));
    if (ok && !c->linked && is_exe(c->other)) { memcpy(c->program, c->other, sizeof c->program); c->linked = true; }
    say(c, ok ? "  shortcut " : "  no shortcut ", c->full, "\n");
    return ok;
}
static void links(cab_t *c) {
    if (!rows(c, LINKS) && c->xml.p) { read_xml(c, true); return; }
    u32 at = first(c, LINKS);
    for (u32 i = rows(c, LINKS); i-- && at + 12 <= c->head.n; at = next(c, LINKS, at)) {
        const u32 base = r16(&c->head, at + 4), to = r16(&c->head, at + 6), file = r16(&c->head, at + 8) ? row(c, FILES, to) : 0;
        WCHAR start[8] = u"%CE00%";
        start[3] = (WCHAR)('0' + base / 10 % 10);
        start[4] = (WCHAR)('0' + base % 10);
        if (base > 17 || !expand(c, c->full, MAX_PATH, base ? start : u"%InstallDir%") || !join(c, c->full, MAX_PATH, at + 12, r16(&c->head, at + 10))) continue;
        if (r16(&c->head, at + 8) ? !file || !file_name(c, c->other, file) : !folder_of(c, c->other, to)) continue;
        link_to(c);
    }
}

static void registry(cab_t *c) {
    enum { NO_CLOBBER = 2 };
    u32 at = first(c, KEYS), key, n = 0;
    for (u32 i = rows(c, KEYS); i-- && at + 12 <= c->head.n; at = next(c, KEYS, at)) {
        const u32 hive = row(c, HIVES, r16(&c->head, at + 2)), root = r16(&c->head, hive + 2), change = r16(&c->head, at + 4), flags = r32(&c->head, at + 6);
        const u32 name = at + 12, end = name + r16(&c->head, at + 10);
        if (!hive || root - 1 > 3 || end > c->head.n) continue;
        u32 data = name;
        while (data < end && c->head.p[data]) data++;
        if (data++ == end) continue;
        c->full[0] = 0;
        if (!join(c, c->full, MAX_PATH, hive + 8, r16(&c->head, hive + 6)) || ce_RegCreateKeyExW(0x80000000u + root - 1, P(c->full), 0, 0, 0, 0, 0, P(&key), 0)) continue;
        widen(c->other, MAX_PATH, &c->head, name, end - name);
        if (!(flags & NO_CLOBBER && !ce_RegQueryValueExW(key, P(c->other), 0, 0, 0, 0))) {
            u32 type = flags & 0x10000 ? flags & 1 ? REG_DWORD : REG_MULTI_SZ : flags & 1 ? REG_BINARY : REG_SZ;
            u32 bytes = end - data;
            const void *from = c->head.p + data;
            if (type == REG_SZ || type == REG_MULTI_SZ) {
                const u32 cap = 2 * (end - data) + 4 * MAX_PATH;                    /* with what stands for %CE1% */
                WCHAR *all = plat_alloc(cap * 2, 8), *one = plat_alloc(cap * 2, 8);
                u32 k = 0;
                for (u32 s = data; all && one && s < end; ) {
                    u32 m = 0;
                    while (s + m < end && c->head.p[s + m]) m++;
                    widen(one, cap, &c->head, s, m);
                    if (!change || !expand(c, all + k, cap - k - 1, one)) { if (k + m + 2 > cap) break; memcpy(all + k, one, (m + 1) * 2); }
                    k += ce_wide_length(all + k) + 1;
                    s += m + 1;
                    if (type == REG_SZ || !m) break;
                }
                if (all && one) {
                    if (!k || (type == REG_MULTI_SZ && (k < 2 || all[k - 2]))) all[k++] = 0;
                    n += !ce_RegSetValueExW(key, P(c->other), 0, type, P(all), k * 2);
                }
                if (one) plat_free(one);
                if (all) plat_free(all);
            } else if (type == REG_BINARY || bytes >= 4) n += !ce_RegSetValueExW(key, P(c->other), 0, type, P(from), type == REG_DWORD ? 4 : bytes);
        }
        ce_RegCloseKey(key);
    }
    if (n) { char s[48]; snprintf(s, sizeof s, "  %lu values in the registry\n", (unsigned long)n); plat_debug(s); }
}

/* ---- all of it ---- */

static const char *processor(u32 n) {           /* NULL: an ARM, or any */
    return n == 103 || n == 104 || (n >= 10003 && n <= 10005) ? "it is for an SH3 or SH4 processor" : n == 4000 ? "it is for a MIPS processor" :
           n == 386 || n == 486 || n == 586 ? "it is for an x86 processor" : n > 600 && n < 822 ? "it is for a PowerPC processor" : n == 21064 ? "it is for an Alpha processor" : NULL;
}
static bool install(cab_t *c, const WCHAR *name) {
    if (!open_cab(c)) return false;
    for (u32 i = 0; i < c->folders; i++) if (!unpack(c, i, is_table, keep)) return false;
    if (c->head.n < 100 || memcmp(c->head.p, "MSCE", 4)) return bad(c, "the CAB is not one of a Windows CE program");
    const char *other = processor(r32(&c->head, 20));
    if (other) return bad(c, other);
    widen(c->app, MAX_PATH / 2, &c->head, r16(&c->head, 88), r16(&c->head, 90));
    if (c->app[0]) append(c->app, MAX_PATH, u" ");
    widen(c->text, MAX_PATH / 2, &c->head, r16(&c->head, 84), r16(&c->head, 86));
    append(c->app, MAX_PATH, c->text);
    say(c, "installing ", c->app, "\n");
    if (c->xml.p) read_xml(c, false);
    /* NAME.000 does not say which it is: the first one for programs, else the first */
    for (u32 again = 0; again < 2 && !c->install[0]; again++) {
        u32 at = first(c, DIRS);
        for (u32 i = rows(c, DIRS); i-- && !c->install[0] && at + 4 <= c->head.n; at = next(c, DIRS, at))
            if (folder_of(c, c->full, r16(&c->head, at)) && (again || !ce_wide_compare(c->full, u"\\Program Files\\", 15))) memcpy(c->install, c->full, sizeof c->install);
    }
    if (!files(c)) return false;
    links(c);
    registry(c);
    for (u32 i = 0; i < c->files; i++) if (c->file[i].number == SETUP_DLL) plat_debug("  it has a setup DLL, which is not run: something may be missing\n");
    u32 key, one = 1;
    if (append(memcpy(c->text, u"Software\\Apps\\", 30), MAX_PATH, c->app) && !ce_RegCreateKeyExW((u32)HKLM, P(c->text), 0, 0, 0, 0, 0, P(&key), 0)) {
        ce_RegSetValueExW(key, P(u"Instl"), 0, REG_DWORD, P(&one), 4);
        ce_RegSetValueExW(key, P(u"InstallDir"), 0, REG_SZ, P(c->install), ce_wide_length(c->install) * 2 + 2);
        ce_RegSetValueExW(key, P(u"CabFile"), 0, REG_SZ, P(name), ce_wide_length(name) * 2 + 2);
        ce_RegCloseKey(key);
    }
    say(c, "installed in ", c->install, "\n");
    if (c->program[0]) say(c, "to start it: run \"", c->program, "\"\n");
    return true;
}
bool ce_install(const WCHAR *name) {
    ce_nobody_init();
    cab_t *c = plat_alloc(sizeof *c, 8);
    if (!c) { plat_debug("cannot install: no memory\n"); return false; }
    memset(c, 0, sizeof *c);
    c->h = ce_CreateFileW(P(name), (u32)CE_READ_ACCESS, 1, 0, 3, 0, 0);
    bool ok = c->h != ~0u;
    if (ok) {
        c->size = ce_GetFileSize(c->h, 0);
        ok = install(c, name);
        ce_CloseHandle(c->h);
    } else bad(c, "the CAB cannot be opened");
    ce_registry_end();
    ce_handles_close();
    if (c->xml.p) plat_free(c->xml.p);
    if (c->head.p) plat_free(c->head.p);
    if (c->file) plat_free(c->file);
    if (c->list.p) plat_free(c->list.p);
    plat_free(c);
    return ok;
}
