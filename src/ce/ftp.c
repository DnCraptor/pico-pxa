/*
 * pico-pxa: wininet.dll: FTP (RFC 959, and SIZE of 3659) for programs of Windows CE. Data streams go out only: PASV.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "inet.h"

/* ---- commands ---- */

/* The server's next word: "220-..." up to "220 ..."; 0 or the error */
static u32 answer(inet_t *c, u32 *code) {
    buf_t all = { 0 };
    char first[4] = "";
    for (u32 line = 0;; line = all.n) {
        const u32 e = inet_line(c, c->link, &all, line + 4096);
        if (e) { buf_free(&all); return e; }
        const char *s = all.at + line;
        if (!line) { *code = strtoul(s, NULL, 10); if (*code < 100 || *code > 999) { buf_free(&all); return HTTP_INVALID_RESPONSE; } memcpy(first, s, 3); }
        if (!strncmp(s, first, 3) && s[3] != '-') break;
    }
    inet_said(all.at, all.n);
    buf_free(&all);
    return 0;
}
static u32 command(inet_t *c, u32 *code, const char *verb, const char *what) {
    buf_t b = { 0 };
    u32 e;
    *code = 0;
    if (!c->link) return INET_ABORTED;
    if (c->transfer) return FTP_IN_PROGRESS;
    if (c->owed) { c->owed = false; if ((e = answer(c, code))) return e; }
    buf_text(&b, verb);
    if (what) { if (*verb) buf_text(&b, " "); buf_text(&b, what); }
    if (b.short_of) { buf_free(&b); return ERROR_NOT_ENOUGH_MEMORY; }
    b.n = strcspn(b.at, "\r\n");                /* one command, not two */
    buf_text(&b, "\r\n");
    e = inet_send(c, c->link, b.at, b.n);
    buf_free(&b);
    return e ? e : answer(c, code);
}
static u32 simple(inet_t *c, const char *verb, const char *what, u32 well) {    /* well: the answer's first digit */
    u32 code, e = command(c, &code, verb, what);
    return e ? e : code / 100 == well ? 0 : INET_EXTENDED_ERROR;
}
u32 ftp_log_in(inet_t *c) {
    u32 code, e = inet_dial(c, c->host, 0, c->port, &c->link);
    const bool nobody = !c->user || !*c->user;
    if (!e) e = answer(c, &code);
    if (!e && code / 100 != 2) e = INET_EXTENDED_ERROR;
    if (!e) e = command(c, &code, "USER", nobody ? "anonymous" : c->user);
    if (!e && code == 331) e = command(c, &code, "PASS", c->password ? c->password : nobody ? "guest@" : "");
    if (!e && code / 100 != 2) e = code / 100 == 5 ? INET_LOGIN_FAILURE : INET_EXTENDED_ERROR;
    return e;
}
void ftp_quit(inet_t *c) { if (c->link && !c->transfer && c->link->stage == NET_OPEN) net_send(c->link, "QUIT\r\n", 6); }       /* the stream closes after it */
void ftp_transfer_ends(inet_t *f) {
    inet_t *c = f->up;
    if (c->transfer == f) c->transfer = NULL;
    if (f->link) { net_close(f->link); f->link = NULL; }
}
static u32 last_word(inet_t *c) {               /* on a transfer */
    u32 code;
    if (!c->owed) return 0;
    c->owed = false;
    const u32 e = answer(c, &code);
    return e ? e : code / 100 == 2 ? 0 : INET_EXTENDED_ERROR;
}
u32 ftp_written(inet_t *f) {
    inet_t *c = f->up;
    if (c->transfer != f) return 0;
    ftp_transfer_ends(f);
    return last_word(c);
}
/* A stream for data, and the command that uses it */
static u32 transfer(inet_t *c, const char *verb, const char *what, net_sock_t **link) {
    u32 code, e = command(c, &code, "PASV", NULL), v[6], k = 0;
    if (e) return e;
    if (code != 227) return FTP_DROPPED + 1;                    /* ERROR_FTP_NO_PASSIVE_MODE */
    char text[256];
    inet_last_said(text, sizeof text);
    for (const char *s = text + 3; *s && k < 6; ) if (*s >= '0' && *s <= '9') { char *end; v[k++] = strtoul(s, &end, 10); s = *end == ',' ? end + 1 : end; } else { k = 0; s++; }
    if (k < 6) return HTTP_INVALID_RESPONSE;
    if ((e = inet_dial(c, c->host, c->link->peer, (v[4] & 255) << 8 | (v[5] & 255), link))) return e;    /* its own address, whatever it says */
    e = command(c, &code, verb, what);
    if (!e && code / 100 == 2) { c->owed = false; return 0; }   /* it was that short */
    if (!e && code / 100 != 1) e = INET_EXTENDED_ERROR;
    if (e) { net_close(*link); *link = NULL; return e; }
    c->owed = true;
    return 0;
}
/* The whole of a list */
static u32 list_of(inet_t *c, const char *what, buf_t *to) {
    inet_t f = { .kind = INET_FTP_FILE, .up = c, .body = BODY_TO_THE_END, .receive_ms = c->receive_ms };
    u32 n, e = simple(c, "TYPE", "A", 2);
    if (!e) e = transfer(c, "LIST", what, &f.link);
    if (e) return e;
    while (!(e = body_ready(&f, true, &n)) && n) {
        const u32 at = to->n;
        static const char zeros[256];
        for (u32 k = n; k; ) { const u32 m = k < sizeof zeros ? k : sizeof zeros; buf_add(to, zeros, m); k -= m; }
        if (to->short_of) e = ERROR_NOT_ENOUGH_MEMORY;
        if (e || c->closed) break;
        body_take(&f, to->at + at, n);
    }
    if (f.link) net_close(f.link);
    if (c->closed) return INET_CANCELLED;
    n = last_word(c);
    return e ? e : n == INET_EXTENDED_ERROR ? 0 : n;            /* "no files" is said here, too */
}

/* ---- lists of files: as Unix's ls and as DOS's dir ---- */

typedef struct { bool folder; uint64_t size; date_t time; const char *name; u32 n; } entry_t;

static int month_of(const char *s) {
    static const char m[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    for (int i = 0; i < 12; i++) if (!strncasecmp(s, m + i * 3, 3) && s[3] == ' ') return i + 1;
    return 0;
}
static bool number(const char *s) { const u32 n = strspn(s, "0123456789"); return n && s[n] == ' '; }
static bool parse(const char *s, u32 n, entry_t *f) {           /* a line, that ends with \n or 0 */
    const char *end = s + n, *p = s, *before = NULL;
    *f = (entry_t){ 0 };
    if (*s >= '0' && *s <= '9') {               /* 11-12-04  03:45PM       <DIR>          name */
        static const char after[] = "-- :";
        u32 v[5];
        for (u32 i = 0; i < 5; i++) {
            char *stop;
            while (*p == ' ') p++;
            v[i] = strtoul(p, &stop, 10);
            if (stop == p || (after[i] && *stop != after[i])) return false;
            p = stop + (i < 4);
        }
        const u32 month = v[0], day = v[1], year = v[2], minute = v[4];
        u32 hour = v[3];
        if ((*p == 'A' || *p == 'P') && p[1] == 'M') { hour = hour % 12 + (*p == 'P' ? 12 : 0); p += 2; }        /* some servers count to 24 */
        f->time = (date_t){ .year = (uint16_t)(year < 70 ? year + 2000 : year < 100 ? year + 1900 : year), .month = (uint16_t)month, .day = (uint16_t)day, .hour = (uint16_t)hour, .minute = (uint16_t)minute };
        while (p < end && *p == ' ') p++;
        f->folder = !strncmp(p, "<DIR>", 5);
        if (!f->folder) f->size = strtoull(p, NULL, 10);
        while (p < end && *p != ' ') p++;
        while (p < end && *p == ' ') p++;
    } else {                                    /* -rw-r--r--   1 owner  group   1234 Nov 12 15:45 name */
        if (!strchr("-dlbcps", *s) || n < 20) return false;
        f->folder = *s == 'd';
        for (;; ) {
            while (p < end && *p != ' ') p++;
            while (p < end && *p == ' ') p++;
            if (p >= end) return false;
            const int month = month_of(p);
            const char *day = p + 4;
            while (*day == ' ') day++;
            if (month && before && number(before) && number(day)) {
                const char *when = day + strspn(day, "0123456789");
                while (*when == ' ') when++;
                const u32 k = strspn(when, "0123456789"), v = strtoul(when, NULL, 10);
                if (!k) return false;
                f->size = strtoull(before, NULL, 10);
                f->time = (date_t){ .year = (uint16_t)v, .month = (uint16_t)month, .day = (uint16_t)strtoul(day, NULL, 10) };
                p = when + k;
                if (*p == ':') {                /* of the last twelve months */
                    date_t now;
                    const uint64_t t = date_now();
                    ce_FileTimeToSystemTime((u32)(uintptr_t)&t, (u32)(uintptr_t)&now);
                    f->time.hour = (uint16_t)v;
                    f->time.minute = (uint16_t)strtoul(p + 1, NULL, 10);
                    f->time.year = now.year;
                    if (date_ticks(&f->time) > t + 864000000000u) f->time.year--;
                    p += 1 + strspn(p + 1, "0123456789");
                }
                if (*p == ' ') p++;
                break;
            }
            before = p;
        }
    }
    while (end > p && (end[-1] == '\n' || end[-1] == '\r')) end--;
    if (*s == 'l') for (const char *q = p; q + 4 <= end; q++) if (!memcmp(q, " -> ", 4)) { end = q; break; }
    f->name = p;
    f->n = (u32)(end - p);
    return f->n && !(f->n == 1 && *p == '.') && !(f->n == 2 && p[0] == '.' && p[1] == '.');
}
/* The next one of the list, of those that fit the mask (verb) */
static bool next_of(inet_t *l, entry_t *f) {
    while (l->memory.at && l->at < l->memory.n) {
        const char *s = l->memory.at + l->at, *end = strchr(s, '\n');
        const u32 n = end ? (u32)(end - s) + 1 : strlen(s);
        l->at += n ? n : 1;
        if (!n || !parse(s, n, f)) continue;
        if (!l->verb) return true;
        char *name = url_piece(f->name, (piece_t){ 0, f->n });
        WCHAR a[128], b[260];
        const bool fits = name && ce_to_utf16(a, 128, l->verb) != ~0u && ce_to_utf16(b, 260, name) != ~0u && ce_name_fits(a, b);
        inet_set(&name, NULL);
        if (fits) return true;
    }
    return false;
}
typedef struct { u32 attributes, times[6], high, low, object; union { WCHAR wide[260]; char bytes[260]; } name; } found_t;      /* CE's WIN32_FIND_DATA */
static u32 give(inet_t *l, u32 to, bool wide) {
    enum { DIRECTORY = 0x10, NORMAL = 0x80 };
    entry_t f;
    if (!next_of(l, &f)) return inet_no(ERROR_NO_MORE_FILES);
    if (!to) return 1;
    found_t *d = G(found_t, to);
    const uint64_t t = date_ticks(&f.time);
    memset(d, 0, wide ? sizeof *d : offsetof(found_t, name) + 260);
    d->attributes = f.folder ? DIRECTORY : NORMAL;
    for (u32 i = 0; i < 6; i++) d->times[i] = (u32)(i & 1 ? t >> 32 : t);
    d->high = (u32)(f.size >> 32);
    d->low = (u32)f.size;
    u32 room = 260;
    for (u32 n = f.n < 259 ? f.n : 259; n && !inet_give(f.name, n, to + offsetof(found_t, name), (u32)(uintptr_t)&room, wide, false); n--) room = 260;
    return 1;
}
static u32 find_job(u32 *a) {
    inet_t *l = (inet_t *)(uintptr_t)a[0];
    const char *what = (const char *)(uintptr_t)a[1];
    char *folder = NULL;
    const char *slash = what ? strrchr(what, '/') : NULL, *mask = slash ? slash + 1 : what;
    if (mask && strpbrk(mask, "*?")) {          /* not every server knows them: we look ourselves */
        if (strcmp(mask, "*") && strcmp(mask, "*.*")) inet_set(&l->verb, inet_copy(mask));
        if (slash) folder = url_piece(what, (piece_t){ 0, slash == what ? 1 : (u32)(slash - what) });
        what = folder;
    }
    u32 e = list_of(l->up, what && *what ? what : NULL, &l->memory);
    inet_set(&folder, NULL);
    if (!e && !give(l, a[2], a[3])) e = ERROR_NO_MORE_FILES;
    if (l->closed) return inet_no(INET_CANCELLED);
    if (e) { inet_drop(l); return inet_no(e); }
    return l->handle;
}
static inet_t *connection(u32 h) {
    inet_t *c = inet_get(h, INET_FTP);
    if (c && c->transfer) { ce_last_error = FTP_IN_PROGRESS; return NULL; }
    if (c && c->busy) { ce_last_error = INET_WRONG_STATE; return NULL; }
    return c;
}
static u32 find_first(u32 h, u32 mask, u32 to, u32 context, bool wide) {
    inet_t *c = connection(h), *l = c ? inet_new(INET_FTP_FIND, c, context) : NULL;
    if (!l) return 0;
    const u32 a[] = { (u32)(uintptr_t)l, (u32)(uintptr_t)inet_text(mask, wide), to, wide };
    return inet_run(l, find_job, a, 4, 2);
}
u32 ce_FtpFindFirstFileA(u32 h, u32 mask, u32 to, u32 flags, u32 context) { (void)flags; return find_first(h, mask, to, context, false); }
u32 ce_FtpFindFirstFileW(u32 h, u32 mask, u32 to, u32 flags, u32 context) { (void)flags; return find_first(h, mask, to, context, true); }
u32 ce_InternetFindNextFileA(u32 h, u32 to) { inet_t *l = inet_get(h, INET_FTP_FIND); return l ? give(l, to, false) : 0; }
u32 ce_InternetFindNextFileW(u32 h, u32 to) { inet_t *l = inet_get(h, INET_FTP_FIND); return l ? give(l, to, true) : 0; }

/* ---- files ---- */

static void in_html(buf_t *b, const char *s, u32 n) {
    for (u32 i = 0; i < n; i++) switch (s[i]) { case '<': buf_text(b, "&lt;"); break; case '>': buf_text(b, "&gt;"); break; case '&': buf_text(b, "&amp;"); break; case '"': buf_text(b, "&quot;"); break; default: buf_add(b, s + i, 1); }
}
static void as_page(inet_t *l, const char *folder) {
    buf_t page = { 0 };
    entry_t f;
    char t[64];
    buf_text(&page, "<html><head><title>");
    in_html(&page, folder, strlen(folder));
    buf_text(&page, "</title></head><body><h1>");
    in_html(&page, folder, strlen(folder));
    buf_text(&page, "</h1><pre>\r\n");
    for (l->at = 0; next_of(l, &f); ) {
        snprintf(t, sizeof t, "%02u/%02u/%04u %02u:%02u ", f.time.month % 100, f.time.day % 100, f.time.year % 10000, f.time.hour % 100, f.time.minute % 100);
        buf_text(&page, t);
        if (f.folder) buf_text(&page, "       Directory "); else { buf_number(&page, f.size, 16); buf_text(&page, " "); }
        buf_text(&page, "<a href=\"");
        for (u32 i = 0; i < f.n; i++) {
            if (strchr(" %#?\"<>&", f.name[i])) { snprintf(t, sizeof t, "%%%02X", (uint8_t)f.name[i]); buf_text(&page, t); } else buf_add(&page, f.name + i, 1);
        }
        buf_text(&page, f.folder ? "/\">" : "\">");
        in_html(&page, f.name, f.n);
        buf_text(&page, "</a>\r\n");
    }
    buf_text(&page, "</pre></body></html>\r\n");
    buf_free(&l->memory);
    l->memory = page;
    l->at = 0;
}
inet_t *ftp_open(inet_t *c, const char *name, bool write, u32 flags, u32 context, bool html) {
    enum { ASCII = 1 };
    inet_t *f = inet_new(html ? INET_FTP_HTML : INET_FTP_FILE, c, context);
    if (!f) return NULL;
    u32 e, code;
    f->users++;
    f->answered = true;
    if (html) {
        e = list_of(c, *name ? name : NULL, &f->memory);
        if (!e) { as_page(f, *name ? name : "/"); if (f->memory.short_of) e = ERROR_NOT_ENOUGH_MEMORY; }
        f->body = BODY_MEMORY;
        f->size = f->memory.n;
        f->sized = true;
    } else {
        f->body = BODY_TO_THE_END;
        f->writes = write;
        e = simple(c, "TYPE", flags & ASCII ? "A" : "I", 2);
        if (!e && !write && !(flags & ASCII)) {
            e = command(c, &code, "SIZE", name);
            if (!e && code == 213) {
                char t[64];
                inet_last_said(t, sizeof t);
                f->size = strtoull(t + 3, NULL, 10);
                f->sized = true;
            }
        }
        if (!e) e = transfer(c, write ? "STOR" : "RETR", name, &f->link);
        if (!e) c->transfer = f;
    }
    if (!e && f->closed) e = INET_CANCELLED;
    if (e && !f->closed) inet_drop(f);
    inet_let_go(f);
    if (e) ce_last_error = e;
    return e ? NULL : f;
}
static u32 open_job(u32 *a) {
    inet_t *f = ftp_open((inet_t *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1], a[2] >> 30 & 1, a[3], a[4], false);
    if (f) inet_created(f);
    return f ? f->handle : 0;
}
static u32 open_file(u32 h, u32 name, u32 access, u32 flags, u32 context, bool wide) {
    inet_t *c = connection(h);
    if (!c) return 0;
    if (!name || (access != 0x80000000u && access != 0x40000000u)) return inet_no(ERROR_INVALID_PARAMETER);
    const u32 a[] = { (u32)(uintptr_t)c, (u32)(uintptr_t)inet_text(name, wide), access, flags, context };
    if (!a[1]) return inet_no(ERROR_NOT_ENOUGH_MEMORY);
    return inet_run(c, open_job, a, 5, 2);
}
u32 ce_FtpOpenFileA(u32 h, u32 name, u32 access, u32 flags, u32 context) { return open_file(h, name, access, flags, context, false); }
u32 ce_FtpOpenFileW(u32 h, u32 name, u32 access, u32 flags, u32 context) { return open_file(h, name, access, flags, context, true); }
u32 ce_FtpGetFileSize(u32 h, u32 high) {
    inet_t *f = inet_get(h, INET_FTP_FILE);
    if (!f) return ~0u;
    if (!f->sized) return inet_no(INET_EXTENDED_ERROR), ~0u;
    if (high) *G(u32, high) = (u32)(f->size >> 32);
    ce_last_error = 0;
    return (u32)f->size;
}

enum { PIECE = 8192 };
static u32 local_file(const char *name, bool write, bool new_only, u32 attributes) {
    WCHAR path[260];
    if (ce_to_utf16(path, 260, name) == ~0u) return inet_no(ERROR_INVALID_NAME), ~0u;
    return ce_CreateFileW((u32)(uintptr_t)path, write ? 0x40000000 : 0x80000000u, write ? 0 : 1, 0, write ? new_only ? 1 : 2 : 3, attributes, 0);         /* CREATE_NEW, CREATE_ALWAYS, OPEN_EXISTING */
}
static void remove_local(const char *name) { WCHAR path[260]; if (ce_to_utf16(path, 260, name) != ~0u) ce_DeleteFileW((u32)(uintptr_t)path); }
static u32 get_job(u32 *a) {                    /* c, far, near, new only, attributes, flags */
    inet_t *c = (inet_t *)(uintptr_t)a[0];
    const char *near = (const char *)(uintptr_t)a[2];
    uint8_t *piece = plat_alloc(PIECE, 8);
    if (!piece) return inet_no(ERROR_NOT_ENOUGH_MEMORY);
    const u32 to = local_file(near, true, a[3], a[4]);
    u32 e = to == ~0u ? ce_last_error : 0, n, put;
    if (e) { plat_free(piece); return inet_no(e); }
    inet_t *f = ftp_open(c, (const char *)(uintptr_t)a[1], false, a[5], 0, false);
    if (f) f->users++; else e = ce_last_error;
    while (!e && !(e = body_ready(f, true, &n)) && n) {
        n = body_take(f, piece, n < PIECE ? n : PIECE);
        if (!ce_WriteFile(to, (u32)(uintptr_t)piece, n, (u32)(uintptr_t)&put, 0) || put != n) e = ce_last_error ? ce_last_error : 112;   /* ERROR_DISK_FULL */
        if (c->closed) e = INET_CANCELLED;
    }
    if (f) {
        if (!f->closed) inet_drop(f);
        inet_let_go(f);
        if (!e) e = last_word(c);
    }
    ce_CloseHandle(to);
    if (e) remove_local(near);
    plat_free(piece);
    return e ? inet_no(e) : 1;
}
static u32 get_file(u32 h, u32 far, u32 near, u32 new_only, u32 attributes, u32 flags, bool wide, bool wide_near) {
    inet_t *c = connection(h);
    if (!c) return 0;
    if (!far || !near) return inet_no(ERROR_INVALID_PARAMETER);
    const u32 a[] = { (u32)(uintptr_t)c, (u32)(uintptr_t)inet_text(far, wide), (u32)(uintptr_t)inet_text(near, wide_near), new_only, attributes, flags };
    return inet_run(c, get_job, a, 6, 6);
}
u32 ce_FtpGetFileA(u32 h, u32 far, u32 near, u32 new_only, u32 attributes, u32 flags, u32 context) { (void)context; return get_file(h, far, near, new_only, attributes, flags, false, false); }
u32 ce_FtpGetFileW(u32 h, u32 far, u32 near, u32 new_only, u32 attributes, u32 flags, u32 context) { (void)context; return get_file(h, far, near, new_only, attributes, flags, true, true); }
u32 ce_FtpGetFileEx(u32 h, u32 far, u32 near, u32 new_only, u32 attributes, u32 flags, u32 context) { (void)context; return get_file(h, far, near, new_only, attributes, flags, false, true); }
static u32 put_job(u32 *a) {                    /* c, near, far, flags */
    uint8_t *piece = plat_alloc(PIECE, 8);
    if (!piece) return inet_no(ERROR_NOT_ENOUGH_MEMORY);
    const u32 from = local_file((const char *)(uintptr_t)a[1], false, false, 0);
    u32 e = from == ~0u ? ce_last_error : 0, n = 0;
    if (e) { plat_free(piece); return inet_no(e); }
    inet_t *f = ftp_open((inet_t *)(uintptr_t)a[0], (const char *)(uintptr_t)a[2], true, a[3], 0, false);
    if (f) f->users++; else e = ce_last_error;
    while (!e) {
        if (!ce_ReadFile(from, (u32)(uintptr_t)piece, PIECE, (u32)(uintptr_t)&n, 0)) e = ce_last_error;
        else if (!n) break;
        else e = f->closed ? INET_CANCELLED : inet_send(f, f->link, piece, n);
    }
    if (f) {
        if (!e) e = ftp_written(f);
        if (!f->closed) inet_drop(f);
        inet_let_go(f);
    }
    ce_CloseHandle(from);
    plat_free(piece);
    return e ? inet_no(e) : 1;
}
static u32 put_file(u32 h, u32 near, u32 far, u32 flags, bool wide, bool wide_near) {
    inet_t *c = connection(h);
    if (!c) return 0;
    if (!far || !near) return inet_no(ERROR_INVALID_PARAMETER);
    const u32 a[] = { (u32)(uintptr_t)c, (u32)(uintptr_t)inet_text(near, wide_near), (u32)(uintptr_t)inet_text(far, wide), flags };
    return inet_run(c, put_job, a, 4, 6);
}
u32 ce_FtpPutFileA(u32 h, u32 near, u32 far, u32 flags, u32 context) { (void)context; return put_file(h, near, far, flags, false, false); }
u32 ce_FtpPutFileW(u32 h, u32 near, u32 far, u32 flags, u32 context) { (void)context; return put_file(h, near, far, flags, true, true); }
u32 ce_FtpPutFileEx(u32 h, u32 near, u32 far, u32 flags, u32 context) { (void)context; return put_file(h, near, far, flags, false, true); }

/* ---- one command each ---- */

static u32 plain_job(u32 *a) {                  /* c, verb, text, verb, text: what the second wants the first has to allow */
    inet_t *c = (inet_t *)(uintptr_t)a[0];
    u32 e = simple(c, (const char *)(uintptr_t)a[1], (const char *)(uintptr_t)a[2], a[3] ? 3 : 2);
    if (!e && a[3]) e = simple(c, (const char *)(uintptr_t)a[3], (const char *)(uintptr_t)a[4], 2);
    return e ? inet_no(e) : 1;
}
static u32 plain(u32 h, const char *verb, u32 text, const char *verb2, u32 text2, bool wide) {
    inet_t *c = connection(h);
    if (!c) return 0;
    if (!text || (verb2 && !text2)) return inet_no(ERROR_INVALID_PARAMETER);
    const u32 a[] = { (u32)(uintptr_t)c, (u32)(uintptr_t)verb, (u32)(uintptr_t)inet_text(text, wide), (u32)(uintptr_t)verb2, (u32)(uintptr_t)(verb2 ? inet_text(text2, wide) : NULL) };
    return inet_run(c, plain_job, a, 5, 4 | 16);
}
#define PLAIN(name, verb) u32 ce_##name##A(u32 h, u32 text) { return plain(h, verb, text, NULL, 0, false); } u32 ce_##name##W(u32 h, u32 text) { return plain(h, verb, text, NULL, 0, true); }
PLAIN(FtpDeleteFile, "DELE")
PLAIN(FtpCreateDirectory, "MKD")
PLAIN(FtpRemoveDirectory, "RMD")
PLAIN(FtpSetCurrentDirectory, "CWD")
u32 ce_FtpRenameFileA(u32 h, u32 from, u32 to) { return plain(h, "RNFR", from, "RNTO", to, false); }
u32 ce_FtpRenameFileW(u32 h, u32 from, u32 to) { return plain(h, "RNFR", from, "RNTO", to, true); }

static u32 where_job(u32 *a) {                  /* 257 "/a ""b""" is the folder */
    char t[512], *q = t;
    u32 e = simple((inet_t *)(uintptr_t)a[0], "PWD", NULL, 2);
    if (e) return inet_no(e);
    inet_last_said(t, sizeof t);
    const char *s = strchr(t, '"');
    if (!s) return inet_no(HTTP_INVALID_RESPONSE);
    for (s++; *s && (*s != '"' || s[1] == '"'); s++) { if (*s == '"') s++; *q++ = *s; }
    return inet_give(t, (u32)(q - t), a[1], a[2], a[3], false);
}
static u32 where(u32 h, u32 to, u32 length, bool wide) {
    inet_t *c = connection(h);
    const u32 a[] = { (u32)(uintptr_t)c, to, length, wide };
    return c ? inet_run(c, where_job, a, 4, 0) : 0;
}
u32 ce_FtpGetCurrentDirectoryA(u32 h, u32 to, u32 length) { return where(h, to, length, false); }
u32 ce_FtpGetCurrentDirectoryW(u32 h, u32 to, u32 length) { return where(h, to, length, true); }

static u32 command_job(u32 *a) {                /* c, the command, answers with data?, flags, context, where the file goes */
    inet_t *c = (inet_t *)(uintptr_t)a[0];
    u32 code, e;
    if (!a[2]) {
        e = command(c, &code, "", (const char *)(uintptr_t)a[1]);
        return e || code >= 400 ? inet_no(e ? e : (u32)INET_EXTENDED_ERROR) : 1;
    }
    inet_t *f = inet_new(INET_FTP_FILE, c, a[4]);
    if (!f) return 0;
    f->users++;
    f->answered = true;
    f->body = BODY_TO_THE_END;
    e = simple(c, "TYPE", a[3] & 1 ? "A" : "I", 2);
    if (!e) e = transfer(c, "", (const char *)(uintptr_t)a[1], &f->link);
    if (!e && f->closed) e = INET_CANCELLED;
    if (!e) { c->transfer = f; *G(u32, a[5]) = f->handle; } else if (!f->closed) inet_drop(f);
    inet_let_go(f);
    return e ? inet_no(e) : 1;
}
static u32 any_command(u32 h, u32 data, u32 flags, u32 text, u32 context, u32 file, bool wide) {
    inet_t *c = connection(h);
    if (!c) return 0;
    if (!text || (data && !file)) return inet_no(ERROR_INVALID_PARAMETER);
    const u32 a[] = { (u32)(uintptr_t)c, (u32)(uintptr_t)inet_text(text, wide), data, flags, context, file };
    return inet_run(c, command_job, a, 6, 2);
}
u32 ce_FtpCommandA(u32 h, u32 data, u32 flags, u32 text, u32 context, u32 file) { return any_command(h, data, flags, text, context, file, false); }
u32 ce_FtpCommandW(u32 h, u32 data, u32 flags, u32 text, u32 context, u32 file) { return any_command(h, data, flags, text, context, file, true); }
