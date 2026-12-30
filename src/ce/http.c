/*
 * pico-pxa: wininet.dll: HTTP/1.1 (RFC 9110, 9112) for programs of Windows CE.
 * SPDX-License-Identifier: MIT
 *
 * The answer's body goes from the stream to the program: nothing here holds more than the stream's ring. A stream that
 * is still good after an answer is kept, one in a session; the server may have closed it: then a new one is made.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "gwe_api.h"
#include "inet.h"

enum { HOW_REPLACE = (int)0x80000000, HOW_COMMA = 0x40000000, HOW_ADD = 0x20000000, HOW_NEW = 0x10000000, HOW_SEMICOLON = 0x01000000 };
enum { MOST = 65536, REDIRECTS = 10, SERVER = 1, PROXY = 2 };

/* ---- headers: lines with CR LF ---- */

/* The which'th of that name: where its line is, how long, and where its value is; NULL */
static char *find(const buf_t *b, const char *name, u32 which, u32 *n, char **value, u32 *n_value) {
    const u32 k = strlen(name);
    for (char *s = b->at, *end; s && *s; s = end) {
        end = strchr(s, '\n');
        end = end ? end + 1 : s + strlen(s);
        if (strncasecmp(s, name, k) || s[k] != ':' || which--) continue;
        char *v = s + k + 1, *w = end;
        while (v < w && (*v == ' ' || *v == '\t')) v++;
        while (w > v && (uint8_t)w[-1] <= ' ') w--;
        *n = (u32)(end - s);
        *value = v;
        *n_value = (u32)(w - v);
        return s;
    }
    return NULL;
}
static char *value_of(const buf_t *b, const char *name) {       /* a copy; NULL: there is none */
    u32 n, k;
    char *v;
    return find(b, name, 0, &n, &v, &k) ? url_piece(v, (piece_t){ 0, k }) : NULL;
}
static bool says(const buf_t *b, const char *name, const char *word) {          /* one of the words with commas between */
    const u32 k = strlen(word);
    char *v;
    for (u32 i = 0, n, m; find(b, name, i, &n, &v, &m); i++)
        for (u32 j = 0; j + k <= m; j++) if (!strncasecmp(v + j, word, k) && (!j || strchr(", \t", v[j - 1])) && (j + k == m || strchr(",; \t", v[j + k]))) return true;
    return false;
}
static void take_out(buf_t *b, char *line, u32 n) { memmove(line, line + n, b->n - (u32)(line - b->at) - n + 1); b->n -= n; }
static void remove_all(buf_t *b, const char *name) { char *s, *v; for (u32 n, m; (s = find(b, name, 0, &n, &v, &m)); ) take_out(b, s, n); }
static u32 one_header(buf_t *b, const char *s, u32 n, u32 how) {
    char name[64], *v, *line;
    u32 k = 0, m, is;
    while (k < n && s[k] != ':' && k < sizeof name - 1) { if ((uint8_t)s[k] <= ' ') return HTTP_INVALID_HEADER; name[k] = s[k]; k++; }
    name[k] = 0;
    if (!k || k == n || s[k] != ':') return HTTP_INVALID_HEADER;
    const char *to = s + k + 1, *end = s + n;
    while (to < end && (*to == ' ' || *to == '\t')) to++;
    line = find(b, name, 0, &m, &v, &is);
    if (line && how & HOW_NEW) return HTTP_HEADER_EXISTS;
    if (line && how & (HOW_COMMA | HOW_SEMICOLON)) {
        char *old = url_piece(v, (piece_t){ 0, is });
        if (!old) return ERROR_NOT_ENOUGH_MEMORY;
        take_out(b, line, m);
        buf_text(b, name);
        buf_text(b, ": ");
        buf_text(b, old);
        buf_text(b, how & HOW_COMMA ? ", " : "; ");
        plat_free(old);
    } else {
        if (how & HOW_REPLACE) {
            if (!line && !(how & HOW_ADD)) return HTTP_HEADER_NOT_FOUND;
            if (line) take_out(b, line, m);
            if (to == end) return 0;
        }
        buf_text(b, name);
        buf_text(b, ": ");
    }
    buf_add(b, to, (u32)(end - to));
    buf_text(b, "\r\n");
    return b->short_of ? ERROR_NOT_ENOUGH_MEMORY : 0;
}
u32 http_headers(inet_t *r, const char *s, u32 how) {
    u32 e = 0;
    while (s && *s && !e) {
        const u32 n = strcspn(s, "\r\n");
        if (n) e = one_header(&r->ask, s, n, how);
        s += n + strspn(s + n, "\r\n");
    }
    return e;
}

/* ---- which way ---- */

static bool fits(const char *mask, u32 n, const char *s) {      /* with * */
    if (!n) return !*s;
    if (*mask == '*') { do if (fits(mask + 1, n - 1, s)) return true; while (*s++); return false; }
    return *s && (*mask | 32) == (*s | 32) && fits(mask + 1, n - 1, s + 1);
}
static bool past_the_proxy(const char *list, const char *host) {
    while (list && *list) {
        const u32 n = strcspn(list, "; \t\r\n");
        if (n == 7 && !strncasecmp(list, "<local>", 7) ? !strchr(host, '.') : n && fits(list, n, host)) return true;
        list += n + strspn(list + n, "; \t\r\n");
    }
    return false;
}
/* "host:80", "http=host:80;ftp=other:80", "http://host:80" */
static char *the_proxy(const inet_t *s, const char *host, bool secure, u32 *port) {
    if (!s->proxy || !*s->proxy || past_the_proxy(s->no_proxy, host)) return NULL;
    for (const char *p = s->proxy; *p; ) {
        u32 n = strcspn(p, "; ");
        const char *at = p, *eq = memchr(p, '=', n), *end = p + n;
        p = end + strspn(end, "; ");
        if (eq) { if (eq - at != 4 + secure || strncasecmp(at, "https", 4 + secure)) continue; at = eq + 1; }
        if (end - at > 7 && !strncasecmp(at, "http://", 7)) at += 7;
        n = strcspn(at, ":/; ");
        *port = at[n] == ':' ? strtoul(at + n + 1, NULL, 10) & 0xffff : 80;
        return n ? url_piece(at, (piece_t){ 0, n }) : NULL;
    }
    return NULL;
}
/* The stream of the answer before goes back, or ends */
static void release(inet_t *r) {
    inet_t *s = inet_session(r);
    if (!r->link) return;
    if (!r->keep || s->closed || !r->idle.where || r->link->stage != NET_OPEN || r->link->ended || ring_used(&r->link->rx)) { inet_hang_up(r, &r->link); return; }
    if (s->idle.link) inet_close(s->idle.link);
    inet_set(&s->idle.where, r->idle.where);
    s->idle.link = r->link;
    r->link = NULL;
    r->idle.where = NULL;
}
static void user_and_password(buf_t *b, const char *header, const char *user, const char *password);
static u32 tunnel(inet_t *r) {                  /* the proxy only passes on what comes */
    const inet_t *c = r->up;
    buf_t b = { 0 };
    char to[8];
    snprintf(to, sizeof to, ":%u", (unsigned)(r->port & 0xffff));
    for (u32 i = 0; i < 2; i++) { buf_text(&b, i ? " HTTP/1.1\r\nHost: " : "CONNECT "); buf_text(&b, r->host); buf_text(&b, to); }
    buf_text(&b, "\r\n");
    if (c->proxy_user && *c->proxy_user) user_and_password(&b, "Proxy-Authorization", c->proxy_user, c->proxy_password);
    buf_text(&b, "\r\n");
    u32 e = b.short_of ? ERROR_NOT_ENOUGH_MEMORY : inet_send(r, r->link, b.at, b.n), status = 0;
    for (u32 line = b.n = 0; !e; line = b.n) {  /* up to an empty line */
        e = inet_line(r, r->link, &b, MOST);
        if (!e && !line) status = !strncmp(b.at, "HTTP/", 5) && strchr(b.at, ' ') ? strtoul(strchr(b.at, ' '), NULL, 10) : 0;
        if (!e && b.n - line <= 2) break;
        if (b.n > MOST) e = HTTP_INVALID_RESPONSE;
    }
    if (!e && status / 100 != 2) { snprintf(to, sizeof to, "%u", (unsigned)(status & 0xffff)); plat_debug("wininet: the proxy lets https not through: "); plat_debug(to); plat_debug("\n"); e = INET_CANNOT_CONNECT; }
    buf_free(&b);
    return e;
}
static u32 get_link(inet_t *r, bool *by_proxy, bool new) {    /* new: what the program writes itself cannot be sent twice */
    inet_t *s = inet_session(r);
    u32 port = r->port;
    const bool secure = r->scheme == SCHEME_HTTPS;
    char *host = the_proxy(s, r->host, secure, &port), t[24];
    buf_t where = { 0 };                        /* what has to be the same for a stream to be used again */
    *by_proxy = host != NULL;
    if (!host) { host = inet_copy(r->host); port = r->port; }
    if (!host) return ERROR_NOT_ENOUGH_MEMORY;
    r->again = false;
    inet_poll(s->idle.link);
    buf_text(&where, host);
    snprintf(t, sizeof t, ":%u", (unsigned)(port & 0xffff));
    buf_text(&where, t);
    if (secure) {
        snprintf(t, sizeof t, " %x %u ", (unsigned)r->forgive, (unsigned)(r->port & 0xffff));
        buf_text(&where, t);
        buf_text(&where, r->host);
    }
    if (where.short_of) { buf_free(&where); plat_free(host); return ERROR_NOT_ENOUGH_MEMORY; }
    if (s->idle.link && !strcasecmp(s->idle.where, where.at)) {
        r->link = s->idle.link;
        s->idle.link = NULL;
        if (!new && r->link->stage == NET_OPEN && !r->link->ended && !ring_used(&r->link->rx)) r->again = true;
        else { inet_close(r->link); r->link = NULL; }
    }
    inet_set(&r->idle.where, where.at);         /* for release() */
    u32 e = 0;
    if (!r->link) {
        e = inet_dial(r, host, 0, port, &r->link);
        if (!e && secure && *by_proxy) e = tunnel(r);
        if (!e && secure) e = inet_secure(r, &r->link, r->host, where.at);
    }
    plat_free(host);
    if (secure) *by_proxy = false;              /* what goes through it is not for it */
    r->bits = !e && secure ? tls_bits(r->link) : 0;
    return e;
}

/* ---- the request ---- */

inet_t *http_open(inet_t *c, char *verb, char *path, const char *version, const char *referer, u32 flags, u32 context) {
    inet_t *r = inet_new(INET_REQUEST, c, context);
    buf_t b = { 0 };
    if (r) {
        if (!path || (*path != '/' && *path != '*')) buf_text(&b, "/");
        for (const char *p = path; p && *p; p++) { char t[4]; if ((uint8_t)*p <= ' ' || (uint8_t)*p >= 0x7f) { snprintf(t, sizeof t, "%%%02X", (uint8_t)*p); buf_text(&b, t); } else buf_add(&b, p, 1); }
        r->path = b.at;
        r->verb = verb && *verb ? verb : inet_copy("GET");
        if (r->verb == verb) verb = NULL;
        r->flags = flags | (c->flags & FLAG_SECURE);
        r->host = inet_copy(c->host);
        r->port = c->port;
        r->scheme = r->flags & FLAG_SECURE ? SCHEME_HTTPS : c->scheme;
        r->forgive |= flags & (FLAG_ANY_DATE | FLAG_ANY_NAME);
        if (r->scheme == SCHEME_FTP) r->scheme = SCHEME_HTTP;
        r->old = version && !strcasecmp(version, "HTTP/1.0");
        if (referer && *referer) { buf_text(&r->ask, "Referer: "); buf_text(&r->ask, referer); buf_text(&r->ask, "\r\n"); }
        if (!r->path || !r->verb || !r->host || b.short_of || r->ask.short_of) { inet_drop(r); r = NULL; ce_last_error = ERROR_NOT_ENOUGH_MEMORY; }
    }
    inet_set(&verb, NULL);
    inet_set(&path, NULL);
    return r;
}
static void user_and_password(buf_t *b, const char *header, const char *user, const char *password) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    buf_t t = { 0 };
    buf_text(&t, user);
    buf_text(&t, ":");
    if (password) buf_text(&t, password);
    buf_text(b, header);
    buf_text(b, ": Basic ");
    for (u32 i = 0; i < t.n; i += 3) {
        const uint8_t *s = (const uint8_t *)t.at + i;   /* there is a 0 after it */
        const u32 left = t.n - i, v = (u32)s[0] << 16 | (left > 1 ? (u32)s[1] << 8 : 0) | (left > 2 ? s[2] : 0);
        const char q[4] = { digits[v >> 18], digits[v >> 12 & 63], left > 1 ? digits[v >> 6 & 63] : '=', left > 2 ? digits[v & 63] : '=' };
        buf_add(b, q, 4);
    }
    buf_text(b, "\r\n");
    buf_free(&t);
}
static bool has(const inet_t *r, const char *name) { char *v; u32 n, m; return find(&r->ask, name, 0, &n, &v, &m) != NULL; }
static u32 send_request(inet_t *r, const void *data, u32 n, u32 total, bool more) {
    const inet_t *c = r->up, *s = inet_session(r);
    const bool home = !strcasecmp(r->host, c->host);            /* it was not sent elsewhere: the password is for there */
    bool by_proxy;
    buf_t b = { 0 };
    char t[32];
    r->answered = r->ended = r->sized = false;
    r->error = r->status = 0;
    r->at = r->left = r->size = 0;
    buf_free(&r->answer);
    u32 e = get_link(r, &by_proxy, more);
    if (e) return e;
    snprintf(t, sizeof t, ":%u", (unsigned)(r->port & 0xffff));
    const char *port = r->port == (r->scheme == SCHEME_HTTPS ? 443 : 80) ? "" : t;
    buf_text(&b, r->verb);
    buf_text(&b, " ");
    if (by_proxy) { buf_text(&b, "http://"); buf_text(&b, r->host); buf_text(&b, port); }
    buf_text(&b, r->path);
    buf_text(&b, r->old ? " HTTP/1.0\r\n" : " HTTP/1.1\r\n");
    if (!has(r, "User-Agent") && s->agent && *s->agent) { buf_text(&b, "User-Agent: "); buf_text(&b, s->agent); buf_text(&b, "\r\n"); }
    if (!has(r, "Host")) { buf_text(&b, "Host: "); buf_text(&b, r->host); buf_text(&b, port); buf_text(&b, "\r\n"); }
    if (r->ask.n) buf_add(&b, r->ask.at, r->ask.n);
    if (!has(r, "Content-Length") && !says(&r->ask, "Transfer-Encoding", "chunked") && (total || (!more && (!strcasecmp(r->verb, "POST") || !strcasecmp(r->verb, "PUT"))))) {
        snprintf(t, sizeof t, "Content-Length: %u\r\n", (unsigned)total);
        buf_text(&b, t);
    }
    if (!has(r, "Connection")) buf_text(&b, by_proxy ? "Proxy-Connection: Keep-Alive\r\n" : "Connection: Keep-Alive\r\n");
    if (r->flags & (u32)(FLAG_RELOAD | FLAG_PRAGMA_NOCACHE) && !has(r, "Cache-Control") && !has(r, "Pragma")) buf_text(&b, "Cache-Control: no-cache\r\nPragma: no-cache\r\n");
    if (!(r->flags & FLAG_NO_COOKIES) && !has(r, "Cookie")) {
        buf_t cookies = { 0 };
        cookies_for(r->host, r->path, r->scheme == SCHEME_HTTPS, &cookies);
        if (cookies.n) { buf_text(&b, "Cookie: "); buf_add(&b, cookies.at, cookies.n); buf_text(&b, "\r\n"); }
        buf_free(&cookies);
    }
    if (((r->shown | c->shown) & SERVER || more) && home && c->user && *c->user && !(r->flags & FLAG_NO_AUTH) && !has(r, "Authorization")) user_and_password(&b, "Authorization", c->user, c->password);
    if (((r->shown | c->shown) & PROXY || more) && by_proxy && c->proxy_user && *c->proxy_user && !has(r, "Proxy-Authorization")) user_and_password(&b, "Proxy-Authorization", c->proxy_user, c->proxy_password);
    buf_text(&b, "\r\n");
    const u32 bytes = b.n + n;
    inet_tell(r, ON_SENDING, NULL);
    e = b.short_of ? ERROR_NOT_ENOUGH_MEMORY : r->closed ? INET_CANCELLED : inet_send(r, r->link, b.at, b.n);
    buf_free(&b);
    if (!e && n) e = inet_send(r, r->link, data, n);
    if (!e) inet_tell_word(r, ON_SENT, bytes);
    return e;
}

/* ---- the answer ---- */

static u32 read_head(inet_t *r) {
    buf_t *b = &r->answer;
    inet_tell(r, ON_RECEIVING, NULL);
    do {                                        /* past what only says that it will come: 100 */
        u32 line = 0, e;
        buf_free(b);
        for (;;) {
            if ((e = inet_line(r, r->link, b, MOST))) return e;
            u32 n = b->n;
            while (n > line && (b->at[n - 1] == '\n' || b->at[n - 1] == '\r')) n--;
            b->at[b->n = n] = 0;
            if (n == line) { if (line) break; continue; }       /* empty ones before the first */
            if (line && (b->at[line] == ' ' || b->at[line] == '\t')) {          /* the one before goes on */
                memmove(b->at + line - 2, b->at + line, n - line + 1);
                b->n -= 2;
            }
            if (!line) {
                char *s = b->at;
                if (!strncasecmp(s, "HTTP/", 5) || !strncasecmp(s, "ICY ", 4)) s = strchr(s, ' '); else s = NULL;
                r->status = s ? strtoul(s, NULL, 10) : 0;
                if (r->status < 100 || r->status > 999) return HTTP_INVALID_RESPONSE;
            }
            buf_text(b, "\r\n");
            line = b->n;
            if (line > MOST) return HTTP_INVALID_RESPONSE;
        }
        if (b->short_of) return ERROR_NOT_ENOUGH_MEMORY;
    } while (r->status < 200 && r->status != 101);
    inet_tell_word(r, ON_RECEIVED, b->n + 2);
    char *v;
    u32 n, m;
    for (u32 i = 0; !(r->flags & FLAG_NO_COOKIES) && find(b, "Set-Cookie", i, &n, &v, &m); i++) {
        char *t = url_piece(v, (piece_t){ 0, m });
        if (t) { cookie_set(r->host, r->path, t); plat_free(t); }
    }
    const bool one = !strncmp(b->at, "HTTP/1.", 7) && b->at[7] >= '1' && !r->old;
    r->keep = !says(b, "Connection", "close") && !says(b, "Proxy-Connection", "close") && !says(&r->ask, "Connection", "close") &&
              (one || says(b, "Connection", "keep-alive") || says(b, "Proxy-Connection", "keep-alive"));
    r->answered = true;
    r->chunk = 0;
    r->left = 0;
    char *length = value_of(b, "Content-Length");
    if (length) { r->size = strtoull(length, NULL, 10); r->sized = true; plat_free(length); }
    if (!strcasecmp(r->verb, "HEAD") || r->status == 204 || r->status == 304 || r->status < 200) r->body = BODY_NONE;
    else if (says(b, "Transfer-Encoding", "chunked")) { r->body = BODY_CHUNKED; r->sized = false; }
    else if (r->sized) { r->body = BODY_LENGTH; r->left = r->size; }
    else { r->body = BODY_TO_THE_END; r->keep = false; }
    if (r->body == BODY_NONE || (r->body == BODY_LENGTH && !r->left)) { r->ended = true; release(r); }
    return 0;
}
static void skip_body(inet_t *r) {              /* a short one, so that the stream can go on */
    u32 n, all = 0;
    while (all < 32768 && !r->ended && !body_ready(r, true, &n) && n) all += body_take(r, NULL, n);
    if (!r->ended) r->keep = false;
    release(r);
}
/* Does the answer ask for another request? repeat: the data can be sent again; *drop: it is not to be. ~0: no; else 0 or the error */
static u32 follow(inet_t *r, bool repeat, bool *drop) {
    const inet_t *c = r->up;
    *drop = false;
    if ((r->status == 401 && !(r->shown & SERVER) && c->user && *c->user && !(r->flags & FLAG_NO_AUTH) && !strcasecmp(r->host, c->host) && !has(r, "Authorization") && says(&r->answer, "WWW-Authenticate", "Basic")) ||
        (r->status == 407 && !(r->shown & PROXY) && c->proxy_user && *c->proxy_user && says(&r->answer, "Proxy-Authenticate", "Basic"))) {
        const uint8_t whose = r->status == 401 ? SERVER : PROXY;
        if (!repeat || r->up->shown & whose) return ~0u;
        r->shown |= whose;
        skip_body(r);
        return 0;
    }
    if (r->shown & ~r->up->shown && r->status != 401 && r->status != 407) r->up->shown |= r->shown;       /* that was right: the next ones say it at once */
    const bool same = r->status == 307 || r->status == 308;
    if (!(same || (r->status >= 301 && r->status <= 303)) || r->flags & FLAG_NO_REDIRECT) return ~0u;
    const bool head = !strcasecmp(r->verb, "HEAD"), get = head || !strcasecmp(r->verb, "GET");
    if (same && !get && !repeat) return ~0u;
    char *to = value_of(&r->answer, "Location"), *new = NULL;
    url_t u;
    if (!to || !*to) { inet_set(&to, NULL); return ~0u; }
    buf_t base = { 0 };
    char t[8];
    snprintf(t, sizeof t, ":%u", (unsigned)(r->port & 0xffff));
    buf_text(&base, r->scheme == SCHEME_HTTPS ? "https://" : "http://");
    buf_text(&base, r->host);
    buf_text(&base, t);
    buf_text(&base, r->path);
    if (!base.short_of) new = url_join(base.at, to, 0);
    buf_free(&base);
    plat_free(to);
    u32 e = !new || !url_split(new, strlen(new), false, &u) ? INET_INVALID_URL : ++r->redirects > REDIRECTS ? HTTP_REDIRECT_FAILED : u.scheme != SCHEME_HTTP && u.scheme != SCHEME_HTTPS ? HTTP_REDIRECT_FAILED :
            u.scheme == SCHEME_HTTP && r->scheme == SCHEME_HTTPS && !(r->flags & FLAG_TO_HTTP) ? INET_REDIR_TO_HTTP : 0;
    if (!e) {
        skip_body(r);
        inet_tell(r, ON_REDIRECT, new);
        if (r->closed) e = INET_CANCELLED;
    }
    if (!e) {
        for (u32 i = 0; i < u.extra.n; i++) if (new[u.extra.at + i] == '#') u.extra.n = i;
        u.path.n += u.extra.n;
        inet_set(&r->host, url_piece(new, u.host));
        inet_set(&r->path, url_piece(new, u.path));
        r->port = u.port;
        r->scheme = (u32)u.scheme;
        remove_all(&r->ask, "Host");
        if (!same && !get) {
            inet_set(&r->verb, inet_copy("GET"));
            *drop = true;
            remove_all(&r->ask, "Content-Length");
            remove_all(&r->ask, "Content-Type");
            remove_all(&r->ask, "Transfer-Encoding");
        }
        if (!r->host || !r->path || !r->verb) e = ERROR_NOT_ENOUGH_MEMORY;
    }
    inet_set(&new, NULL);
    return e;
}
static u32 exchange(inet_t *r, const void *data, u32 n, u32 total, bool more) {
    for (bool drop;;) {
        u32 e = send_request(r, data, n, total, more);
        if (!e && more) return 0;
        if (!e) e = read_head(r);
        if (e && e != INET_CANCELLED && e != INET_TIMEOUT && r->again && !r->answer.n) { r->keep = false; release(r); continue; }       /* the server had closed it */
        if (!e) { e = follow(r, true, &drop); if (e == ~0u) return 0; }
        if (e) { r->keep = false; release(r); return e; }
        if (drop) n = total = 0;
    }
}
u32 http_send(inet_t *r, const char *headers, const void *data, u32 n, u32 total, bool more) {
    u32 e = http_headers(r, headers, (u32)(HOW_ADD | HOW_REPLACE));
    if (e) return e;
    r->keep = r->keep && r->ended;
    release(r);
    r->redirects = 0;
    r->shown = 0;
    r->writes = false;
    e = exchange(r, data, n, total, more);
    r->writes = !e && more;
    r->sent = !e;
    return e;
}
u32 http_answer(inet_t *r) {                    /* after InternetWriteFile() */
    bool drop;
    if (!r->writes || !r->link) return INET_WRONG_STATE;
    r->writes = false;
    u32 e = read_head(r);
    if (!e) { e = follow(r, false, &drop); if (e == ~0u) return 0; if (!e) return exchange(r, NULL, 0, 0, false); }
    r->keep = false;
    release(r);
    return e;
}
u32 http_seek(inet_t *r, uint64_t to) {
    buf_t range = { 0 }, answer = r->answer;                   /* the program's: it stays as it was */
    const u32 status = r->status;
    const uint64_t size = r->size;
    const bool sized = r->sized;
    if (strcasecmp(r->verb, "GET") || r->body == BODY_NONE || (sized && to > size)) return INET_INVALID_OPERATION;
    if (sized && to == size) { r->keep = r->keep && r->ended; release(r); r->at = to; r->ended = true; r->error = 0; return 0; }
    buf_text(&range, "Range: bytes=");
    buf_number(&range, to, 1);
    buf_text(&range, "-");
    u32 e = range.short_of ? ERROR_NOT_ENOUGH_MEMORY : http_headers(r, range.at, (u32)(HOW_ADD | HOW_REPLACE));
    buf_free(&range);
    r->answer = (buf_t){ 0 };
    r->keep = r->keep && r->ended;
    release(r);
    if (!e) e = exchange(r, NULL, 0, 0, false);
    remove_all(&r->ask, "Range");
    if (!e && r->status == 206) r->at = to;
    else if (!e && r->status == 200) {          /* it knows no ranges: past what is before */
        u32 n = 1;
        while (!e && r->at < to && n) { e = body_ready(r, true, &n); if (!e) body_take(r, NULL, to - r->at < n ? (u32)(to - r->at) : n); }
        if (!e && r->at < to) e = INET_ABORTED;
    } else if (!e) e = INET_INVALID_OPERATION;
    buf_free(&r->answer);
    r->answer = answer;
    r->status = status;
    r->size = size;
    r->sized = sized;
    return e;
}

/* ---- the body, also of a file by FTP ---- */

static void finish(inet_t *r, u32 error) {
    r->ended = true;
    r->error = error;
    if (r->kind == INET_FTP_FILE) ftp_transfer_ends(r);
    else if (r->kind == INET_REQUEST) { if (error) r->keep = false; release(r); }
}
/* The lines before, between and after the chunks. false: there is not a whole one yet */
static bool chunk_line(inet_t *r) {
    enum { SIZE, AFTER, TRAILER, LONGEST = 1024 };
    net_ring_t *rx = &r->link->rx;
    char s[24] = "";
    const uint8_t *p;
    u32 n = 0, k;
    for (bool found = false; !found; ) {
        if (!(k = ring_piece(rx, n, &p))) { if (n > LONGEST) finish(r, HTTP_INVALID_RESPONSE); return n > LONGEST; }
        const uint8_t *end = memchr(p, '\n', k);
        found = end != NULL;
        n += end ? (u32)(end - p) + 1 : k;
    }
    k = ring_get(rx, s, n < sizeof s - 1 ? n : sizeof s - 1, true);
    ring_get(rx, NULL, n, false);
    s[k] = 0;
    const bool empty = s[0] == '\n' || (s[0] == '\r' && s[1] == '\n');
    if (r->chunk == TRAILER) { if (empty) finish(r, 0); return true; }
    if (r->chunk == AFTER) { r->chunk = SIZE; if (!empty) finish(r, HTTP_INVALID_RESPONSE); return true; }
    char *end;
    r->left = strtoull(s, &end, 16);
    if (end == s) finish(r, HTTP_INVALID_RESPONSE);
    r->chunk = r->left ? AFTER : TRAILER;
    return true;
}
u32 body_ready(inet_t *r, bool wait, u32 *n) {
    for (*n = 0;;) {
        if (r->closed) return INET_CANCELLED;
        if (r->ended) return r->error;
        if (r->body == BODY_MEMORY) { *n = r->memory.n - (u32)r->at; return 0; }
        if (!r->link) { finish(r, INET_ABORTED); continue; }
        if (r->body == BODY_CHUNKED && !r->left && chunk_line(r)) continue;
        const u32 here = ring_used(&r->link->rx);
        if (here && (r->body != BODY_CHUNKED || r->left)) { *n = r->body != BODY_TO_THE_END && here > r->left ? (u32)r->left : here; return 0; }
        const u32 from = plat_ticks();
        for (bool first = true;; first = false) {               /* until there is more than that */
            inet_poll(r->link);
            if (r->closed) return INET_CANCELLED;
            if (!r->link || ring_used(&r->link->rx) != here) break;
            if (r->link->stage == NET_FAILED || r->link->ended) {
                const bool torn = r->link->stage == NET_FAILED;
                finish(r, r->body == BODY_TO_THE_END && !torn ? 0 : torn ? INET_RESET : INET_ABORTED);
                break;
            }
            if (!wait && first) return ERROR_IO_PENDING;
            if (plat_ticks() - from >= r->receive_ms) return INET_TIMEOUT;
            ce_Sleep(1);
        }
    }
}
u32 body_take(inet_t *r, void *to, u32 n) {
    if (r->body == BODY_MEMORY) { if (to) memcpy(to, r->memory.at + r->at, n); r->at += n; return n; }
    n = ring_get(&r->link->rx, to, n, false);
    r->at += n;
    if (r->body != BODY_TO_THE_END) r->left -= n;
    if (r->body == BODY_LENGTH && !r->left) finish(r, 0);
    return n;
}

/* ---- the program's side ---- */

static u32 open_request(u32 h, u32 verb, u32 path, u32 version, u32 referer, u32 accept, u32 flags, u32 context, bool wide) {
    inet_t *c = inet_get(h, 0);
    if (!c) return 0;
    if (c->kind != INET_HTTP) return inet_no(INET_WRONG_TYPE);
    char *v = inet_text(version, wide), *from = inet_text(referer, wide);
    inet_t *r = http_open(c, inet_text(verb, wide), inet_text(path, wide), v, from, flags, context);
    inet_set(&v, NULL);
    inet_set(&from, NULL);
    if (!r) return 0;
    for (const u32 *a = accept ? G(const u32, accept) : NULL; a && *a; a++) {
        char *t = inet_text(*a, wide);
        buf_t b = { 0 };
        if (t && *t) { buf_text(&b, "Accept: "); buf_text(&b, t); if (b.at) http_headers(r, b.at, HOW_ADD | HOW_COMMA); }
        buf_free(&b);
        inet_set(&t, NULL);
    }
    inet_created(r);
    return r->closed ? inet_no(INET_CANCELLED) : r->handle;
}
u32 ce_HttpOpenRequestA(u32 h, u32 verb, u32 path, u32 version, u32 referer, u32 accept, u32 flags, u32 context) { return open_request(h, verb, path, version, referer, accept, flags, context, false); }
u32 ce_HttpOpenRequestW(u32 h, u32 verb, u32 path, u32 version, u32 referer, u32 accept, u32 flags, u32 context) { return open_request(h, verb, path, version, referer, accept, flags, context, true); }

static u32 add_headers(u32 h, u32 headers, u32 n, u32 how, bool wide) {
    inet_t *r = inet_get(h, INET_REQUEST);
    char *s = r ? inet_text_n(headers, n, wide) : NULL;
    if (!r) return 0;
    const u32 e = s && *s ? http_headers(r, s, how) : ERROR_INVALID_PARAMETER;
    inet_set(&s, NULL);
    return e ? inet_no(e) : 1;
}
u32 ce_HttpAddRequestHeadersA(u32 h, u32 headers, u32 n, u32 how) { return add_headers(h, headers, n, how, false); }
u32 ce_HttpAddRequestHeadersW(u32 h, u32 headers, u32 n, u32 how) { return add_headers(h, headers, n, how, true); }

static u32 send_job(u32 *a) {
    const u32 e = http_send((inet_t *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1], G(const void, a[2]), a[3], a[4], a[5]);
    return e ? inet_no(e) : 1;
}
static u32 send_it(u32 h, u32 headers, u32 n_headers, u32 data, u32 n, u32 total, bool more, bool wide) {
    inet_t *r = inet_get(h, INET_REQUEST);
    if (!r) return 0;
    if (r->busy || r->writes) return inet_no(INET_WRONG_STATE);
    const u32 a[] = { (u32)(uintptr_t)r, (u32)(uintptr_t)inet_text_n(headers, n_headers, wide), data, data ? n : 0, total, more };
    return inet_run(r, send_job, a, 6, 2);
}
u32 ce_HttpSendRequestA(u32 h, u32 headers, u32 n_headers, u32 data, u32 n) { return send_it(h, headers, n_headers, data, n, data ? n : 0, false, false); }
u32 ce_HttpSendRequestW(u32 h, u32 headers, u32 n_headers, u32 data, u32 n) { return send_it(h, headers, n_headers, data, n, data ? n : 0, false, true); }
typedef struct { u32 bytes, next, headers, n_headers, headers_total, at, n, total, low, high; } buffers_t;      /* INTERNET_BUFFERS */
static u32 send_more(u32 h, u32 in, bool wide) {
    const buffers_t *b = in ? G(const buffers_t, in) : NULL;
    if (b && b->bytes != sizeof *b) return inet_no(ERROR_INVALID_PARAMETER);
    return b ? send_it(h, b->headers, b->n_headers, b->at, b->n, b->total, true, wide) : send_it(h, 0, 0, 0, 0, 0, true, wide);
}
u32 ce_HttpSendRequestExA(u32 h, u32 in, u32 out, u32 flags, u32 context) { (void)out; (void)flags; (void)context; return send_more(h, in, false); }
u32 ce_HttpSendRequestExW(u32 h, u32 in, u32 out, u32 flags, u32 context) { (void)out; (void)flags; (void)context; return send_more(h, in, true); }
static u32 end_job(u32 *a) { const u32 e = http_answer((inet_t *)(uintptr_t)a[0]); return e ? inet_no(e) : 1; }
u32 ce_HttpEndRequestA(u32 h, u32 out, u32 flags, u32 context) {
    inet_t *r = inet_get(h, INET_REQUEST);
    (void)out;
    (void)flags;
    (void)context;
    if (!r) return 0;
    if (r->busy || !r->writes) return inet_no(INET_WRONG_STATE);
    const u32 a[] = { (u32)(uintptr_t)r };
    return inet_run(r, end_job, a, 1, 0);
}
u32 ce_HttpEndRequestW(u32 h, u32 out, u32 flags, u32 context) { return ce_HttpEndRequestA(h, out, flags, context); }

static const char *const names[] = { "MIME-Version", "Content-Type", "Content-Transfer-Encoding", "Content-ID", "Content-Description", "Content-Length", "Content-Language", "Allow", "Public", "Date", "Expires",
    "Last-Modified", "Message-ID", "URI", "Derived-From", "Cost", "Link", "Pragma", NULL, NULL, NULL, NULL, NULL, "Connection", "Accept", "Accept-Charset", "Accept-Encoding", "Accept-Language", "Authorization",
    "Content-Encoding", "Forwarded", "From", "If-Modified-Since", "Location", "Orig-URI", "Referer", "Retry-After", "Server", "Title", "User-Agent", "WWW-Authenticate", "Proxy-Authenticate", "Accept-Ranges",
    "Set-Cookie", "Cookie", NULL, "Refresh", "Content-Disposition", "Age", "Cache-Control", "Content-Base", "Content-Location", "Content-MD5", "Content-Range", "ETag", "Host", "If-Match", "If-None-Match",
    "If-Range", "If-Unmodified-Since", "Max-Forwards", "Proxy-Authorization", "Range", "Transfer-Encoding", "Upgrade", "Vary", "Via", "Warning", "Expect", "Proxy-Connection", "Unless-Modified-Since" };
static u32 query_info(u32 h, u32 what, u32 to, u32 length, u32 index, bool wide) {
    enum { VERSION = 18, STATUS, STATUS_TEXT, RAW, RAW_CRLF, METHOD = 45, CUSTOM = 65535, OF_REQUEST = (int)0x80000000, AS_TIME = 0x40000000, AS_NUMBER = 0x20000000, FLAGS = (int)0xffff0000 };
    inet_t *r = inet_get(h, INET_REQUEST);
    const u32 k = what & CUSTOM;
    if (!r) return 0;
    if (!length) return inet_no(ERROR_INVALID_PARAMETER);
    const buf_t *b = what & (u32)OF_REQUEST ? &r->ask : &r->answer;
    if (b == &r->answer && !r->answered) return inet_no(INET_WRONG_STATE);
    char *v = NULL, *name = NULL;
    u32 n, m = 0, done;
    if (k == METHOD) { v = r->verb; m = strlen(v); }
    else if (k == VERSION && b == &r->ask) { v = r->old ? "HTTP/1.0" : "HTTP/1.1"; m = 8; }
    else if (k >= VERSION && k <= STATUS_TEXT) {
        if (b == &r->ask) return inet_no(HTTP_HEADER_NOT_FOUND);
        const u32 line = strcspn(b->at, "\r\n"), first = strcspn(b->at, " ");           /* "HTTP/1.1 200 OK" */
        u32 second = first + strspn(b->at + first, " "), third = second;
        while (third < line && b->at[third] != ' ') third++;
        if (k == VERSION) { v = b->at; m = first; }
        else if (k == STATUS) { v = b->at + second; m = third - second; }
        else { v = b->at + third + (third < line); m = line - third - (third < line); }
    } else if (k == RAW || k == RAW_CRLF) {
        buf_t t = { 0 };
        for (const char *s = b->at; s && *s; s += 2) {
            const u32 line = strcspn(s, "\r\n");
            buf_add(&t, s, line);
            if (k == RAW) buf_add(&t, "", 1); else buf_text(&t, "\r\n");
            s += line;
        }
        if (k == RAW_CRLF) buf_text(&t, "\r\n");
        done = t.short_of ? inet_no(ERROR_NOT_ENOUGH_MEMORY) : inet_give(t.at ? t.at : "", t.n, to, length, wide, true);
        buf_free(&t);
        return done;
    } else {
        const char *is = k < sizeof names / sizeof *names ? names[k] : NULL;
        if (k == CUSTOM) is = name = to ? inet_text(to, wide) : NULL;
        if (!is) return inet_no(k == CUSTOM ? ERROR_INVALID_PARAMETER : HTTP_INVALID_QUERY);
        char *line = b->at ? find(b, is, index ? *G(u32, index) : 0, &n, &v, &m) : NULL;
        inet_set(&name, NULL);
        if (!line) return inet_no(HTTP_HEADER_NOT_FOUND);
    }
    if (what & (AS_NUMBER | AS_TIME)) {
        char *t = url_piece(v, (piece_t){ 0, m }), *end = t;
        const u32 need = what & AS_NUMBER ? 4 : sizeof(date_t);
        date_t d;
        const u32 number = t ? strtoul(t, &end, 10) : 0;
        const bool well = t && (what & AS_NUMBER ? end != t : date_read(t, &d));
        inet_set(&t, NULL);
        if (!well) return inet_no(HTTP_INVALID_QUERY);
        if (!to || *G(u32, length) < need) { *G(u32, length) = need; return inet_no(ERROR_INSUFFICIENT_BUFFER); }
        if (what & AS_NUMBER) *G(u32, to) = number; else *G(date_t, to) = d;
        *G(u32, length) = need;
        done = 1;
    } else done = inet_give(v, m, to, length, wide, true);
    if (done && index) ++*G(u32, index);
    return done;
}
u32 ce_HttpQueryInfoA(u32 h, u32 what, u32 to, u32 length, u32 index) { return query_info(h, what, to, length, index, false); }
u32 ce_HttpQueryInfoW(u32 h, u32 what, u32 to, u32 length, u32 index) { return query_info(h, what, to, length, index, true); }
