/*
 * pico-pxa: wininet.dll: addresses (RFC 3986, as wininet takes them apart), dates, cookies.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "inet.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
enum { ICU_ESCAPE = (int)0x80000000, ICU_NO_ENCODE = 0x20000000, ICU_DECODE = 0x10000000, ICU_NO_META = 0x08000000, ICU_SPACES_ONLY = 0x04000000, ICU_BROWSER_MODE = 0x02000000, ICU_PERCENT = 0x1000 };

/* ---- taking an address apart ---- */

static const struct { const char *name; uint16_t port; } schemes[] = { { "ftp", 21 }, { "gopher", 70 }, { "http", 80 }, { "https", 443 }, { "file", 0 }, { "news", 0 }, { "mailto", 0 }, { "socks", 1080 },
                                                                     { "javascript", 0 }, { "vbscript", 0 }, { "res", 0 } };
enum { N_SCHEMES = sizeof schemes / sizeof *schemes };

static u32 get(const void *s, bool wide, u32 i) { return wide ? ((const WCHAR *)s)[i] : ((const uint8_t *)s)[i]; }
static bool letter(u32 c) { return (c | 32) - 'a' < 26; }
static bool digit(u32 c) { return c - '0' < 10; }

bool url_split(const void *s, u32 n, bool wide, url_t *u) {
    u32 i = 0, end = n;
#define AT(i) get(s, wide, i)
    *u = (url_t){ .scheme = SCHEME_UNKNOWN };
    while (i < n && (letter(AT(i)) || (i && (digit(AT(i)) || AT(i) == '+' || AT(i) == '-' || AT(i) == '.')))) i++;
    if (!i || i == n || AT(i) != ':') return false;
    u->name = (piece_t){ 0, i };
    for (int k = 0; k < N_SCHEMES; k++) {
        u32 j = 0;
        while (j < i && (AT(j) | 32) == (uint8_t)schemes[k].name[j]) j++;
        if (j == i && !schemes[k].name[j]) { u->scheme = k + SCHEME_FTP; u->port = schemes[k].port; }
    }
    i++;
    if (i + 1 < n && AT(i) == '/' && AT(i + 1) == '/') {
        u32 stop = i += 2, sign = ~0u;
        while (stop < n && AT(stop) != '/' && AT(stop) != '?' && AT(stop) != '#' && !(AT(stop) == '\\' && u->scheme == SCHEME_HTTP)) { if (AT(stop) == '@') sign = stop; stop++; }
        if (u->scheme == SCHEME_FILE) stop = i;         /* file:///x and file://x: all of it is the path */
        else if (sign != ~0u) {
            u32 colon = i;
            while (colon < sign && AT(colon) != ':') colon++;
            u->user = (piece_t){ i, colon - i };
            if (colon < sign) u->password = (piece_t){ colon + 1, sign - colon - 1 };
            i = sign + 1;
        }
        u32 colon = stop;
        while (colon > i && digit(AT(colon - 1))) colon--;
        if (colon > i && AT(colon - 1) == ':') {
            u32 port = 0;
            for (u32 k = colon; k < stop; k++) if ((port = port * 10 + AT(k) - '0') > 65535) return false;
            if (colon < stop) u->port = port;
            colon--;
        } else colon = stop;
        for (u32 k = i; k < colon; k++) if (AT(k) == ':' && AT(i) != '[') return false;
        u->host = (piece_t){ i, colon - i };
        if (!u->host.n && u->scheme != SCHEME_FILE) return false;
        i = stop;
    } else if (u->scheme >= SCHEME_FTP && u->scheme <= SCHEME_HTTPS) return false;
    for (u32 k = i; k < n; k++) if (AT(k) == '?' || AT(k) == '#') { end = k; break; }
    u->path = (piece_t){ i, end - i };
    u->extra = (piece_t){ end, n - end };
    return true;
#undef AT
}
char *url_piece(const char *s, piece_t p) {
    char *t = plat_alloc(p.n + 1, 4);
    if (t) { memcpy(t, s + p.at, p.n); t[p.n] = 0; }
    return t;
}

/* ---- the characters ---- */

static int hex(u32 c) { return digit(c) ? (int)c - '0' : (c | 32) - 'a' < 6 ? (int)(c | 32) - 'a' + 10 : -1; }
char *url_plain(char *s) {
    char *q = s;
    for (const char *p = s; p && *p; p++) if (*p == '%' && hex((uint8_t)p[1]) >= 0 && hex((uint8_t)p[2]) >= 0) { *q++ = (char)(hex((uint8_t)p[1]) << 4 | hex((uint8_t)p[2])); p += 2; } else *q++ = *p;
    if (s) *q = 0;
    return s;
}
static void put(buf_t *b, const char *s, u32 n, u32 flags, bool extra) {
    for (u32 i = 0; i < n; i++) {
        const uint8_t c = (uint8_t)s[i];
        const bool code = c == '%' && i + 2 < n && hex((uint8_t)s[i + 1]) >= 0 && hex((uint8_t)s[i + 2]) >= 0;
        char t[4];
        const bool bad = flags & ICU_NO_ENCODE ? false : flags & ICU_SPACES_ONLY ? c == ' ' : c <= ' ' || c >= 0x7f || strchr("\"<>{}|\\^`", c) || (c == '%' && flags & ICU_PERCENT && !code);
        if (bad && !(extra && flags & ICU_BROWSER_MODE)) { snprintf(t, sizeof t, "%%%02X", c); buf_add(b, t, 3); }
        else buf_add(b, &c, 1);
    }
}
/* "/a/./b/../c" is "/a/c" */
static void no_dots(char *path) {
    char *q = path;
    const char *p = path;
    if (*p != '/') return;
    while (*p) {                                /* p is at a / */
        u32 n = 1;
        while (p[n] && p[n] != '/') n++;
        const bool last = !p[n];
        if (n == 2 && p[1] == '.') { if (last) *q++ = '/'; }
        else if (n == 3 && p[1] == '.' && p[2] == '.') { while (q > path && *--q != '/') { } if (last) *q++ = '/'; }
        else { memmove(q, p, n); q += n; }
        p += n;
    }
    if (q == path) *q++ = '/';
    *q = 0;
}
char *url_join(const char *base, const char *s, u32 flags) {
    url_t u = { 0 }, b = { 0 };
    buf_t to = { 0 }, path = { 0 }, extra = { 0 };
    while (*s && (uint8_t)*s <= ' ') s++;
    u32 n = strlen(s);
    while (n && (uint8_t)s[n - 1] <= ' ') n--;
    const bool whole = url_split(s, n, false, &u);
    if (!whole && u.name.n && u.scheme >= SCHEME_FTP) return NULL;
    if (whole && (u.scheme == SCHEME_UNKNOWN || u.scheme > SCHEME_FILE)) { put(&to, s, n, flags | ICU_NO_ENCODE, false); goto done; }        /* mailto: and the like stay */
    const char *from = whole ? s : base;
    if (whole) {
        buf_add(&path, s + u.path.at, u.path.n);
        buf_add(&extra, s + u.extra.at, u.extra.n);
    } else {
        if (!base || !url_split(base, strlen(base), false, &b)) return NULL;
        if (n > 1 && (s[0] == '/' || s[0] == '\\') && (s[1] == '/' || s[1] == '\\')) {        /* //host/path */
            buf_add(&path, base, b.name.n + 1);
            buf_add(&path, s, n);
            char *t = path.short_of ? NULL : url_join(NULL, path.at, flags);
            buf_free(&path);
            return t;
        }
        u32 end = 0, keep = b.path.n, k = 0;
        while (end < n && s[end] != '?' && s[end] != '#') end++;
        u = b;
        if (end && (s[0] == '/' || s[0] == '\\')) keep = 0;
        else if (end) while (keep && base[b.path.at + keep - 1] != '/') keep--;
        buf_add(&path, base + b.path.at, keep);
        if (end && !path.n && s[0] != '/' && s[0] != '\\') buf_text(&path, "/");
        buf_add(&path, s, end);
        if (!end && (!n || s[0] == '#')) while (k < b.extra.n && (!n || base[b.extra.at + k] != '#')) k++;      /* the same with another place in it: its ? stays */
        buf_add(&extra, base + b.extra.at, k);
        buf_add(&extra, s + end, n - end);
    }
    if (path.short_of || extra.short_of) goto done;
    for (u32 i = 0; i < path.n; i++) if (path.at[i] == '\\') path.at[i] = '/';
    if (!path.n) buf_text(&path, "/");
    if (path.at && !(flags & ICU_NO_META)) no_dots(path.at);
    for (u32 i = 0; i < u.name.n; i++) { char c = (char)(from[u.name.at + i] | 32); buf_add(&to, &c, 1); }
    buf_text(&to, "://");
    if (u.user.n) { buf_add(&to, from + u.user.at, u.user.n); if (u.password.n) { buf_text(&to, ":"); buf_add(&to, from + u.password.at, u.password.n); } buf_text(&to, "@"); }
    buf_add(&to, from + u.host.at, u.host.n);
    if (u.scheme < SCHEME_FILE && u.port != schemes[u.scheme - SCHEME_FTP].port) { char t[8]; snprintf(t, sizeof t, ":%u", (unsigned)u.port); buf_text(&to, t); }
    if (path.at) put(&to, path.at, strlen(path.at), flags, false);
    if (extra.n) put(&to, extra.at, extra.n, flags, true);
done:
    if (to.short_of || path.short_of || extra.short_of) buf_free(&to);
    buf_free(&path);
    buf_free(&extra);
    if (to.at && flags & ICU_DECODE) url_plain(to.at);
    return to.at;
}

/* ---- the program's side ---- */

enum { ICU_USERNAME = 0x40000000 };
typedef struct { u32 bytes, name, n_name; int scheme; u32 host, n_host; uint16_t port, pad; u32 user, n_user, password, n_password, path, n_path, extra, n_extra; } components_t;
_Static_assert(sizeof(components_t) == 60, "URL_COMPONENTS");

/* A part of the address: a copy where there is room for it, else where it is */
static u32 part(u32 url, bool wide, piece_t p, u32 *to, u32 *n, u32 flags) {
    const u32 bytes = wide ? 2 : 1;
    if (!*to) { if (*n) { *to = p.n ? url + p.at * bytes : 0; *n = p.n; if (!p.n) *to = url + p.at * bytes; } return 0; }
    if (*n <= p.n) { *n = p.n + 1; return ERROR_INSUFFICIENT_BUFFER; }
    const void *s = G(void, url);
    void *q = G(void, *to);
    u32 k = 0;
    for (u32 i = 0; i < p.n; i++, k++) {
        u32 c = get(s, wide, p.at + i);
        if (flags & (ICU_DECODE | ICU_ESCAPE) && c == '%' && i + 2 < p.n && hex(get(s, wide, p.at + i + 1)) >= 0 && hex(get(s, wide, p.at + i + 2)) >= 0) {
            c = (u32)(hex(get(s, wide, p.at + i + 1)) << 4 | hex(get(s, wide, p.at + i + 2)));
            i += 2;
        }
        if (wide) ((WCHAR *)q)[k] = (WCHAR)c; else ((char *)q)[k] = (char)c;
    }
    if (wide) ((WCHAR *)q)[k] = 0; else ((char *)q)[k] = 0;
    *n = k;
    return 0;
}
static u32 crack(u32 url, u32 n, u32 flags, u32 to, bool wide) {
    components_t *c = G(components_t, to);
    url_t u;
    if (!url || !to || c->bytes != sizeof *c) return inet_no(ERROR_INVALID_PARAMETER);
    const void *s = G(void, url);
    if (!n) while (get(s, wide, n)) n++;
    if (!url_split(s, n, wide, &u)) return inet_no(u.name.n ? INET_INVALID_URL : INET_UNRECOGNIZED_SCHEME);
    if (!c->extra && !c->n_extra) u.path.n += u.extra.n;        /* then it is a part of the path */
    c->scheme = u.scheme;
    c->port = (uint16_t)u.port;
    u32 e = part(url, wide, u.name, &c->name, &c->n_name, 0);
    u32 more = part(url, wide, u.host, &c->host, &c->n_host, 0);
    more |= part(url, wide, u.user, &c->user, &c->n_user, flags);
    more |= part(url, wide, u.password, &c->password, &c->n_password, flags);
    more |= part(url, wide, u.path, &c->path, &c->n_path, flags);
    more |= part(url, wide, u.extra, &c->extra, &c->n_extra, flags);
    return e | more ? inet_no(ERROR_INSUFFICIENT_BUFFER) : 1;
}
u32 ce_InternetCrackUrlA(u32 url, u32 n, u32 flags, u32 to) { return crack(url, n, flags, to, false); }
u32 ce_InternetCrackUrlW(u32 url, u32 n, u32 flags, u32 to) { return crack(url, n, flags, to, true); }

static bool more(buf_t *b, u32 p, u32 n, bool wide, u32 flags) {
    char *s = p ? inet_text_n(p, n ? n : ~0u, wide) : NULL;
    if (s) { put(b, s, strlen(s), flags & ICU_ESCAPE ? 0 : ICU_NO_ENCODE, false); plat_free(s); }
    return s != NULL;
}
static u32 create(u32 from, u32 flags, u32 to, u32 length, bool wide) {
    const components_t *c = G(const components_t, from);
    buf_t b = { 0 };
    if (!from || !length || c->bytes != sizeof *c) return inet_no(ERROR_INVALID_PARAMETER);
    int scheme = c->scheme;
    if (c->name) {
        more(&b, c->name, c->n_name, wide, 0);
        scheme = SCHEME_UNKNOWN;
        for (int k = 0; k < N_SCHEMES; k++) if (b.at && !strcasecmp(b.at, schemes[k].name)) scheme = k + SCHEME_FTP;
    } else {
        if (scheme < SCHEME_FTP) scheme = SCHEME_HTTP;
        if (scheme > N_SCHEMES) { buf_free(&b); return inet_no(ERROR_INVALID_PARAMETER); }
        buf_text(&b, schemes[scheme - 1].name);
    }
    buf_text(&b, scheme < SCHEME_FTP || (scheme > SCHEME_FILE && scheme != 8) ? ":" : "://");
    if (c->user) { more(&b, c->user, c->n_user, wide, 0); if (c->password) { buf_text(&b, ":"); more(&b, c->password, c->n_password, wide, 0); } buf_text(&b, "@"); }
    if (c->host) {
        more(&b, c->host, c->n_host, wide, 0);
        if (c->port && !(scheme >= SCHEME_FTP && schemes[scheme - 1].port == c->port)) { char t[8]; snprintf(t, sizeof t, ":%u", c->port); buf_text(&b, t); }
    }
    if (c->path) { if (c->host && get(G(void, c->path), wide, 0) != '/') buf_text(&b, "/"); more(&b, c->path, c->n_path, wide, flags); }
    if (c->extra) more(&b, c->extra, c->n_extra, wide, flags);
    u32 done = b.short_of ? inet_no(ERROR_NOT_ENOUGH_MEMORY) : inet_give(b.at, b.n, to, length, wide, false);
    buf_free(&b);
    return done;
}
u32 ce_InternetCreateUrlA(u32 from, u32 flags, u32 to, u32 length) { return create(from, flags, to, length, false); }
u32 ce_InternetCreateUrlW(u32 from, u32 flags, u32 to, u32 length) { return create(from, flags, to, length, true); }

static u32 combine(u32 base, u32 url, u32 to, u32 length, u32 flags, bool wide) {
    if (!url || !length) return inet_no(ERROR_INVALID_PARAMETER);
    char *b = inet_text(base, wide), *s = inet_text(url, wide), *t = s ? url_join(b, s, flags) : NULL;
    const u32 done = t ? inet_give(t, strlen(t), to, length, wide, false) : inet_no(INET_INVALID_URL);
    inet_set(&b, NULL);
    inet_set(&s, NULL);
    inet_set(&t, NULL);
    return done;
}
u32 ce_InternetCombineUrlA(u32 base, u32 url, u32 to, u32 length, u32 flags) { return combine(base, url, to, length, flags, false); }
u32 ce_InternetCombineUrlW(u32 base, u32 url, u32 to, u32 length, u32 flags) { return combine(base, url, to, length, flags, true); }
u32 ce_InternetCanonicalizeUrlA(u32 url, u32 to, u32 length, u32 flags) { return combine(0, url, to, length, flags, false); }
u32 ce_InternetCanonicalizeUrlW(u32 url, u32 to, u32 length, u32 flags) { return combine(0, url, to, length, flags, true); }

/* ---- dates ---- */

static const char days[] = "SunMonTueWedThuFriSat", months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
static int name_in(const char *list, const char *s) { for (int i = 0; list[i * 3]; i++) if (!strncasecmp(list + i * 3, s, 3)) return i; return -1; }

/* "Sun, 06 Nov 1994 08:49:37 GMT", "Sunday, 06-Nov-94 08:49:37 GMT", "Sun Nov  6 08:49:37 1994" */
bool date_read(const char *s, date_t *d) {
    int day = -1, month = -1, year = -1, clock[3] = { 0, 0, 0 };
    bool timed = false;
    while (*s) {
        if (letter((uint8_t)*s)) {
            u32 n = 0;
            while (letter((uint8_t)s[n])) n++;
            if (n >= 3 && month < 0 && name_in(months, s) >= 0 && name_in(days, s) < 0) month = name_in(months, s);
            s += n;
        } else if (digit((uint8_t)*s)) {
            char *end;
            long v = strtol(s, &end, 10);
            if (*end == ':' && !timed) {
                timed = true;
                clock[0] = (int)v;
                for (int i = 1; i < 3 && *end == ':'; i++) clock[i] = (int)strtol(end + 1, &end, 10);
            } else if (end - s <= 2 && day < 0) day = (int)v;
            else if (year < 0) year = (int)(end - s > 2 ? v : v < 70 ? v + 2000 : v + 1900);
            s = end;
        } else s++;
    }
    if (day < 1 || day > 31 || month < 0 || year < 1601 || year > 9999 || clock[0] > 23 || clock[1] > 59 || clock[2] > 60) return false;
    *d = (date_t){ .year = (uint16_t)year, .month = (uint16_t)(month + 1), .day = (uint16_t)day, .hour = (uint16_t)clock[0], .minute = (uint16_t)clock[1], .second = (uint16_t)(clock[2] > 59 ? 59 : clock[2]) };
    u32 t[2];                                   /* its day of the week */
    return ce_SystemTimeToFileTime((u32)(uintptr_t)d, (u32)(uintptr_t)t) && ce_FileTimeToSystemTime((u32)(uintptr_t)t, (u32)(uintptr_t)d);
}
void date_write(const date_t *d, char to[40]) {
    snprintf(to, 40, "%.3s, %02u %.3s %04u %02u:%02u:%02u GMT", days + d->weekday % 7 * 3, d->day % 100, months + (d->month - 1u) % 12 * 3, d->year % 10000, d->hour % 100, d->minute % 100, d->second % 100);
}
uint64_t date_ticks(const date_t *d) {
    u32 t[2];
    return ce_SystemTimeToFileTime((u32)(uintptr_t)d, (u32)(uintptr_t)t) ? (uint64_t)t[1] << 32 | t[0] : 0;
}
void ce_GetSystemTime(u32 to);
uint64_t date_now(void) { date_t d; ce_GetSystemTime((u32)(uintptr_t)&d); return date_ticks(&d); }

static u32 time_out(u32 from, u32 to, u32 bytes, bool wide) {
    char s[40];
    if (!from || !to || bytes < (wide ? 60u : 30u)) return inet_no(from && to ? ERROR_INSUFFICIENT_BUFFER : ERROR_INVALID_PARAMETER);
    date_write(G(const date_t, from), s);
    u32 room = bytes;
    return inet_give(s, strlen(s), to, (u32)(uintptr_t)&room, wide, true);
}
u32 ce_InternetTimeFromSystemTimeA(u32 from, u32 rfc, u32 to, u32 bytes) { (void)rfc; return time_out(from, to, bytes, false); }
u32 ce_InternetTimeFromSystemTimeW(u32 from, u32 rfc, u32 to, u32 bytes) { (void)rfc; return time_out(from, to, bytes, true); }
u32 ce_InternetTimeFromSystemTime(u32 from, u32 rfc, u32 to, u32 bytes) { (void)rfc; return time_out(from, to, bytes, false); }
static u32 time_in(u32 from, u32 to, bool wide) {
    char *s = inet_text(from, wide);
    date_t d;
    const bool well = s && to && date_read(s, &d);
    inet_set(&s, NULL);
    if (!well) return inet_no(ERROR_INVALID_PARAMETER);
    *G(date_t, to) = d;
    return 1;
}
u32 ce_InternetTimeToSystemTimeA(u32 from, u32 to, u32 reserved) { (void)reserved; return time_in(from, to, false); }
u32 ce_InternetTimeToSystemTimeW(u32 from, u32 to, u32 reserved) { (void)reserved; return time_in(from, to, true); }
u32 ce_InternetTimeToSystemTime(u32 from, u32 to, u32 reserved) { (void)reserved; return time_in(from, to, false); }

/* ---- cookies: as long as the program runs (RFC 6265) ---- */

typedef struct cookie { struct cookie *next; char *name, *value, *host, *path; bool alone, secure; uint64_t until; } cookie_t;       /* alone: this host only; until: 0: the end */
static cookie_t *cookies CE_COLD_BSS;
enum { MANY = 100 };

static void forget(cookie_t **c) {
    cookie_t *old = *c;
    *c = old->next;
    inet_set(&old->name, NULL);
    inet_set(&old->value, NULL);
    inet_set(&old->host, NULL);
    inet_set(&old->path, NULL);
    plat_free(old);
}
void ce_cookies_end(void) { cookies = NULL; }   /* the memory goes with the program's */

static bool in_domain(const char *host, const char *domain) {
    const u32 h = strlen(host), d = strlen(domain);
    return h >= d && !strcasecmp(host + h - d, domain) && (h == d || (host[h - d - 1] == '.' && !digit((uint8_t)host[h - 1])));
}
static bool in_path(const char *path, const char *of) {
    const u32 n = strlen(of);
    return !strncmp(path, of, n) && (!path[n] || path[n] == '/' || path[n] == '?' || (n && of[n - 1] == '/'));
}
static char *piece(const char *from, const char *to) {          /* without the spaces around it */
    while (from < to && (uint8_t)*from <= ' ') from++;
    while (to > from && (uint8_t)to[-1] <= ' ') to--;
    return url_piece(from, (piece_t){ 0, (u32)(to - from) });
}
static const char *until(const char *s, char c) { while (*s && *s != c) s++; return s; }
void cookie_set(const char *host, const char *path, const char *text) {
    const char *end = until(text, ';'), *eq = until(text, '=');
    if (eq >= end) return;
    cookie_t *c = plat_alloc(sizeof *c, 8);
    if (!c) return;
    *c = (cookie_t){ .name = piece(text, eq), .value = piece(eq + 1, end), .host = inet_copy(host), .alone = true };
    const char *slash = strrchr(path, '/'), *q = strchr(path, '?');
    if (q && slash > q) { slash = q; while (slash > path && *slash != '/') slash--; }
    c->path = slash && slash != path ? piece(path, slash) : inet_copy("/");
    bool wrong = false, aged = false;
    while (*end) {
        const char *from = end + 1;
        end = until(from, ';');
        const char *is = until(from, '=');
        char *key = piece(from, is < end ? is : end), *value = is < end ? piece(is + 1, end) : inet_copy("");
        date_t d;
        if (key && value) {
            if (!strcasecmp(key, "domain") && *value) {
                const char *v = value + (*value == '.');
                if (!in_domain(host, v) || (!strchr(v, '.') && strcasecmp(host, v))) wrong = true;
                else { inet_set(&c->host, inet_copy(v)); c->alone = false; }
            }
            if (!strcasecmp(key, "path") && *value == '/') inet_set(&c->path, inet_copy(value));
            if (!strcasecmp(key, "secure")) c->secure = true;
            if (!strcasecmp(key, "max-age")) { const long s = strtol(value, NULL, 10); c->until = s > 0 ? date_now() + (uint64_t)s * 10000000u : 1; aged = true; }
            if (!strcasecmp(key, "expires") && !aged && date_read(value, &d)) c->until = date_ticks(&d);
        }
        inet_set(&key, NULL);
        inet_set(&value, NULL);
    }
    if (!c->name || !c->value || !c->host || !c->path || !*c->name) wrong = true;
    c->next = cookies;
    cookies = c;
    if (wrong) { forget(&cookies); return; }
    u32 n = 0;
    for (cookie_t **p = &cookies->next; *p; ) if (++n >= MANY || (!strcmp((*p)->name, c->name) && !strcasecmp((*p)->host, c->host) && !strcmp((*p)->path, c->path))) forget(p); else p = &(*p)->next;
    if (c->until && c->until <= date_now()) forget(&cookies);
}
void cookies_for(const char *host, const char *path, bool secure, buf_t *to) {
    for (cookie_t **p = &cookies; *p; ) {
        cookie_t *c = *p;
        if (c->until && c->until <= date_now()) { forget(p); continue; }
        p = &c->next;
        if ((c->alone ? strcasecmp(host, c->host) != 0 : !in_domain(host, c->host)) || !in_path(path, c->path) || (c->secure && !secure)) continue;
        if (to->n) buf_text(to, "; ");
        buf_text(to, c->name);
        buf_text(to, "=");
        buf_text(to, c->value);
    }
}
static u32 cookie(u32 url, u32 name, u32 data, u32 to, u32 length, bool wide, bool set) {
    char *s = inet_text(url, wide), *key = inet_text(name, wide), *value = set ? inet_text(data, wide) : NULL, *host = NULL, *path = NULL;
    url_t u;
    u32 done;
    if (s && url_split(s, strlen(s), false, &u)) { host = url_piece(s, u.host); path = u.path.n ? url_piece(s, u.path) : inet_copy("/"); }
    if (!host || !path) done = inet_no(s ? INET_INVALID_URL : ERROR_INVALID_PARAMETER);
    else if (set) {
        buf_t b = { 0 };
        if (key) { buf_text(&b, key); buf_text(&b, "="); }
        if (value) buf_text(&b, value);
        if (b.at) cookie_set(host, path, b.at);
        buf_free(&b);
        done = value ? 1 : inet_no(ERROR_INVALID_PARAMETER);
    } else {
        buf_t b = { 0 };
        cookies_for(host, path, u.scheme == SCHEME_HTTPS, &b);
        if (key && *key && b.n) {               /* one of them */
            const char *p = b.at;
            const u32 n = strlen(key);
            while (*p && !(!strncmp(p, key, n) && p[n] == '=')) { p = until(p, ';'); while (*p == ';' || *p == ' ') p++; }
            char *one = *p ? piece(p, until(p, ';')) : NULL;
            b.n = 0;
            if (one) { buf_text(&b, one); plat_free(one); }
        }
        done = !b.n ? inet_no(ERROR_NO_MORE_ITEMS) : inet_give(b.at, b.n, to, length, wide, false);
        buf_free(&b);
    }
    inet_set(&s, NULL);
    inet_set(&key, NULL);
    inet_set(&value, NULL);
    inet_set(&host, NULL);
    inet_set(&path, NULL);
    return done;
}
u32 ce_InternetSetCookieA(u32 url, u32 name, u32 data) { return cookie(url, name, data, 0, 0, false, true); }
u32 ce_InternetSetCookieW(u32 url, u32 name, u32 data) { return cookie(url, name, data, 0, 0, true, true); }
u32 ce_InternetGetCookieA(u32 url, u32 name, u32 to, u32 length) { return cookie(url, name, 0, to, length, false, false); }
u32 ce_InternetGetCookieW(u32 url, u32 name, u32 to, u32 length) { return cookie(url, name, 0, to, length, true, false); }
