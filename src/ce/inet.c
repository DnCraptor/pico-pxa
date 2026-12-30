/*
 * pico-pxa: wininet.dll: the handles, their options, the callback, calls that do not wait, and reading.
 * SPDX-License-Identifier: MIT
 *
 * A session (InternetOpen) has connections, a connection has requests or files; what is below keeps what is above.
 * There is no cache. What a call waits for lets the program's other threads run; closing the handle
 * ends it. With INTERNET_FLAG_ASYNC, and a context, such a call runs in a thread of its own.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "gwe_api.h"
#include "inet.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

static inet_t *all CE_COLD_BSS;
static struct { char *text; u32 n; } said CE_COLD_BSS;
static bool looked CE_COLD_BSS;                 /* for more authorities */
void ce_cookies_end(void);
void ce_inet_end(void) { all = NULL; memset(&said, 0, sizeof said); ce_cookies_end(); tls_forget(); looked = false; }         /* the memory goes with the program's */

u32 inet_no(u32 error) { ce_last_error = error; return 0; }

/* ---- texts ---- */

void buf_add(buf_t *b, const void *data, u32 n) {
    if (b->short_of) return;
    if (b->n + n + 1 > b->room) {
        const u32 room = b->n + n + 1 + (b->n + n) / 2 + 32;
        char *new = plat_alloc(room, 8);
        if (!new) { b->short_of = true; return; }
        if (b->at) { memcpy(new, b->at, b->n); plat_free(b->at); }
        b->at = new;
        b->room = room;
    }
    memcpy(b->at + b->n, data, n);
    b->at[b->n += n] = 0;
}
void buf_text(buf_t *b, const char *s) { buf_add(b, s, strlen(s)); }
void buf_number(buf_t *b, uint64_t v, u32 wide) {
    char t[24];
    u32 n = 0;
    do t[sizeof t - ++n] = (char)('0' + v % 10); while (v /= 10);
    while (n < wide && n < sizeof t) t[sizeof t - ++n] = ' ';
    buf_add(b, t + sizeof t - n, n);
}
void buf_free(buf_t *b) { if (b->at) plat_free(b->at); *b = (buf_t){ 0 }; }

char *inet_text_n(u32 p, u32 n, bool wide) {
    if (!p) return NULL;
    if (!wide) {
        const char *s = G(const char, p);
        if (n == ~0u) n = strlen(s);
        char *t = plat_alloc(n + 1, 4);
        if (t) { memcpy(t, s, n); t[n] = 0; }
        return t;
    }
    const WCHAR *s = G(const WCHAR, p);
    if (n == ~0u) n = ce_wide_length(s);
    WCHAR *whole = plat_alloc((n + 1) * 2, 4);
    char *t = whole ? plat_alloc(n * 3 + 1, 4) : NULL;
    if (t) { memcpy(whole, s, n * 2); whole[n] = 0; ce_to_utf8(t, n * 3 + 1, whole); }
    if (whole) plat_free(whole);
    return t;
}
char *inet_text(u32 p, bool wide) { return inet_text_n(p, ~0u, wide); }
char *inet_copy(const char *s) { return s ? inet_text_n((u32)(uintptr_t)s, ~0u, false) : NULL; }
void inet_set(char **to, char *text) { if (*to) plat_free(*to); *to = text; }

/* UTF-8, and what is none as Latin-1; zeros are characters. to: NULL: only counts */
static u32 widen(WCHAR *to, const char *from, u32 n) {
    const uint8_t *s = (const uint8_t *)from, *end = s + n;
    u32 k = 0;
    while (s < end) {
        u32 c = *s++, more = c >= 0xf0 && c < 0xf5 ? 3 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xc2 && c < 0xe0 ? 1 : 0, i = 0;
        while (i < more && s + i < end && (s[i] & 0xc0) == 0x80) i++;
        if (more && i == more) { c &= 0x3f >> more; for (; i; i--) c = c << 6 | (*s++ & 0x3f); }
        if (c > 0xffff) { if (to) to[k] = (WCHAR)(0xd7c0 + (c >> 10)); k++; c = 0xdc00 | (c & 0x3ff); }
        if (to) to[k] = (WCHAR)c;
        k++;
    }
    return k;
}
u32 inet_give(const char *s, u32 n, u32 to, u32 length, bool wide, bool in_bytes) {
    if (!length) return inet_no(ERROR_INVALID_PARAMETER);
    u32 *l = G(u32, length), unit = wide && in_bytes ? 2 : 1;
    const u32 is = wide ? widen(NULL, s, n) : n;
    if (!to || *l / unit < is + 1) { *l = (is + 1) * unit; return inet_no(ERROR_INSUFFICIENT_BUFFER); }
    if (wide) { WCHAR *t = G(WCHAR, to); widen(t, s, n); t[is] = 0; }
    else { char *t = G(char, to); memcpy(t, s, n); t[n] = 0; }
    *l = is * unit;
    return 1;
}
void inet_said(const char *text, u32 n) {
    char *t = plat_alloc(n + 1, 4);
    if (!t) return;
    memcpy(t, text, n);
    t[n] = 0;
    inet_set(&said.text, t);
    said.n = n;
}

void inet_last_said(char *to, u32 room) {
    const u32 n = said.n < room ? said.n : room - 1;
    if (n) memcpy(to, said.text, n);
    to[n] = 0;
}

/* ---- handles ---- */

inet_t *inet_session(inet_t *x) { while (x->up) x = x->up; return x; }
inet_t *inet_get(u32 h, inet_kind_t kind) {
    inet_t *x = ce_handle_data(h, CE_INET);
    if (x && kind && x->kind != kind) { ce_last_error = INET_WRONG_TYPE; return NULL; }
    return x;
}
void inet_let_go(inet_t *x) {                   /* a user less */
    if (--x->users || !x->closed) return;
    inet_t *up = x->up, **p = &all;
    while (*p && *p != x) p = &(*p)->next;
    if (*p) *p = x->next;
    if (x->kind == INET_FTP) ftp_quit(x);
    if (x->idle.link) inet_close(x->idle.link);
    if (x->link) inet_close(x->link);
    tls_session_free(x->known.session);
    char **texts[] = { &x->agent, &x->proxy, &x->no_proxy, &x->idle.where, &x->known.where, &x->host, &x->user, &x->password, &x->proxy_user, &x->proxy_password, &x->verb, &x->path };
    for (u32 i = 0; i < sizeof texts / sizeof *texts; i++) inet_set(texts[i], NULL);
    buf_free(&x->ask);
    buf_free(&x->answer);
    buf_free(&x->memory);
    plat_free(x);
    if (up) inet_let_go(up);
}
static void closed(void *p) {                   /* its handle has gone */
    inet_t *x = p;
    if (x->closed) return;
    x->closed = true;                           /* its number stays, for the last words */
    if (x->up && x->up->transfer == x) ftp_transfer_ends(x);
    inet_let_go(x);
}
inet_t *inet_new(inet_kind_t kind, inet_t *up, u32 context) {
    inet_t *x = plat_alloc(sizeof *x, 8);
    if (!x) { ce_last_error = ERROR_NOT_ENOUGH_MEMORY; return NULL; }
    *x = (inet_t){ .kind = kind, .up = up, .users = 1, .context = context, .connect_ms = 60000, .send_ms = 30000, .receive_ms = 60000 };
    if (up) { x->callback = up->callback; x->wide = up->wide; x->async = up->async; x->forgive = up->forgive; x->connect_ms = up->connect_ms; x->send_ms = up->send_ms; x->receive_ms = up->receive_ms; }
    x->handle = ce_handle_new(CE_INET, x, closed);
    if (!x->handle) { plat_free(x); return NULL; }
    if (up) up->users++;
    x->next = all;
    all = x;
    return x;
}
void inet_drop(inet_t *x) {
    x->users++;
    for (bool found = true; found; ) {          /* what is below it, first; between them may be one that has no handle */
        found = false;
        for (inet_t *c = all; c && !found; c = c->next) {
            const inet_t *up = c->up;
            while (up && up != x) up = up->up;
            if (up && !c->closed) { found = true; inet_drop(c); }
        }
    }
    if (!x->closed && x->kind == INET_FTP_FILE && x->writes) ftp_written(x);
    if (!x->closed) {
        if (!x->busy) inet_tell_word(x, ON_HANDLE_CLOSING, x->handle);
        if (!x->closed) ce_CloseHandle(x->handle);
    }
    inet_let_go(x);
}
u32 ce_InternetCloseHandle(u32 h) {
    inet_t *x = inet_get(h, 0);
    if (!x) return 0;
    inet_drop(x);
    return 1;
}

/* ---- the callback, and calls that do not wait ---- */

static void tell(inet_t *x, u32 what, u32 info, u32 bytes) {
    if (!x->callback || !x->context) return;
    const u32 args[5] = { x->handle, x->context, what, info, bytes }, error = ce_last_error;
    x->users++;
    xlat_call5(args, x->callback);
    ce_last_error = error;
    inet_let_go(x);
}
void inet_tell(inet_t *x, u32 what, const char *text) {
    if (!x->callback || !x->context) return;
    if (!text) { tell(x, what, 0, 0); return; }
    const u32 n = strlen(text), m = x->wide ? widen(NULL, text, n) : n;
    char *t = plat_alloc((m + 1) * 2, 4);
    if (!t) return;
    if (x->wide) { widen((WCHAR *)t, text, n); ((WCHAR *)t)[m] = 0; } else memcpy(t, text, n + 1);
    tell(x, what, (u32)(uintptr_t)t, m + 1);
    plat_free(t);
}
void inet_tell_word(inet_t *x, u32 what, u32 word) { u32 w = word; tell(x, what, (u32)(uintptr_t)&w, 4); }

static void tell_result(inet_t *x, u32 what, u32 result, u32 error) { u32 r[2] = { result, error }; tell(x, what, (u32)(uintptr_t)r, sizeof r); }     /* INTERNET_ASYNC_RESULT */
void inet_created(inet_t *x) { if (x->async) tell_result(x, ON_CREATED, x->handle, 0); }

enum { ARGS = 8 };
typedef struct { inet_t *x; u32 (*fn)(u32 *a); u32 a[ARGS], frees; } job_t;
static u32 work(u32 p) {
    job_t *j = (job_t *)(uintptr_t)p;
    ce_last_error = 0;
    const u32 result = j->fn(j->a), error = result ? 0 : ce_last_error;
    for (u32 i = 0; i < ARGS; i++) if (j->frees >> i & 1 && j->a[i]) plat_free((void *)(uintptr_t)j->a[i]);
    j->x->busy = false;
    tell_result(j->x, ON_COMPLETE, result, error);
    if (j->x->closed && !j->x->busy && j->x->kind != INET_FTP) inet_tell_word(j->x, ON_HANDLE_CLOSING, j->x->handle);     /* it waited for us */
    inet_let_go(j->x);
    plat_free(j);
    return 0;
}
u32 inet_run(inet_t *x, u32 (*fn)(u32 *a), const u32 *a, u32 n, u32 frees) {
    u32 b[ARGS] = { 0 }, thread = 0;
    memcpy(b, a, n * sizeof *a);
    if (x->async && x->context && x->callback) {
        job_t *j = x->busy ? NULL : plat_alloc(sizeof *j, 8);
        if (j) {
            *j = (job_t){ .x = x, .fn = fn, .frees = frees };
            memcpy(j->a, b, sizeof b);
            x->users++;
            x->busy = true;
            thread = ce_CreateThread(0, 0, (u32)(uintptr_t)work, (u32)(uintptr_t)j, 0, 0);
            if (thread) { ce_CloseHandle(thread); return inet_no(ERROR_IO_PENDING); }
            x->busy = false;
            x->users--;
            plat_free(j);
        }
        ce_last_error = x->busy ? INET_WRONG_STATE : ERROR_NOT_ENOUGH_MEMORY;
    } else {
        x->users++;
        thread = fn(b);
        inet_let_go(x);
    }
    for (u32 i = 0; i < n; i++) if (frees >> i & 1 && b[i]) plat_free((void *)(uintptr_t)b[i]);
    return thread;
}

/* ---- streams ---- */

u32 inet_dial(inet_t *x, const char *host, u32 ip, u32 port, net_sock_t **link) {
    char at[16];
    *link = NULL;
    if (!ip) {
        inet_tell(x, ON_RESOLVING, host);
        if (!ce_look_up(host, &ip, &x->closed)) return x->closed ? INET_CANCELLED : INET_NAME_NOT_RESOLVED;
        snprintf(at, sizeof at, "%u.%u.%u.%u", (unsigned)(ip & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 24));
        inet_tell(x, ON_RESOLVED, at);
    } else snprintf(at, sizeof at, "%u.%u.%u.%u", (unsigned)(ip & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 24));
    inet_tell(x, ON_CONNECTING, at);
    if (x->closed) return INET_CANCELLED;
    net_sock_t *n = net_new();
    if (!n) return ERROR_NOT_ENOUGH_MEMORY;
    net_connect(n, ip, (uint16_t)port);
    const u32 from = plat_ticks();
    for (;; ce_Sleep(1)) {
        ce_net_poll();
        if (n->stage == NET_OPEN) break;
        const u32 e = x->closed ? INET_CANCELLED : n->stage == NET_FAILED ? n->error == NET_TIMEOUT ? INET_TIMEOUT : INET_CANNOT_CONNECT : plat_ticks() - from >= x->connect_ms ? INET_TIMEOUT : 0;
        if (e) { net_close(n); return e; }
    }
    *link = n;
    inet_tell(x, ON_CONNECTED, at);
    return x->closed ? INET_CANCELLED : 0;
}

/* ---- TLS ---- */

void *tls_calloc(size_t n, size_t size) {
    void *p = size && n > 0x400000 / size ? NULL : plat_alloc(n * size, 8);
    return p ? memset(p, 0, n * size) : NULL;
}
void tls_free(void *p) { if (p) plat_free(p); }
u32 tls_utc(void) { return (u32)(date_now() / 10000000u - 11644473600u); }
void inet_close(net_sock_t *link) { if (link->tls) tls_close(link); else net_close(link); }
void inet_poll(net_sock_t *link) { ce_net_poll(); if (link && link->tls) tls_poll(link); }

static void more_authorities(void) {            /* the user's own */
    if (looked) return;
    looked = true;
    const u32 error = ce_last_error, h = ce_CreateFileW((u32)(uintptr_t)u"\\PXA\\roots.pem", (u32)CE_READ_ACCESS, 1, 0, 3, 0, 0);
    if (h != ~0u) {
        const u32 n = ce_GetFileSize(h, 0);
        u32 got = 0;
        char *t = n < 0x100000 ? plat_alloc(n + 1, 4) : NULL;
        if (t) {
            ce_ReadFile(h, (u32)(uintptr_t)t, n, (u32)(uintptr_t)&got, 0);
            t[got] = 0;
            if (!tls_trust(t, got)) plat_debug("wininet: no certificate in \\PXA\\roots.pem\n");
            plat_free(t);
        }
        ce_CloseHandle(h);
    }
    ce_last_error = error;
}
u32 inet_secure(inet_t *x, net_sock_t **link, const char *host, const char *where) {
    inet_t *top = inet_session(x);
    const bool known = top->known.where && !strcmp(top->known.where, where);
    more_authorities();
    net_sock_t *s = tls_open(*link, host, (x->forgive & FLAG_ANY_DATE ? TLS_DATE : 0) | (x->forgive & FLAG_ANY_NAME ? TLS_NAME : 0) | (x->forgive & SECURITY_ANY_AUTHORITY ? TLS_AUTHORITY : 0),
                             known ? top->known.session : NULL);
    if (!s) return ERROR_NOT_ENOUGH_MEMORY;
    *link = s;
    int k;
    for (const u32 from = plat_ticks(); (k = tls_shake(s)) <= 0; ce_Sleep(1)) {
        ce_net_poll();
        if (x->closed) return INET_CANCELLED;
        if (k < 0) break;
        if (plat_ticks() - from >= x->connect_ms) return INET_TIMEOUT;
    }
    tls_session_free(top->known.session);       /* what it says now is newer; nothing, after a failure */
    top->known.session = k > 0 ? tls_session(s) : NULL;
    inet_set(&top->known.where, top->known.session ? inet_copy(where) : NULL);
    if (k > 0) return 0;
    const u32 wrong = tls_wrong(s);
    char t[200];
    snprintf(t, sizeof t, "wininet: https with %.100s: %s\n", host, wrong & TLS_AUTHORITY ? "nobody we trust has signed its certificate" : wrong & TLS_NAME ? "its certificate is another one's" :
             wrong & TLS_DATE ? "its certificate is too old or too new, or our clock is wrong" : tls_word(s));
    plat_debug(t);
    return wrong & TLS_AUTHORITY ? INET_AUTHORITY : wrong & TLS_NAME ? INET_CERTIFICATE_NAME : wrong & TLS_DATE ? INET_CERTIFICATE_DATE : INET_NO_TLS;
}
void inet_hang_up(inet_t *x, net_sock_t **link) {
    if (!*link) return;
    net_sock_t *n = *link;
    *link = NULL;
    inet_tell(x, ON_CLOSING, NULL);
    inet_close(n);
    inet_tell(x, ON_CLOSED, NULL);
}
u32 inet_send(inet_t *x, net_sock_t *link, const void *data, u32 n) {
    const uint8_t *p = data;
    u32 from = plat_ticks();
    while (n) {
        const u32 took = link->tls ? tls_send(link, p, n) : net_send(link, p, n);
        p += took;
        n -= took;
        ce_net_poll();
        if (x->closed) return INET_CANCELLED;
        if (link->stage == NET_FAILED) return INET_RESET;
        if (took) { from = plat_ticks(); continue; }
        if (plat_ticks() - from >= x->send_ms) return INET_TIMEOUT;
        ce_Sleep(1);
    }
    return 0;
}
u32 inet_wait(inet_t *x, net_sock_t *link) {
    for (const u32 from = plat_ticks();; ce_Sleep(1)) {
        inet_poll(link);
        if (x->closed) return INET_CANCELLED;
        if (ring_used(&link->rx)) return 0;
        if (link->stage == NET_FAILED) return INET_RESET;
        if (link->ended) return ~0u;
        if (plat_ticks() - from >= x->receive_ms) return INET_TIMEOUT;
    }
}
u32 inet_line(inet_t *x, net_sock_t *link, buf_t *to, u32 most) {
    for (;;) {
        const uint8_t *p;
        const u32 e = inet_wait(x, link), n = e ? 0 : ring_piece(&link->rx, 0, &p);
        if (e) return e == ~0u ? INET_ABORTED : e;
        const uint8_t *end = memchr(p, '\n', n);
        const u32 k = end ? (u32)(end - p) + 1 : n;
        buf_add(to, p, k);
        ring_get(&link->rx, NULL, k, false);
        if (to->short_of) return ERROR_NOT_ENOUGH_MEMORY;
        if (end) return 0;
        if (to->n > most) return HTTP_INVALID_RESPONSE;
    }
}

/* ---- InternetOpen, InternetConnect, InternetOpenUrl ---- */

static u32 open_session(u32 agent, u32 how, u32 proxy, u32 no_proxy, u32 flags, bool wide) {
    enum { PROXY = 3 };
    if (how > 4 || how == 2) return inet_no(ERROR_INVALID_PARAMETER);
    inet_t *x = inet_new(INET_SESSION, NULL, 0);
    if (!x) return 0;
    x->flags = flags;
    x->async = flags & FLAG_ASYNC;
    x->agent = inet_text(agent, wide);
    if (how == PROXY) { x->proxy = inet_text(proxy, wide); x->no_proxy = inet_text(no_proxy, wide); }
    return x->handle;
}
u32 ce_InternetOpenA(u32 agent, u32 how, u32 proxy, u32 no_proxy, u32 flags) { return open_session(agent, how, proxy, no_proxy, flags, false); }
u32 ce_InternetOpenW(u32 agent, u32 how, u32 proxy, u32 no_proxy, u32 flags) { return open_session(agent, how, proxy, no_proxy, flags, true); }

static u32 log_in(u32 *a) {
    inet_t *c = (inet_t *)(uintptr_t)a[0];
    const u32 e = ftp_log_in(c), h = c->handle;
    if (e) { inet_drop(c); return inet_no(e); }
    return h;
}
/* host, user, password: its own then */
static inet_t *new_connection(inet_t *s, inet_kind_t kind, char *host, u32 port, char *user, char *password, u32 flags, u32 context) {
    inet_t *c = host && *host ? inet_new(kind, s, context) : NULL;
    if (!c) { if (!host || !*host) ce_last_error = ERROR_INVALID_PARAMETER; inet_set(&host, NULL); inet_set(&user, NULL); inet_set(&password, NULL); return NULL; }
    c->host = host;
    c->user = user;
    c->password = password;
    c->flags = flags;
    c->port = port ? port : kind == INET_FTP ? 21 : flags & FLAG_SECURE ? 443 : 80;
    c->scheme = kind == INET_FTP ? SCHEME_FTP : flags & FLAG_SECURE || port == 443 ? SCHEME_HTTPS : SCHEME_HTTP;
    return c;
}
static u32 connect_to(u32 h, u32 host, u32 port, u32 user, u32 password, u32 service, u32 flags, u32 context, bool wide) {
    inet_t *s = inet_get(h, INET_SESSION);
    if (!s) return 0;
    if (service != 1 && service != 3) return inet_no(service == 2 ? INET_PROTOCOL_NOT_FOUND : ERROR_INVALID_PARAMETER);
    inet_t *c = new_connection(s, service == 1 ? INET_FTP : INET_HTTP, inet_text(host, wide), port & 0xffff, inet_text(user, wide), inet_text(password, wide), flags, context);
    if (!c) return 0;
    const u32 new = c->handle;
    inet_created(c);
    if (service == 3) return new;
    const u32 a[] = { (u32)(uintptr_t)c };
    return inet_run(c, log_in, a, 1, 0);
}
u32 ce_InternetConnectA(u32 h, u32 host, u32 port, u32 user, u32 password, u32 service, u32 flags, u32 context) { return connect_to(h, host, port, user, password, service, flags, context, false); }
u32 ce_InternetConnectW(u32 h, u32 host, u32 port, u32 user, u32 password, u32 service, u32 flags, u32 context) { return connect_to(h, host, port, user, password, service, flags, context, true); }

static u32 open_url(u32 *a) {                   /* a request, its headers; or an FTP connection, the path */
    inet_t *x = (inet_t *)(uintptr_t)a[0], *f = x;
    u32 e;
    if (x->kind == INET_REQUEST) {
        inet_created(x);
        e = x->closed ? INET_CANCELLED : http_send(x, (const char *)(uintptr_t)a[1], NULL, 0, 0, false);
    } else {
        const char *path = (const char *)(uintptr_t)a[1];
        if (*path == '/') path++;               /* RFC 1738: from where one is after the login */
        const u32 n = strlen(path);
        e = ftp_log_in(x);
        f = e ? NULL : ftp_open(x, path, false, a[2], x->context, !n || path[n - 1] == '/');
        if (!e && !f) e = ce_last_error;
        if (f) { ce_CloseHandle(x->handle); x->handle = f->handle; inet_created(f); }           /* the program sees the file only */
    }
    if (e) { inet_drop(x); return inet_no(e); }
    return f->handle;
}
static u32 open_address(u32 h, u32 address, u32 headers, u32 n, u32 flags, u32 context, bool wide) {
    inet_t *s = inet_get(h, INET_SESSION), *c = NULL, *r = NULL;
    url_t u;
    if (!s) return 0;
    char *given = inet_text(address, wide), *t = given ? url_join(NULL, given, 0) : NULL;
    inet_set(&given, NULL);
    if (!t || !url_split(t, strlen(t), false, &u)) { inet_set(&t, NULL); return inet_no(address ? INET_INVALID_URL : ERROR_INVALID_PARAMETER); }
    if (u.scheme != SCHEME_HTTP && u.scheme != SCHEME_HTTPS && u.scheme != SCHEME_FTP) { inet_set(&t, NULL); return inet_no(INET_UNRECOGNIZED_SCHEME); }
    if (u.scheme == SCHEME_HTTPS) flags |= FLAG_SECURE; else flags &= ~(u32)FLAG_SECURE;
    c = new_connection(s, u.scheme == SCHEME_FTP ? INET_FTP : INET_HTTP, url_piece(t, u.host), u.port, u.user.n ? url_plain(url_piece(t, u.user)) : NULL,
                       u.password.n ? url_plain(url_piece(t, u.password)) : NULL, flags, u.scheme == SCHEME_FTP ? context : 0);
    u32 result = 0;
    if (c && u.scheme == SCHEME_FTP) {
        const u32 a[] = { (u32)(uintptr_t)c, (u32)(uintptr_t)url_plain(url_piece(t, u.path)), flags };
        if (a[1]) result = inet_run(c, open_url, a, 3, 2); else { inet_drop(c); inet_no(ERROR_NOT_ENOUGH_MEMORY); }
    } else if (c) {
        for (u32 i = 0; i < u.extra.n; i++) if (t[u.extra.at + i] == '#') u.extra.n = i;
        u.path.n += u.extra.n;
        r = http_open(c, inet_copy("GET"), url_piece(t, u.path), NULL, NULL, flags, context);
        if (r) {
            const u32 a[] = { (u32)(uintptr_t)r, (u32)(uintptr_t)(n ? inet_text_n(headers, n, wide) : NULL) };
            ce_CloseHandle(c->handle);          /* the connection goes with the request: nobody else knows of it */
            result = inet_run(r, open_url, a, 2, 2);
        } else inet_drop(c);
    }
    inet_set(&t, NULL);
    return result;
}
u32 ce_InternetOpenUrlA(u32 h, u32 url, u32 headers, u32 n, u32 flags, u32 context) { return open_address(h, url, headers, n, flags, context, false); }
u32 ce_InternetOpenUrlW(u32 h, u32 url, u32 headers, u32 n, u32 flags, u32 context) { return open_address(h, url, headers, n, flags, context, true); }

/* ---- reading and writing ---- */

static inet_t *body_of(u32 h) {
    inet_t *x = inet_get(h, 0);
    if (x && x->kind != INET_REQUEST && x->kind != INET_FTP_FILE && x->kind != INET_FTP_HTML) { ce_last_error = INET_WRONG_TYPE; return NULL; }
    if (x && x->kind == INET_REQUEST && !x->answered) { ce_last_error = INET_WRONG_STATE; return NULL; }
    if (x && x->kind != INET_REQUEST && x->writes) { ce_last_error = INET_WRONG_STATE; return NULL; }
    return x;
}
/* Until n bytes are there, or the end; no_wait: what is there */
static u32 read_on(inet_t *x, u32 to, u32 n, u32 got, bool no_wait) {
    u32 done = 0, e = 0;
    while (done < n) {
        u32 here;
        e = body_ready(x, !no_wait, &here);
        if (e || !here) break;
        if (here > n - done) here = n - done;
        done += body_take(x, G(uint8_t, to + done), here);
    }
    if (e == ERROR_IO_PENDING && no_wait) e = 0;
    if (got) *G(u32, got) = done;
    if (done || !e) return 1;
    return inet_no(e);
}
static u32 read_job(u32 *a) { return read_on((inet_t *)(uintptr_t)a[0], a[1], a[2], a[3], a[4]); }
static u32 read_some(u32 h, u32 to, u32 n, u32 got, bool no_wait) {
    inet_t *x = body_of(h);
    if (!x) return 0;
    if (got) *G(u32, got) = 0;
    const u32 a[] = { (u32)(uintptr_t)x, to, n, got, no_wait };
    if (x->async && !x->busy) {                 /* what is there already needs no thread */
        u32 here;
        ce_net_poll();
        const u32 e = body_ready(x, false, &here);
        if (!e && (here >= n || !here || no_wait)) return read_on(x, to, n, got, no_wait);
        if (no_wait && e == ERROR_IO_PENDING) no_wait = false;
    }
    return inet_run(x, read_job, a, 5, 0);
}
u32 ce_InternetReadFile(u32 h, u32 to, u32 n, u32 got) { if (!got) return inet_no(ERROR_INVALID_PARAMETER); return read_some(h, to, n, got, false); }
typedef struct { u32 bytes, next, headers, n_headers, headers_total, at, n, total, low, high; } buffers_t;      /* INTERNET_BUFFERS */
static u32 read_buffers(u32 h, u32 buffers, u32 flags) {
    enum { IRF_NO_WAIT = 8 };
    buffers_t *b = G(buffers_t, buffers);
    if (!buffers || b->bytes != sizeof *b) return inet_no(ERROR_INVALID_PARAMETER);
    const u32 n = b->n;
    return read_some(h, b->at, n, buffers + offsetof(buffers_t, n), flags & IRF_NO_WAIT);
}
u32 ce_InternetReadFileExA(u32 h, u32 buffers, u32 flags, u32 context) { (void)context; return read_buffers(h, buffers, flags); }
u32 ce_InternetReadFileExW(u32 h, u32 buffers, u32 flags, u32 context) { (void)context; return read_buffers(h, buffers, flags); }

static u32 available(u32 *a) {
    u32 here;
    const u32 e = body_ready((inet_t *)(uintptr_t)a[0], true, &here);
    if (e) return inet_no(e);
    if (a[1]) *G(u32, a[1]) = here;
    return 1;
}
u32 ce_InternetQueryDataAvailable(u32 h, u32 to, u32 flags, u32 context) {
    inet_t *x = body_of(h);
    u32 here;
    (void)flags;
    (void)context;
    if (!x) return 0;
    ce_net_poll();
    if (!x->busy && !body_ready(x, false, &here)) { if (to) *G(u32, to) = here; return 1; }
    const u32 a[] = { (u32)(uintptr_t)x, to };
    return inet_run(x, available, a, 2, 0);
}

static u32 write_job(u32 *a) {
    inet_t *x = (inet_t *)(uintptr_t)a[0];
    const u32 e = inet_send(x, x->link, G(const void, a[1]), a[2]);
    if (a[3]) *G(u32, a[3]) = e ? 0 : a[2];
    if (!e) x->at += a[2];
    return e ? inet_no(e) : 1;
}
u32 ce_InternetWriteFile(u32 h, u32 from, u32 n, u32 put) {
    inet_t *x = inet_get(h, 0);
    if (!x) return 0;
    if (!x->writes || !x->link) return inet_no(x->kind == INET_REQUEST || x->kind == INET_FTP_FILE ? INET_WRONG_STATE : INET_WRONG_TYPE);
    const u32 a[] = { (u32)(uintptr_t)x, from, n, put };
    return inet_run(x, write_job, a, 4, 0);
}
u32 ce_InternetSetFilePointer(u32 h, u32 low, u32 high, u32 from, u32 context) {
    inet_t *x = body_of(h);
    (void)context;
    if (!x) return ~0u;
    int64_t to = high ? (int64_t)((uint64_t)*G(u32, high) << 32 | low) : (int32_t)low;
    if (from == 1) to += (int64_t)x->at;
    if (from == 2) { if (!x->sized) return inet_no(INET_INVALID_OPERATION), ~0u; to += (int64_t)x->size; }
    if (from > 2 || to < 0) return inet_no(ERROR_INVALID_PARAMETER), ~0u;
    const u32 e = (uint64_t)to == x->at ? 0 : x->kind == INET_REQUEST ? http_seek(x, (uint64_t)to) : INET_INVALID_OPERATION;
    if (e) return inet_no(e), ~0u;
    if (high) *G(u32, high) = (u32)((uint64_t)to >> 32);
    ce_last_error = 0;
    return (u32)to;
}

/* ---- options ---- */

static u32 set_callback(u32 h, u32 callback, bool wide) {
    inet_t *x = inet_get(h, 0);
    if (!x) return ~0u;                         /* INTERNET_INVALID_STATUS_CALLBACK */
    const u32 old = x->callback;
    x->callback = callback;
    x->wide = wide;
    return old;
}
u32 ce_InternetSetStatusCallbackA(u32 h, u32 callback) { return set_callback(h, callback, false); }
u32 ce_InternetSetStatusCallbackW(u32 h, u32 callback) { return set_callback(h, callback, true); }
u32 ce_InternetSetStatusCallback(u32 h, u32 callback) { return set_callback(h, callback, false); }

enum { O_CALLBACK = 1, O_CONNECT_TIMEOUT, O_CONNECT_RETRIES, O_CONNECT_BACKOFF, O_SEND_TIMEOUT, O_RECEIVE_TIMEOUT, O_DATA_SEND_TIMEOUT, O_DATA_RECEIVE_TIMEOUT, O_HANDLE_TYPE, O_READ_BUFFER = 12, O_WRITE_BUFFER,
       O_PARENT = 21, O_KEEP, O_REQUEST_FLAGS, O_EXTENDED_ERROR, O_OFFLINE = 26, O_USERNAME = 28, O_PASSWORD, O_SECURITY_FLAGS = 31, O_DATAFILE = 33, O_URL, O_KEY_BITS = 36, O_REFRESH, O_PROXY, O_SETTINGS_CHANGED, O_VERSION, O_USER_AGENT,
       O_END_SESSION, O_PROXY_USER, O_PROXY_PASSWORD, O_CONTEXT, O_CONNECTED_STATE = 50, O_HTTP_VERSION = 59, O_MAX_CONNECTIONS = 73, O_MAX_CONNECTIONS_1_0 };
static u32 limits[2] CE_COLD_BSS;               /* what the program set, 0: nothing; told, not kept to */

static void address_of(inet_t *x, buf_t *b) {
    static const char *const names[] = { "ftp", "", "http", "https" };
    const inet_t *c = x->host || !x->up ? x : x->up;      /* a request was maybe sent elsewhere */
    char port[8];
    if (!c->host) return;
    buf_text(b, names[c->scheme - SCHEME_FTP]);
    buf_text(b, "://");
    buf_text(b, c->host);
    snprintf(port, sizeof port, ":%u", (unsigned)(c->port & 0xffff));
    if (c->port != (c->scheme == SCHEME_FTP ? 21u : c->scheme == SCHEME_HTTP ? 80u : 443u)) buf_text(b, port);
    if (x->path && *x->path != '/') buf_text(b, "/");
    buf_text(b, x->path ? x->path : "/");
}
static u32 query_option(u32 h, u32 option, u32 to, u32 length, bool wide) {
    inet_t *x = h ? inet_get(h, 0) : NULL, *c = x && x->up && x->up->up ? x->up : x;
    u32 v = 0, *l = G(u32, length);
    const char *s = NULL;
    buf_t b = { 0 };
    if (h && !x) return 0;
    if (!length) return inet_no(ERROR_INVALID_PARAMETER);
    switch (option) {
    case O_HTTP_VERSION: case O_VERSION: {
        const u32 n[2] = { 1, option == O_VERSION ? 2 : 1 };    /* wininet's 1.2 */
        if (!to || *l < 8) { *l = 8; return inet_no(ERROR_INSUFFICIENT_BUFFER); }
        memcpy(G(void, to), n, 8);
        *l = 8;
        return 1;
    }
    case O_MAX_CONNECTIONS: case O_MAX_CONNECTIONS_1_0: v = limits[option - O_MAX_CONNECTIONS]; if (!v) v = option == O_MAX_CONNECTIONS ? 2 : 4; break;
    case O_CONNECTED_STATE: v = net_state() == NET_UP ? 1 : 2; break;           /* INTERNET_STATE_CONNECTED, _DISCONNECTED */
    case O_EXTENDED_ERROR: v = 0; break;
    case O_PROXY: {
        struct { u32 how, proxy, no_proxy; } *p = G(void, to);
        const inet_t *of = x ? inet_session(x) : NULL;
        const char *a = of && of->proxy ? of->proxy : NULL, *n = a ? of->no_proxy : NULL;
        const u32 unit = wide ? 2 : 1, need = sizeof *p + ((a ? strlen(a) + 1 : 0) + (n ? strlen(n) + 1 : 0)) * unit;
        if (!to || *l < need) { *l = need; return inet_no(ERROR_INSUFFICIENT_BUFFER); }
        *p = (typeof(*p)){ a ? 3 : 1, 0, 0 };
        u32 at = to + sizeof *p, room;
        if (a) { p->proxy = at; room = need; inet_give(a, strlen(a), at, (u32)(uintptr_t)&room, wide, false); at += (strlen(a) + 1) * unit; }
        if (n) { p->no_proxy = at; room = need; inet_give(n, strlen(n), at, (u32)(uintptr_t)&room, wide, false); }
        *l = need;
        return 1;
    }
    default:
        if (!x) return inet_no(option == O_USER_AGENT || option == O_CONNECT_TIMEOUT ? ERROR_INVALID_PARAMETER : INET_INVALID_OPTION);
        switch (option) {
        case O_CALLBACK: v = x->callback; break;
        case O_CONNECT_TIMEOUT: v = x->connect_ms; break;
        case O_CONNECT_RETRIES: v = 1; break;
        case O_CONNECT_BACKOFF: v = 0; break;
        case O_SEND_TIMEOUT: case O_DATA_SEND_TIMEOUT: v = x->send_ms; break;
        case O_RECEIVE_TIMEOUT: case O_DATA_RECEIVE_TIMEOUT: v = x->receive_ms; break;
        case O_HANDLE_TYPE: v = x->kind; break;
        case O_READ_BUFFER: v = NET_STREAM_IN; break;
        case O_WRITE_BUFFER: v = NET_STREAM_OUT; break;
        case O_PARENT: v = x->up ? x->up->handle : 0; break;
        case O_KEEP: v = 1; break;
        case O_REQUEST_FLAGS: v = 0; break;
        case O_OFFLINE: v = 0; break;
        case O_SECURITY_FLAGS: v = x->forgive | ((x->path ? x : c)->scheme == SCHEME_HTTPS ? 1u | (x->bits ? 0x20000000u : 0) : 0); break;       /* 128 bits, or more */
        case O_KEY_BITS: v = x->bits; break;
        case O_CONTEXT: v = x->context; break;
        case O_USERNAME: s = c->user ? c->user : ""; break;
        case O_PASSWORD: s = c->password ? c->password : ""; break;
        case O_PROXY_USER: s = c->proxy_user ? c->proxy_user : ""; break;
        case O_PROXY_PASSWORD: s = c->proxy_password ? c->proxy_password : ""; break;
        case O_USER_AGENT: s = inet_session(x)->agent; if (!s) s = ""; break;
        case O_URL: address_of(x, &b); s = b.at ? b.at : ""; break;
        case O_DATAFILE: return inet_no(INET_ITEM_NOT_FOUND);
        default: return inet_no(INET_INVALID_OPTION);
        }
    }
    if (s) { v = inet_give(s, strlen(s), to, length, wide, true); buf_free(&b); return v; }
    if (!to || *l < 4) { *l = 4; return inet_no(ERROR_INSUFFICIENT_BUFFER); }
    *G(u32, to) = v;
    *l = 4;
    return 1;
}
u32 ce_InternetQueryOptionA(u32 h, u32 option, u32 to, u32 length) { return query_option(h, option, to, length, false); }
u32 ce_InternetQueryOptionW(u32 h, u32 option, u32 to, u32 length) { return query_option(h, option, to, length, true); }

static u32 set_option(u32 h, u32 option, u32 from, u32 n, bool wide) {
    inet_t *x = h ? inet_get(h, 0) : NULL, *c = x && x->up && x->up->up ? x->up : x;
    if (h && !x) return 0;
    if (option == O_REFRESH || option == O_SETTINGS_CHANGED || option == O_END_SESSION) return 1;
    if (!from) return inet_no(ERROR_INVALID_PARAMETER);
    char **to = NULL;
    switch (option) {
    case O_USERNAME: to = c ? &c->user : NULL; break;
    case O_PASSWORD: to = c ? &c->password : NULL; break;
    case O_PROXY_USER: to = c ? &c->proxy_user : NULL; break;
    case O_PROXY_PASSWORD: to = c ? &c->proxy_password : NULL; break;
    case O_USER_AGENT: to = x ? &inet_session(x)->agent : NULL; break;
    case O_PROXY: {
        const struct { u32 how, proxy, no_proxy; } *p = G(const void, from);
        if (n != sizeof *p) return inet_no(INET_BAD_OPTION_LENGTH);
        if (!x) return 1;
        x = inet_session(x);
        inet_set(&x->proxy, p->how == 3 ? inet_text(p->proxy, wide) : NULL);
        inet_set(&x->no_proxy, p->how == 3 ? inet_text(p->no_proxy, wide) : NULL);
        return 1;
    }
    case O_HTTP_VERSION: return n == 8 ? 1 : inet_no(INET_BAD_OPTION_LENGTH);
    }
    if (to) { inet_set(to, inet_text_n(from, n ? n : ~0u, wide)); return 1; }
    if (n != 4) return inet_no(option > 128 ? INET_INVALID_OPTION : INET_BAD_OPTION_LENGTH);
    const u32 v = *G(const u32, from);
    switch (option) {
    case O_MAX_CONNECTIONS: case O_MAX_CONNECTIONS_1_0: limits[option - O_MAX_CONNECTIONS] = v; return 1;
    case O_CONNECTED_STATE: case O_CONNECT_RETRIES: case O_CONNECT_BACKOFF: case O_READ_BUFFER: case O_WRITE_BUFFER: return 1;
    case O_SECURITY_FLAGS: if (x) x->forgive = v & (FLAG_ANY_DATE | FLAG_ANY_NAME | SECURITY_ANY_AUTHORITY); return 1;
    case O_CONNECT_TIMEOUT: if (x) x->connect_ms = v; return 1;                 /* ~0: for ever */
    case O_SEND_TIMEOUT: case O_DATA_SEND_TIMEOUT: if (x) x->send_ms = v; return 1;
    case O_RECEIVE_TIMEOUT: case O_DATA_RECEIVE_TIMEOUT: if (x) x->receive_ms = v; return 1;
    case O_CONTEXT: if (x) x->context = v; return 1;
    case O_CALLBACK: if (x) x->callback = v; return 1;
    case O_HANDLE_TYPE: case O_PARENT: case O_KEEP: case O_REQUEST_FLAGS: case O_EXTENDED_ERROR: case O_URL: case O_VERSION: return inet_no(INET_OPTION_NOT_SETTABLE);
    }
    return inet_no(INET_INVALID_OPTION);
}
u32 ce_InternetSetOptionA(u32 h, u32 option, u32 from, u32 n) { return set_option(h, option, from, n, false); }
u32 ce_InternetSetOptionW(u32 h, u32 option, u32 from, u32 n) { return set_option(h, option, from, n, true); }
u32 ce_InternetSetOptionExA(u32 h, u32 option, u32 from, u32 n, u32 flags) { (void)flags; return set_option(h, option, from, n, false); }
u32 ce_InternetSetOptionExW(u32 h, u32 option, u32 from, u32 n, u32 flags) { (void)flags; return set_option(h, option, from, n, true); }

static u32 last_response(u32 error, u32 to, u32 length, bool wide) {
    if (error) *G(u32, error) = 0;
    return inet_give(said.text ? said.text : "", said.n, to, length, wide, false);
}
u32 ce_InternetGetLastResponseInfoA(u32 error, u32 to, u32 length) { return last_response(error, to, length, false); }
u32 ce_InternetGetLastResponseInfoW(u32 error, u32 to, u32 length) { return last_response(error, to, length, true); }

/* ---- is there a network ---- */

u32 ce_InternetGetConnectedState(u32 flags, u32 reserved) {
    (void)reserved;
    const bool up = net_state() == NET_UP;
    if (flags) *G(u32, flags) = up ? 2 : 0;     /* INTERNET_CONNECTION_LAN */
    if (!up) ce_last_error = 0;
    return up;
}
static u32 connected(u32 flags, u32 name, u32 n, bool wide) {
    static const char lan[] = "LAN Connection";
    if (name && n) { u32 room = n; const u32 k = sizeof lan - 1 < n - 1 ? sizeof lan - 1 : n - 1; inet_give(lan, k, name, (u32)(uintptr_t)&room, wide, false); }
    return ce_InternetGetConnectedState(flags, 0);
}
u32 ce_InternetGetConnectedStateExA(u32 flags, u32 name, u32 n, u32 reserved) { (void)reserved; return connected(flags, name, n, false); }
u32 ce_InternetGetConnectedStateExW(u32 flags, u32 name, u32 n, u32 reserved) { (void)reserved; return connected(flags, name, n, true); }
u32 ce_InternetGetConnectedStateEx(u32 flags, u32 name, u32 n, u32 reserved) { (void)reserved; return connected(flags, name, n, false); }
u32 ce_InternetAttemptConnect(u32 reserved) {
    (void)reserved;
    for (const u32 from = net_ms(); net_state() != NET_UP && net_coming() && net_ms() - from < 45000; ce_Sleep(5)) ce_net_poll();
    return net_state() == NET_UP ? 0 : (u32)INET_CANNOT_CONNECT;
}
u32 ce_InternetGoOnlineA(u32 url, u32 parent, u32 flags) { (void)url; (void)parent; (void)flags; return 1; }
u32 ce_InternetGoOnlineW(u32 url, u32 parent, u32 flags) { (void)url; (void)parent; (void)flags; return 1; }
u32 ce_InternetGoOnline(u32 url, u32 parent, u32 flags) { (void)url; (void)parent; (void)flags; return 1; }
u32 ce_InternetAutodial(u32 flags, u32 parent) { (void)flags; (void)parent; return 1; }
u32 ce_InternetAutodialHangup(u32 reserved) { (void)reserved; return 1; }
static u32 check(u32 url, u32 flags, bool wide) {
    url_t u;
    u32 e = 0;
    if (!url) return ce_InternetAttemptConnect(0) ? inet_no(INET_CANNOT_CONNECT) : 1;
    char *s = inet_text(url, wide), *host = NULL;
    if (!s || !url_split(s, strlen(s), false, &u) || !(host = url_piece(s, u.host))) e = INET_INVALID_URL;
    inet_t *x = e || !(flags & 1) ? NULL : inet_new(INET_SESSION, NULL, 0);
    if (x) { net_sock_t *link; e = inet_dial(x, host, 0, u.port, &link); if (link) net_close(link); inet_drop(x); }
    else if (!e) e = ce_InternetAttemptConnect(0);
    inet_set(&s, NULL);
    inet_set(&host, NULL);
    return e ? inet_no(e) : 1;
}
u32 ce_InternetCheckConnectionA(u32 url, u32 flags, u32 reserved) { (void)reserved; return check(url, flags, false); }
u32 ce_InternetCheckConnectionW(u32 url, u32 flags, u32 reserved) { (void)reserved; return check(url, flags, true); }
u32 ce_InternetErrorDlg(u32 window, u32 h, u32 error, u32 flags, u32 data) { (void)window; (void)h; (void)error; (void)flags; (void)data; return ERROR_CANCELLED; }
u32 ce_InternetConfirmZoneCrossing(u32 window, u32 from, u32 to, u32 post) { (void)window; (void)from; (void)to; (void)post; return 0; }
u32 ce_InternetConfirmZoneCrossingA(u32 window, u32 from, u32 to, u32 post) { (void)window; (void)from; (void)to; (void)post; return 0; }
u32 ce_InternetConfirmZoneCrossingW(u32 window, u32 from, u32 to, u32 post) { (void)window; (void)from; (void)to; (void)post; return 0; }
u32 ce_InternetLockRequestFile(u32 h, u32 to) { (void)h; (void)to; return inet_no(ERROR_FILE_NOT_FOUND); }
u32 ce_InternetUnlockRequestFile(u32 lock) { (void)lock; return inet_no(ERROR_FILE_NOT_FOUND); }

/* ---- the cache: there is none ---- */

#define NONE(name, error) u32 ce_##name(void) { return inet_no(error); }
#define NONE2(name, error) NONE(name##A, error) NONE(name##W, error)
NONE2(GetUrlCacheEntryInfo, ERROR_FILE_NOT_FOUND)
NONE2(GetUrlCacheEntryInfoEx, ERROR_FILE_NOT_FOUND)
NONE2(SetUrlCacheEntryInfo, ERROR_FILE_NOT_FOUND)
NONE2(RetrieveUrlCacheEntryFile, ERROR_FILE_NOT_FOUND)
NONE2(RetrieveUrlCacheEntryStream, ERROR_FILE_NOT_FOUND)
NONE(UnlockUrlCacheEntryFile, ERROR_FILE_NOT_FOUND)
NONE2(UnlockUrlCacheEntryFile, ERROR_FILE_NOT_FOUND)
NONE2(DeleteUrlCacheEntry, ERROR_FILE_NOT_FOUND)
NONE(DeleteUrlCacheEntry, ERROR_FILE_NOT_FOUND)
NONE2(CreateUrlCacheEntry, ERROR_NOT_ENOUGH_MEMORY)
NONE2(CommitUrlCacheEntry, ERROR_FILE_NOT_FOUND)
NONE2(FindFirstUrlCacheEntry, ERROR_NO_MORE_ITEMS)
NONE2(FindNextUrlCacheEntry, ERROR_NO_MORE_ITEMS)
NONE(FindCloseUrlCache, ERROR_INVALID_PARAMETER)
