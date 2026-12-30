/*
 * pico-pxa: WS2.dll and WINSOCK.dll: Winsock's sockets, with those of src/net under them.
 * SPDX-License-Identifier: MIT
 *
 * A call that waits lets the other threads run, and does the network's work meanwhile. What waits for an
 * event or a message instead is served from the platform's plat_paused(): ce_net_poll().
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "gwe_api.h"
#include "ce.h"
#include "../net/net.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

typedef uint32_t u32;
enum { WSAEINTR = 10004, WSAEFAULT = 10014, WSAEINVAL = 10022, WSAEMFILE = 10024, WSAEWOULDBLOCK = 10035, WSAEALREADY = 10037, WSAENOTSOCK,
       WSAEDESTADDRREQ, WSAEMSGSIZE, WSAEPROTOTYPE, WSAENOPROTOOPT, WSAEPROTONOSUPPORT, WSAESOCKTNOSUPPORT, WSAEOPNOTSUPP, WSAEPFNOSUPPORT,
       WSAEAFNOSUPPORT, WSAEADDRINUSE, WSAEADDRNOTAVAIL, WSAENETDOWN, WSAENETUNREACH, WSAENETRESET, WSAECONNABORTED, WSAECONNRESET,
       WSAENOBUFS, WSAEISCONN, WSAENOTCONN, WSAESHUTDOWN, WSAETIMEDOUT = 10060, WSAECONNREFUSED,
       WSAHOST_NOT_FOUND = 11001, WSATYPE_NOT_FOUND = 10109, WSANO_DATA = 11004 };
_Static_assert(WSAESHUTDOWN == 10058 && WSAEADDRINUSE == 10048 && WSAENOBUFS == 10055, "in a row");
enum { NOT = -1 };                              /* INVALID_SOCKET, SOCKET_ERROR */
enum { FD_READ = 1, FD_WRITE = 2, FD_ACCEPT = 8, FD_CONNECT = 16, FD_CLOSE = 32 };

typedef struct sock {
    net_sock_t n;                               /* the first: net_free() */
    struct sock *next;
    u32 handle, users;                          /* users: calls that wait with it */
    bool dead;                                  /* closed meanwhile: the last of them ends it */
    bool at_once;                               /* FIONBIO */
    bool peer;                                  /* datagrams: connect() was called */
    bool opened, called, deaf;                  /* a stream: it was connected; by connect(); shutdown(): reads no more */
    u32 options, linger, receive_ms, send_ms;
    u32 mask, event, window, message, told, happened;           /* WSAEventSelect(), WSAAsyncSelect() */
    uint16_t errors[6];
} sock_t;
typedef struct { uint16_t family, port; u32 ip, zero[2]; } address_t;
static sock_t *socks;

static u32 no(u32 result, u32 error) { ce_last_error = error; return result; }
static u32 wrong(u32 error) { return no((u32)NOT, error); }

u32 ce_htonl(u32 v) { return __builtin_bswap32(v); }
u32 ce_ntohl(u32 v) { return __builtin_bswap32(v); }
u32 ce_htons(u32 v) { return __builtin_bswap16((uint16_t)v); }
u32 ce_ntohs(u32 v) { return __builtin_bswap16((uint16_t)v); }

/* "1.2.3.4", "1.2.772", "0x7f.1": the last number takes all the bytes that are left */
u32 ce_inet_addr(u32 text) {
    const char *s = G(const char, text);
    u32 part[4], n = 0;
    for (;; s++) {
        u32 base = 10, v = 0, digits = 0;
        if (*s == '0') { base = 8; digits = 1; s++; if (*s == 'x' || *s == 'X') { base = 16; digits = 0; s++; } }
        for (;; s++, digits++) {
            u32 d = (u32)*s - '0', letter = ((u32)*s | 32) - 'a';
            if (d > 9 && letter < 6) d = letter + 10;
            if (d >= base) break;
            v = v * base + d;
        }
        if (!digits || n == 4) return ~0u;
        part[n++] = v;
        if (*s != '.') break;
    }
    if (*s && *s != ' ') return ~0u;
    u32 a = part[n - 1], room = 8 * (5 - n);
    if (room < 32 && a >> room) return ~0u;
    for (u32 i = 0; i + 1 < n; i++) { if (part[i] > 255) return ~0u; a |= part[i] << (24 - 8 * i); }
    return __builtin_bswap32(a);
}
u32 ce_inet_ntoa(u32 a) {
    static char s[16];
    snprintf(s, sizeof s, "%u.%u.%u.%u", (unsigned)(a & 255), (unsigned)(a >> 8 & 255), (unsigned)(a >> 16 & 255), (unsigned)(a >> 24));
    return (u32)(uintptr_t)s;
}


/* ---- what they are made of ---- */

static u32 error_of(const net_sock_t *n) {
    static const uint16_t is[] = { [NET_REFUSED] = WSAECONNREFUSED, [NET_TIMEOUT] = WSAETIMEDOUT, [NET_RESET] = WSAECONNRESET, [NET_NO_WAY] = WSAENETUNREACH, [NET_IN_USE] = WSAEADDRINUSE };
    return n->stage == NET_FAILED ? is[n->error] : 0;
}
static sock_t *sock_new(bool stream) {
    const u32 in = NET_STREAM_IN, out = NET_STREAM_OUT;
    sock_t *s = plat_alloc(sizeof *s + in + out, 8);
    if (!s) return NULL;
    memset(s, 0, sizeof *s);
    net_open(&s->n, stream, (uint8_t *)(s + 1), in, (uint8_t *)(s + 1) + in, out);
    return s;
}
net_sock_t *net_new(void) { sock_t *s = sock_new(true); return s ? &s->n : NULL; }
void net_free(net_sock_t *n) { plat_free(n); }

static void sock_close(void *p) {
    sock_t *s = p, **q = &socks;
    while (*q && *q != s) q = &(*q)->next;
    if (*q) *q = s->next;
    if (s->users) { s->dead = true; return; }
    if (s->linger & 0xffff && !(s->linger >> 16)) s->n.tx.tail = s->n.tx.head;           /* the hard way */
    net_close(&s->n);
}
static u32 sock_open(sock_t *s) {               /* gets a handle */
    s->handle = ce_handle_new(CE_SOCKET, s, sock_close);
    if (!s->handle) { net_close(&s->n); return wrong(WSAEMFILE); }
    s->next = socks;
    socks = s;
    return s->handle;
}
static sock_t *get(u32 h) {
    sock_t *s = ce_handle_data(h, CE_SOCKET);
    if (!s) ce_last_error = WSAENOTSOCK;
    return s;
}

/* The next one that is for the program: a connected socket hears its peer only */
static bool datagram(sock_t *s, datagram_t *head) {
    while (net_datagram(&s->n, head)) {
        if (!s->peer || (head->ip == s->n.peer && head->port == s->n.peer_port)) return true;
        ring_get(&s->n.rx, NULL, NET_HEAD + head->bytes, false);
    }
    return false;
}
static bool readable(sock_t *s) {
    datagram_t head;
    if (s->n.listens) return net_waiting(&s->n);
    if (!s->n.stream) return datagram(s, &head);
    return ring_used(&s->n.rx) || (s->opened && s->n.ended);
}
static bool writable(sock_t *s) {
    if (!s->n.stream) return ring_room(&s->n.tx) >= NET_HEAD + NET_DATAGRAM;
    return s->opened && (net_room(&s->n) || s->n.stage == NET_FAILED || s->n.finished);
}
static bool decided(sock_t *s) { return s->n.stage == NET_OPEN || s->n.stage == NET_FAILED; }
static bool failed(sock_t *s) { return s->called && !s->opened && s->n.stage == NET_FAILED; }

/* Tells the program what it has asked to hear of, each thing once until it has seen to it */
static void tell(void) {
    for (sock_t *s = socks; s; s = s->next) {
        if (s->n.stage == NET_OPEN && s->n.stream) s->opened = true;
        if (!s->mask) continue;
        const bool ended = s->opened && s->n.ended && !ring_used(&s->n.rx);
        const u32 is = (readable(s) && !ended ? s->n.listens ? FD_ACCEPT : FD_READ : 0) | (writable(s) && s->n.stage != NET_FAILED ? FD_WRITE : 0) |
                       (s->called && decided(s) ? FD_CONNECT : 0) | (ended ? FD_CLOSE : 0);
        for (u32 news = is & s->mask & ~s->told, i = 0; i < 6; i++) {
            if (!(news >> i & 1)) continue;
            s->told |= 1u << i;
            s->happened |= 1u << i;
            s->errors[i] = (uint16_t)(1u << i & (FD_CONNECT | FD_CLOSE) ? error_of(&s->n) : 0);
            if (s->event) ce_EventModify(s->event, 3);
            if (s->window) ce_PostMessageW(s->window, s->message, s->handle, (u32)s->errors[i] << 16 | 1u << i);
        }
    }
}
void ce_net_poll(void) { net_poll(); tell(); }

/* 0, or the error. ms: 0: no end. By the program's clock: it stands still while the program does */
static u32 wait(sock_t *s, bool (*ready)(sock_t *), u32 ms) {
    const u32 from = plat_ticks();
    u32 e = 0;
    s->users++;
    for (;; ce_Sleep(1)) {
        ce_net_poll();
        if (s->dead) { e = WSAEINTR; break; }
        if (ready(s)) break;
        if (s->at_once) { e = WSAEWOULDBLOCK; break; }
        if (ms && plat_ticks() - from >= ms) { e = WSAETIMEDOUT; break; }
    }
    s->users--;
    if (s->dead && !s->users) net_close(&s->n);
    return e;
}

/* A call has seen to it: from now on the program is told again */
static u32 again(u32 h, u32 what, u32 result) {
    const u32 error = ce_last_error;
    sock_t *s = get(h);
    if (s) s->told &= ~what;
    ce_net_poll();                              /* and what was read has made room */
    return no(result, error);
}
/* After ce_handles_close(): what was sent still goes out, if that does not take long */
void ce_sockets_end(void) {
    net_close_all();                            /* a thread was stopped while it waited */
    for (const u32 from = net_ms(); !net_all_closed() && net_ms() - from < 2000; ) net_poll();
    net_forget();
    socks = NULL;
}

/* ---- Winsock ---- */

u32 ce_WSAStartup(u32 version, u32 to) {
    struct { uint16_t version, highest; char name[257], status[129]; uint16_t sockets, bytes; u32 vendor; } *d = G(void, to);
    _Static_assert(sizeof *d == 400, "WSADATA");
    if (!to) return WSAEFAULT;
    memset(d, 0, sizeof *d);
    d->version = (uint16_t)version;
    d->highest = 0x202;
    strcpy(d->name, "pico-pxa");
    strcpy(d->status, "Running");
    d->sockets = 100;
    d->bytes = NET_DATAGRAM;
    return 0;
}
u32 ce_WSACleanup(void) { return 0; }
u32 ce_WSAGetLastError(void) { return ce_last_error; }
void ce_WSASetLastError(u32 e) { ce_last_error = e; }

u32 ce_socket(u32 family, u32 type, u32 protocol) {
    if (family && family != 2) return wrong(WSAEAFNOSUPPORT);
    if (!type) type = protocol == 17 ? 2 : 1;
    if (type != 1 && type != 2) return wrong(WSAESOCKTNOSUPPORT);
    if (protocol && protocol != (type == 1 ? 6 : 17)) return wrong(WSAEPROTOTYPE);
    sock_t *s = sock_new(type == 1);
    return s ? sock_open(s) : wrong(WSAENOBUFS);
}
u32 ce_WSASocketW(u32 family, u32 type, u32 protocol, u32 info, u32 group, u32 flags) { (void)info; (void)group; (void)flags; return ce_socket(family, type, protocol); }
u32 ce_closesocket(u32 h) {
    if (!get(h)) return (u32)NOT;
    ce_CloseHandle(h);
    ce_net_poll();                              /* the other end may be the program's own */
    return 0;
}

static bool take_address(u32 from, u32 bytes, address_t *a) {
    if (!from || bytes < sizeof *a) { ce_last_error = WSAEFAULT; return false; }
    *a = *G(const address_t, from);
    a->port = __builtin_bswap16(a->port);
    if (a->family != 2) { ce_last_error = WSAEAFNOSUPPORT; return false; }
    return true;
}
static bool give_address(u32 to, u32 bytes, u32 ip, u32 port) {
    if (!to) return true;
    if (!bytes || *G(u32, bytes) < sizeof(address_t)) { ce_last_error = WSAEFAULT; return false; }
    *G(address_t, to) = (address_t){ 2, __builtin_bswap16((uint16_t)port), ip, { 0, 0 } };
    *G(u32, bytes) = sizeof(address_t);
    return true;
}

u32 ce_bind(u32 h, u32 from, u32 bytes) {
    sock_t *s = get(h);
    address_t a;
    if (!s || !take_address(from, bytes, &a)) return (u32)NOT;
    if (s->n.bound) return wrong(WSAEINVAL);
    const net_error_t e = net_bind(&s->n, a.ip, a.port);
    if (e) return wrong(e == NET_IN_USE ? WSAEADDRINUSE : WSAEADDRNOTAVAIL);
    s->n.asks = !s->n.stream;
    return 0;
}
u32 ce_connect(u32 h, u32 to, u32 bytes) {
    sock_t *s = get(h);
    address_t a;
    if (!s || !take_address(to, bytes, &a)) return (u32)NOT;
    if (!s->n.stream) {
        s->peer = a.ip && a.port;
        net_connect(&s->n, a.ip, a.port);
        s->n.asks = true;
        return 0;
    }
    if (s->n.listens) return wrong(WSAEINVAL);
    if (s->opened || s->n.stage == NET_OPEN) return wrong(WSAEISCONN);
    if (s->n.stage == NET_WANTED || s->n.stage == NET_CONNECTING) { ce_net_poll(); return decided(s) && !failed(s) ? 0 : wrong(WSAEALREADY); }
    if (!a.port || !a.ip) return wrong(WSAEADDRNOTAVAIL);
    s->n.ended = false;
    s->called = true;
    s->told &= ~(u32)FD_CONNECT;
    net_connect(&s->n, a.ip, a.port);
    u32 e = wait(s, decided, 0);
    if (e) return wrong(e);
    if (failed(s)) return wrong(error_of(&s->n));
    return s->opened = true, 0;
}
u32 ce_WSAConnect(u32 h, u32 to, u32 bytes, u32 out, u32 in, u32 sqos, u32 gqos) { (void)out; (void)in; (void)sqos; (void)gqos; return ce_connect(h, to, bytes); }
u32 ce_listen(u32 h, u32 backlog) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (!s->n.stream) return wrong(WSAEOPNOTSUPP);
    if (!s->n.bound) return wrong(WSAEINVAL);
    if (s->opened || s->n.stage != NET_NEW) return wrong(WSAEISCONN);
    net_listen(&s->n, (int)backlog < 0 ? 1 : backlog);
    return 0;
}
u32 ce_accept(u32 h, u32 from, u32 bytes) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (!s->n.listens) return wrong(WSAEINVAL);
    if (from && (!bytes || *G(u32, bytes) < sizeof(address_t))) return wrong(WSAEFAULT);
    const u32 e = wait(s, readable, 0);
    if (e) return again(h, FD_ACCEPT, wrong(e));
    sock_t *new = (sock_t *)net_accept(&s->n);
    new->opened = true;
    new->at_once = s->at_once;
    new->mask = s->mask;
    new->event = s->event;
    new->window = s->window;
    new->message = s->message;
    give_address(from, bytes, new->n.peer, new->n.peer_port);
    return again(h, FD_ACCEPT, sock_open(new));
}
u32 ce_WSAAccept(u32 h, u32 from, u32 bytes, u32 condition, u32 data) { (void)condition; (void)data; return ce_accept(h, from, bytes); }
u32 ce_shutdown(u32 h, u32 how) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (how > 2) return wrong(WSAEINVAL);
    if (s->n.stream && !s->opened) return wrong(WSAENOTCONN);
    if (how != 1) s->deaf = true;
    if (how != 0) net_finish(&s->n);
    ce_net_poll();
    return 0;
}

/* Why nothing can be read or written, or 0 */
static u32 trouble(sock_t *s, bool to_read) {
    if (s->n.stream && !s->opened && s->n.stage != NET_OPEN) return failed(s) ? error_of(&s->n) : WSAENOTCONN;
    if (s->n.stream) s->opened = true;
    if (to_read ? s->deaf : s->n.finished) return WSAESHUTDOWN;
    return 0;
}
static bool sendable(sock_t *s) { return net_room(&s->n) || s->n.stage == NET_FAILED || s->n.finished; }
u32 ce_send(u32 h, u32 from, u32 n, u32 flags) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    const uint8_t *p = G(const uint8_t, from);
    u32 e = trouble(s, false);
    if (e || (flags & 1 && (e = WSAEOPNOTSUPP))) return wrong(e);
    if (!s->n.stream) {
        if (!s->peer) return wrong(WSAENOTCONN);
        if (n > NET_DATAGRAM) return wrong(WSAEMSGSIZE);
        while (!net_send_to(&s->n, p, n, s->n.peer, s->n.peer_port)) if ((e = wait(s, writable, s->send_ms))) return wrong(e);
        ce_net_poll();
        return n;
    }
    for (u32 done = 0; ; ) {
        if (s->n.stage == NET_FAILED) return wrong(error_of(&s->n));
        done += net_send(&s->n, p + done, n - done);
        ce_net_poll();
        if (done == n) return n;
        if (s->at_once) { s->told &= ~(u32)FD_WRITE; return done ? done : wrong(WSAEWOULDBLOCK); }
        if ((e = wait(s, sendable, s->send_ms))) return done && e == WSAETIMEDOUT ? done : wrong(e);
        if (s->n.finished) return wrong(WSAESHUTDOWN);
    }
}
u32 ce_sendto(u32 h, u32 from, u32 n, u32 flags, u32 to, u32 bytes) {
    sock_t *s = get(h);
    address_t a;
    u32 e;
    if (!s) return (u32)NOT;
    if (s->n.stream || (!to && s->peer)) return ce_send(h, from, n, flags);
    if (!to) return wrong(WSAEDESTADDRREQ);
    if (!take_address(to, bytes, &a)) return (u32)NOT;
    if (!a.ip || !a.port) return wrong(WSAEADDRNOTAVAIL);
    if (n > NET_DATAGRAM) return wrong(WSAEMSGSIZE);
    if (s->n.finished) return wrong(WSAESHUTDOWN);
    while (!net_send_to(&s->n, G(const uint8_t, from), n, a.ip, a.port)) if ((e = wait(s, writable, s->send_ms))) { s->told &= ~(u32)FD_WRITE; return wrong(e); }
    ce_net_poll();
    return n;
}
static bool hears(sock_t *s) { return readable(s) || s->n.stage == NET_FAILED || s->n.ended; }
static u32 receive(sock_t *s, u32 to, u32 n, u32 flags, u32 from, u32 bytes) {
    u32 e = trouble(s, true);
    if (!e && !s->n.stream && !s->n.bound) e = WSAEINVAL;
    if (!e && flags & 1) e = WSAEOPNOTSUPP;
    if (e) return wrong(e);
    if (s->n.stream && !n) return 0;
    if ((e = wait(s, hears, s->receive_ms))) return wrong(e);
    const bool peek = flags & 2;
    if (s->n.stream) {
        n = ring_get(&s->n.rx, G(void, to), n, peek);
        return !n && s->n.stage == NET_FAILED ? wrong(error_of(&s->n)) : n;
    }
    datagram_t head;
    if (!datagram(s, &head) || !give_address(from, bytes, head.ip, head.port)) return (u32)NOT;
    const net_ring_t before = s->n.rx;
    ring_get(&s->n.rx, NULL, NET_HEAD, false);
    const u32 got = ring_get(&s->n.rx, G(void, to), n < head.bytes ? n : head.bytes, false);
    ring_get(&s->n.rx, NULL, head.bytes - got, false);
    if (peek) s->n.rx.tail = before.tail;
    return got < head.bytes ? wrong(WSAEMSGSIZE) : got;
}
u32 ce_recvfrom(u32 h, u32 to, u32 n, u32 flags, u32 from, u32 bytes) {
    sock_t *s = get(h);
    return s ? again(h, FD_READ, receive(s, to, n, flags, from, bytes)) : (u32)NOT;
}
u32 ce_recv(u32 h, u32 to, u32 n, u32 flags) { return ce_recvfrom(h, to, n, flags, 0, 0); }

/* WSASend() and its like, without OVERLAPPED: one piece of memory after another */
typedef struct { u32 bytes, at; } piece_t;
u32 ce_WSASendTo(u32 h, u32 pieces, u32 n, u32 sent, u32 flags, u32 to, u32 bytes, u32 overlapped, u32 done) {
    const piece_t *p = G(const piece_t, pieces);
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (overlapped || done || (n > 1 && !s->n.stream)) return wrong(WSAEOPNOTSUPP);
    u32 all = 0;
    for (u32 i = 0; i < n; i++) {
        const u32 k = ce_sendto(h, p[i].at, p[i].bytes, flags, to, bytes);
        if (k == (u32)NOT && !all) return k;
        if (k != (u32)NOT) all += k;
        if (k != p[i].bytes) break;
    }
    if (sent) *G(u32, sent) = all;
    return 0;
}
u32 ce_WSASend(u32 h, u32 pieces, u32 n, u32 sent, u32 flags, u32 overlapped, u32 done) { return ce_WSASendTo(h, pieces, n, sent, flags, 0, 0, overlapped, done); }
u32 ce_WSARecvFrom(u32 h, u32 pieces, u32 n, u32 got, u32 flags, u32 from, u32 bytes, u32 overlapped, u32 done) {
    const piece_t *p = G(const piece_t, pieces);
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (overlapped || done || (n > 1 && !s->n.stream)) return wrong(WSAEOPNOTSUPP);
    u32 all = 0;
    for (u32 i = 0; i < n && (!i || ring_used(&s->n.rx)); i++) {
        const u32 k = ce_recvfrom(h, p[i].at, p[i].bytes, flags ? *G(u32, flags) : 0, from, bytes);
        if (k == (u32)NOT && !all) return k;
        if (k != (u32)NOT) all += k;
        if (k != p[i].bytes) break;
    }
    if (got) *G(u32, got) = all;
    if (flags) *G(u32, flags) = 0;
    return 0;
}
u32 ce_WSARecv(u32 h, u32 pieces, u32 n, u32 got, u32 flags, u32 overlapped, u32 done) { return ce_WSARecvFrom(h, pieces, n, got, flags, 0, 0, overlapped, done); }

u32 ce___WSAFDIsSet(u32 s, u32 set) {
    const u32 *p = G(const u32, set);
    for (u32 i = 0; i < p[0]; i++) if (p[1 + i] == s) return 1;
    return 0;
}
u32 ce_select(u32 n, u32 r, u32 w, u32 x, u32 time) {
    static bool (*const is[3])(sock_t *) = { readable, writable, failed };
    u32 *sets[3] = { G(u32, r), G(u32, w), G(u32, x) }, any = 0;
    const u32 *t = G(const u32, time), from = plat_ticks(), ms = time ? t[0] * 1000 + (t[1] + 999) / 1000 : 0;
    (void)n;
    for (u32 k = 0; k < 3; k++) for (u32 i = 0; sets[k] && i < sets[k][0]; i++, any = 1) if (!get(sets[k][1 + i])) return (u32)NOT;
    if (!any) return wrong(WSAEINVAL);
    for (;; ce_Sleep(1)) {
        ce_net_poll();
        u32 ready = 0;
        for (u32 k = 0; k < 3; k++) for (u32 i = 0; sets[k] && i < sets[k][0]; i++) {
            sock_t *s = get(sets[k][1 + i]);
            if (!s) return (u32)NOT;            /* another thread has closed it */
            ready += is[k](s);
        }
        if (!ready && !(time && plat_ticks() - from >= ms)) continue;
        for (u32 k = 0; k < 3; k++) if (sets[k]) {
            u32 left = 0;
            for (u32 i = 0; i < sets[k][0]; i++) if (is[k](get(sets[k][1 + i]))) sets[k][1 + left++] = sets[k][1 + i];
            sets[k][0] = left;
        }
        return ready;
    }
}

u32 ce_ioctlsocket(u32 h, u32 what, u32 value) {
    sock_t *s = get(h);
    datagram_t head;
    if (!s) return (u32)NOT;
    if (!value) return wrong(WSAEFAULT);
    switch (what) {
    case 0x8004667e:                            /* FIONBIO */
        if (!*G(u32, value) && s->mask) return wrong(WSAEINVAL);
        return s->at_once = *G(u32, value), 0;
    case 0x4004667f:                            /* FIONREAD */
        ce_net_poll();
        *G(u32, value) = s->n.stream ? ring_used(&s->n.rx) : datagram(s, &head) ? head.bytes : 0;
        return 0;
    case 0x40047307: return *G(u32, value) = 1, 0;              /* SIOCATMARK */
    }
    return wrong(WSAEOPNOTSUPP);
}
u32 ce_WSAIoctl(u32 h, u32 what, u32 in, u32 n_in, u32 out, u32 n_out, u32 got, u32 overlapped, u32 done) {
    (void)overlapped; (void)done;
    if (got) *G(u32, got) = 0;
    if (what == 0x8004667e) return n_in < 4 ? wrong(WSAEFAULT) : ce_ioctlsocket(h, what, in);
    if (what == 0x98000004) return get(h) ? 0 : (u32)NOT;       /* SIO_KEEPALIVE_VALS */
    if (n_out < 4) return wrong(WSAEFAULT);
    if (got) *G(u32, got) = 4;
    return ce_ioctlsocket(h, what, out);
}

enum { SO_LINGER = 0x80, SO_DONTLINGER = ~SO_LINGER, SO_REUSEADDR = 4, SO_EXCLUSIVE = ~SO_REUSEADDR, SO_SNDBUF = 0x1001, SO_RCVBUF, SO_SNDLOWAT, SO_RCVLOWAT,
       SO_SNDTIMEO, SO_RCVTIMEO, SO_ERROR, SO_TYPE, SO_MAX_MSG_SIZE = 0x2003, NODELAY = 1 << 16 };
u32 ce_setsockopt(u32 h, u32 level, u32 name, u32 value, u32 bytes) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (!value || !bytes) return wrong(WSAEFAULT);
    const u32 v = bytes >= 4 ? *G(const u32, value) : *G(const uint8_t, value);
    if (level == 0) return name == 3 || name == 4 || name == 7 || name == 8 ? 0 : wrong(WSAENOPROTOOPT);        /* the time to live and the like */
    if (level == 6) return name != 1 ? wrong(WSAENOPROTOOPT) : (s->options = v ? s->options | NODELAY : s->options & ~(u32)NODELAY, 0);
    if (level != 0xffff) return wrong(WSAEINVAL);
    switch ((int)name) {
    case SO_LINGER: if (bytes < 4) return wrong(WSAEFAULT); s->linger = v; return 0;            /* { u_short on, seconds } */
    case SO_DONTLINGER: if (v) s->linger = 0; return 0;
    case SO_SNDTIMEO: s->send_ms = v; return 0;
    case SO_RCVTIMEO: s->receive_ms = v; return 0;
    case SO_SNDBUF: case SO_RCVBUF: case SO_EXCLUSIVE: return 0;
    case 1: case SO_REUSEADDR: case 8: case 0x10: case 0x20: case 0x100: s->options = v ? s->options | name : s->options & ~name; return 0;
    }
    return wrong(WSAENOPROTOOPT);
}
u32 ce_getsockopt(u32 h, u32 level, u32 name, u32 value, u32 bytes) {
    sock_t *s = get(h);
    u32 v = 0;
    if (!s) return (u32)NOT;
    if (!value || !bytes || (int)*G(u32, bytes) < 1) return wrong(WSAEFAULT);
    if (level == 6 && name == 1) v = !!(s->options & NODELAY);
    else if (level != 0xffff) return wrong(WSAENOPROTOOPT);
    else switch ((int)name) {
    case SO_LINGER: v = s->linger; break;
    case SO_DONTLINGER: v = !(s->linger & 0xffff); break;
    case SO_SNDTIMEO: v = s->send_ms; break;
    case SO_RCVTIMEO: v = s->receive_ms; break;
    case SO_SNDBUF: v = s->n.tx.size; break;
    case SO_RCVBUF: v = s->n.rx.size; break;
    case SO_SNDLOWAT: case SO_RCVLOWAT: v = 1; break;
    case SO_ERROR: ce_net_poll(); v = error_of(&s->n); break;
    case SO_TYPE: v = s->n.stream ? 1 : 2; break;
    case SO_MAX_MSG_SIZE: v = s->n.stream ? ~0u : NET_DATAGRAM; break;
    case 2: v = s->n.listens; break;            /* SO_ACCEPTCONN */
    case 1: case SO_REUSEADDR: case 8: case 0x10: case 0x20: case 0x100: v = !!(s->options & name); break;
    default: return wrong(WSAENOPROTOOPT);
    }
    const u32 n = *G(u32, bytes) < 4 ? *G(u32, bytes) : 4;
    memcpy(G(void, value), &v, n);
    *G(u32, bytes) = n;
    return 0;
}
u32 ce_getsockname(u32 h, u32 to, u32 bytes) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (!s->n.bound && !s->opened) return wrong(WSAEINVAL);
    return to && give_address(to, bytes, s->n.ip, s->n.port) ? 0 : wrong(WSAEFAULT);
}
u32 ce_getpeername(u32 h, u32 to, u32 bytes) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    if (s->n.stream ? !s->opened : !s->peer) return wrong(WSAENOTCONN);
    return to && give_address(to, bytes, s->n.peer, s->n.peer_port) ? 0 : wrong(WSAEFAULT);
}

/* ---- events and messages ---- */

static u32 watch(u32 h, u32 mask, u32 event, u32 window, u32 message) {
    sock_t *s = get(h);
    if (!s) return (u32)NOT;
    s->mask = mask;
    s->event = event;
    s->window = window;
    s->message = message;
    s->told = s->happened = 0;
    if (mask) s->at_once = true;
    ce_net_poll();
    return 0;
}
u32 ce_WSAEventSelect(u32 h, u32 event, u32 mask) { return watch(h, event ? mask : 0, event, 0, 0); }
u32 ce_WSAAsyncSelect(u32 h, u32 window, u32 message, u32 mask) { return watch(h, mask, 0, window, message); }
u32 ce_WSAEnumNetworkEvents(u32 h, u32 event, u32 to) {
    sock_t *s = get(h);
    struct { u32 events, errors[10]; } *e = G(void, to);
    if (!s) return (u32)NOT;
    if (!to) return wrong(WSAEFAULT);
    ce_net_poll();
    memset(e, 0, sizeof *e);
    e->events = s->happened;
    for (u32 i = 0; i < 6; i++) if (s->happened >> i & 1) e->errors[i] = s->errors[i];
    s->happened = 0;
    if (event) ce_EventModify(event, 2);
    return 0;
}
u32 ce_WSACreateEvent(void) { return ce_CreateEventW(0, 1, 0, 0); }
u32 ce_WSACloseEvent(u32 e) { return ce_CloseHandle(e); }
u32 ce_WSASetEvent(u32 e) { return ce_EventModify(e, 3); }
u32 ce_WSAResetEvent(u32 e) { return ce_EventModify(e, 2); }
u32 ce_WSAWaitForMultipleEvents(u32 n, u32 events, u32 all, u32 ms, u32 alertable) { (void)alertable; return ce_WaitForMultipleObjects(n, events, all, ms); }

/* ---- names ---- */

static const char my_name[] = "pico-pxa";
u32 ce_gethostname(u32 to, u32 cap) {
    if (cap < sizeof my_name) return wrong(WSAEFAULT);
    memcpy(G(char, to), my_name, sizeof my_name);
    return 0;
}
u32 ce_sethostname(u32 name, u32 bytes) { (void)name; (void)bytes; return 0; }
bool ce_look_up(const char *name, u32 *ip, const bool *stop) {
    const u32 from = net_ms();
    int found;
    if (!strcasecmp(name, "localhost")) return *ip = 0x0100007f, true;
    if (!*name || !strcasecmp(name, my_name)) return *ip = net_ip() ? net_ip() : 0x0100007f, true;
    for (; (found = net_lookup(name, ip)) < 0 && net_ms() - from < 45000 && !(stop && *stop); ce_Sleep(1)) ce_net_poll();
    return found > 0;
}
static u32 host(const char *name, u32 ip) {     /* a HOSTENT */
    static struct { u32 name, aliases; uint16_t type, bytes; u32 list, none, at[2], ip; char text[256]; } h CE_COLD_BSS;
    snprintf(h.text, sizeof h.text, "%s", name);
    h.name = (u32)(uintptr_t)h.text;
    h.aliases = (u32)(uintptr_t)&h.none;
    h.type = 2;
    h.bytes = 4;
    h.list = (u32)(uintptr_t)h.at;
    h.at[0] = (u32)(uintptr_t)&h.ip;
    h.ip = ip;
    return (u32)(uintptr_t)&h;
}
u32 ce_gethostbyname(u32 name) {
    u32 ip;
    const char *s = name ? G(const char, name) : "";
    return ce_look_up(s, &ip, NULL) ? host(*s ? s : my_name, ip) : no(0, WSAHOST_NOT_FOUND);
}
u32 ce_gethostbyaddr(u32 at, u32 bytes, u32 type) {
    u32 ip;
    if (type != 2 || bytes < 4) return no(0, WSAEFAULT);
    memcpy(&ip, G(void, at), 4);
    return ip == 0x0100007f ? host("localhost", ip) : ip && ip == net_ip() ? host(my_name, ip) : no(0, WSANO_DATA);
}

static const struct { char name[12]; uint16_t port; uint8_t with; } services[] = {      /* with: 1 TCP, 2 UDP */
    { "echo", 7, 3 }, { "discard", 9, 3 }, { "daytime", 13, 3 }, { "ftp-data", 20, 1 }, { "ftp", 21, 1 }, { "ssh", 22, 1 }, { "telnet", 23, 1 }, { "smtp", 25, 1 }, { "time", 37, 3 },
    { "whois", 43, 1 }, { "domain", 53, 3 }, { "bootps", 67, 2 }, { "bootpc", 68, 2 }, { "tftp", 69, 2 }, { "gopher", 70, 1 }, { "finger", 79, 1 }, { "http", 80, 1 },
    { "pop3", 110, 1 }, { "auth", 113, 1 }, { "nntp", 119, 1 }, { "ntp", 123, 2 }, { "nbname", 137, 2 }, { "nbdatagram", 138, 2 }, { "nbsession", 139, 1 }, { "imap", 143, 1 },
    { "snmp", 161, 2 }, { "irc", 194, 1 }, { "ldap", 389, 1 }, { "https", 443, 1 }, { "smtps", 465, 1 }, { "imaps", 993, 1 }, { "pop3s", 995, 1 } };
static const struct { char name[8]; uint8_t number; } protocols[] = { { "ip", 0 }, { "icmp", 1 }, { "igmp", 2 }, { "tcp", 6 }, { "udp", 17 } };
static u32 service(const char *name, u32 port, const char *with) {      /* a SERVENT */
    static struct { u32 name, aliases; uint16_t port; u32 with, none; } v CE_COLD_BSS;
    const u32 bits = !with ? 3 : !strcasecmp(with, "tcp") ? 1 : !strcasecmp(with, "udp") ? 2 : 0;
    for (u32 i = 0; i < sizeof services / sizeof *services; i++) {
        if (!(services[i].with & bits) || (name ? strcasecmp(name, services[i].name) : port != services[i].port)) continue;
        v.name = (u32)(uintptr_t)services[i].name;
        v.aliases = (u32)(uintptr_t)&v.none;
        v.port = __builtin_bswap16(services[i].port);
        v.with = (u32)(uintptr_t)(services[i].with & bits & 1 ? "tcp" : "udp");
        return (u32)(uintptr_t)&v;
    }
    return 0;
}
static u32 protocol(const char *name, u32 number) {             /* a PROTOENT */
    static struct { u32 name, aliases; uint16_t number; u32 none; } v CE_COLD_BSS;
    for (u32 i = 0; i < sizeof protocols / sizeof *protocols; i++) {
        if (name ? strcasecmp(name, protocols[i].name) : number != protocols[i].number) continue;
        v.name = (u32)(uintptr_t)protocols[i].name;
        v.aliases = (u32)(uintptr_t)&v.none;
        v.number = protocols[i].number;
        return (u32)(uintptr_t)&v;
    }
    return no(0, WSANO_DATA);
}
u32 ce_getservbyname(u32 name, u32 with) { const u32 v = service(G(const char, name), 0, G(const char, with)); return v ? v : no(0, WSANO_DATA); }
u32 ce_getservbyport(u32 port, u32 with) { const u32 v = service(NULL, __builtin_bswap16((uint16_t)port), G(const char, with)); return v ? v : no(0, WSANO_DATA); }
u32 ce_getprotobyname(u32 name) { return protocol(G(const char, name), 0); }
u32 ce_getprotobynumber(u32 number) { return protocol(NULL, number); }

typedef struct { u32 flags, family, type, protocol, bytes, name, at, next; address_t a; char text[]; } info_t;          /* an ADDRINFO and what it points to */
static bool port_of(const char *s, u32 type, u32 *port) {
    u32 v = 0;
    if (!s || !*s) return *port = 0, true;
    for (const char *c = s; ; c++) {
        if (!*c) return *port = v, v < 65536;
        if (*c < '0' || *c > '9') break;
        v = v * 10 + (u32)*c - '0';
    }
    const u32 found = service(s, 0, type == 1 ? "tcp" : type == 2 ? "udp" : NULL);
    if (found) *port = __builtin_bswap16(*G(uint16_t, found + 8));
    return found;
}
u32 ce_getaddrinfo(u32 name, u32 port, u32 hints, u32 to) {
    const info_t *h = G(const info_t, hints);
    const char *s = G(const char, name);
    const u32 flags = hints ? h->flags : 0, type = hints ? h->type : 0;         /* 1: AI_PASSIVE, 2: AI_CANONNAME, 4: AI_NUMERICHOST */
    u32 ip = flags & 1 ? 0 : 0x0100007f, p;
    *G(u32, to) = 0;
    if (!name && !port) return ce_last_error = WSAHOST_NOT_FOUND;
    if (hints && h->family && h->family != 2) return ce_last_error = WSAEAFNOSUPPORT;
    if (type > 2) return ce_last_error = WSAESOCKTNOSUPPORT;
    if (!port_of(G(const char, port), type, &p)) return ce_last_error = WSATYPE_NOT_FOUND;
    if (name && (flags & 4 ? (ip = ce_inet_addr(name)) == ~0u : !ce_look_up(s, &ip, NULL))) return ce_last_error = WSAHOST_NOT_FOUND;
    info_t *i = plat_alloc(sizeof *i + (name ? strlen(s) : 0) + 1, 8);
    if (!i) return ce_last_error = WSAENOBUFS;
    *i = (info_t){ .family = 2, .type = type, .protocol = hints ? h->protocol : 0, .bytes = sizeof(address_t), .a = { 2, __builtin_bswap16((uint16_t)p), ip, { 0, 0 } } };
    strcpy(i->text, name ? s : "");
    if (flags & 2 && name) i->name = (u32)(uintptr_t)i->text;
    i->at = (u32)(uintptr_t)&i->a;
    *G(u32, to) = (u32)(uintptr_t)i;
    return 0;
}
void ce_freeaddrinfo(u32 p) { for (u32 next; p; p = next) { next = G(info_t, p)->next; plat_free(G(void, p)); } }
u32 ce_getnameinfo(u32 from, u32 bytes, u32 name, u32 n_name, u32 port, u32 n_port, u32 flags) {
    address_t a;
    if (!take_address(from, bytes, &a)) return ce_last_error;
    if (name && n_name) {
        const bool mine = a.ip == 0x0100007f || (a.ip && a.ip == net_ip());
        if (!mine && flags & 4) return ce_last_error = WSAHOST_NOT_FOUND;       /* NI_NAMEREQD */
        snprintf(G(char, name), n_name, "%s", mine && !(flags & 2) ? a.ip == 0x0100007f ? "localhost" : my_name : G(const char, ce_inet_ntoa(a.ip)));
    }
    if (port && n_port) {
        const u32 v = flags & 8 ? 0 : service(NULL, a.port, flags & 16 ? "udp" : "tcp");
        if (v) snprintf(G(char, port), n_port, "%s", G(const char, *G(u32, v)));
        else snprintf(G(char, port), n_port, "%u", a.port);
    }
    return 0;
}
