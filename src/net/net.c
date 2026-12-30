/*
 * pico-pxa: the network: sockets without Winsock's manners, and which module there is. See net.h.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "at.h"
#include "net.h"
#include "serial.h"
#include "tls.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

net_sock_t *net_socks;
uint32_t net_speed;                             /* 0: the module's usual one */
struct net_ask net_ask CE_COLD_BSS;
struct net_order net_order CE_COLD_BSS;
struct net_facts net_facts CE_COLD_BSS;

/* ---- rings ---- */

void ring_put(net_ring_t *r, const void *data, uint32_t n) {
    const uint32_t at = r->head & (r->size - 1), first = n < r->size - at ? n : r->size - at;
    memcpy(r->at + at, data, first);
    memcpy(r->at, (const uint8_t *)data + first, n - first);
    r->head += n;
}
uint32_t ring_get(net_ring_t *r, void *to, uint32_t n, bool peek) {
    const uint32_t at = r->tail & (r->size - 1), used = ring_used(r);
    if (n > used) n = used;
    const uint32_t first = n < r->size - at ? n : r->size - at;
    if (to) { memcpy(to, r->at + at, first); memcpy((uint8_t *)to + first, r->at, n - first); }
    if (!peek) r->tail += n;
    return n;
}
uint32_t ring_piece(const net_ring_t *r, uint32_t from, const uint8_t **data) {
    const uint32_t at = (r->tail + from) & (r->size - 1), n = ring_used(r) - from;
    *data = r->at + at;
    return n < r->size - at ? n : r->size - at;
}

/* ---- sockets ---- */

static net_sock_t *ntp_sock;                    /* net.c's own */
static bool ours(uint32_t ip) { return (ip & 0xff) == 127 || (ip && ip == net_facts.ip); }

void net_open(net_sock_t *s, bool stream, uint8_t *rx, uint32_t rx_size, uint8_t *tx, uint32_t tx_size) {
    memset(s, 0, sizeof *s);
    s->stream = stream;
    s->rx = (net_ring_t){ rx, rx_size, 0, 0 };
    s->tx = (net_ring_t){ tx, tx_size, 0, 0 };
    s->link = -1;
    net_sock_t **p = &net_socks;                /* the last one: who comes first is served first */
    while (*p) p = &(*p)->next;
    *p = s;
}
static net_sock_t *at_port(bool stream, uint16_t port) {        /* whose it is; not of those who only came through a listener's */
    for (net_sock_t *s = net_socks; s; s = s->next) if (s->bound && s->stream == stream && s->port == port && !s->gone) return s;
    return NULL;
}
static uint16_t free_port(bool stream) {
    static uint16_t last;
    do last = (uint16_t)(last >= 49152 && last < 65535 ? last + 1u : 49152 + net_random() % 16000); while (at_port(stream, last));
    return last;
}
net_error_t net_bind(net_sock_t *s, uint32_t ip, uint16_t port) {
    if (ip && !ours(ip)) return NET_NO_WAY;
    if (port && at_port(s->stream, port)) return NET_IN_USE;
    s->ip = ip;
    s->port = port ? port : free_port(s->stream);
    return s->bound = true, NET_FINE;
}
void net_fail(net_sock_t *s, net_error_t error) {
    s->stage = NET_FAILED;
    s->error = error;
    s->ended = true;
}
net_sock_t *net_listener(uint16_t port) {
    for (net_sock_t *s = net_socks; s; s = s->next) if (s->listens && !s->gone && (!port || s->port == port)) return s;
    return NULL;
}
net_sock_t *net_waiting(net_sock_t *l) {
    for (net_sock_t *s = net_socks; s; s = s->next) if (s->of == l && s->peer) return s;       /* the module says a little later who it is */
    return NULL;
}
net_sock_t *net_accept(net_sock_t *l) {
    net_sock_t *s = net_waiting(l);
    if (s) s->of = NULL;
    return s;
}
net_sock_t *net_incoming(net_sock_t *l, uint32_t peer, uint16_t port) {
    uint32_t n = 0;
    for (net_sock_t *s = net_socks; s; s = s->next) n += s->of == l;
    net_sock_t *s = n < l->backlog ? net_new() : NULL;
    if (!s) return NULL;
    s->stage = NET_OPEN;
    s->of = l;
    s->ip = l->ip ? l->ip : net_facts.ip;
    s->port = l->port;
    s->peer = peer;
    s->peer_port = port;
    return s;
}

void net_connect(net_sock_t *s, uint32_t ip, uint16_t port) {
    if (!s->bound) net_bind(s, 0, 0);
    s->peer = ip;
    s->peer_port = port;
    if (!s->stream) { s->stage = NET_OPEN; return; }
    s->stage = NET_WANTED;
    s->error = NET_FINE;
    if (!ours(ip)) return;
    net_sock_t *l = net_listener(port), *other = l ? net_incoming(l, ip, s->port) : NULL;
    if (!other) { net_fail(s, NET_REFUSED); return; }
    s->stage = NET_OPEN;
    s->ip = other->ip = ip;
    s->local = other->local = true;
    s->pair = other;
    other->pair = s;
}
void net_listen(net_sock_t *s, uint32_t backlog) {
    s->listens = true;
    s->backlog = backlog < 1 ? 1 : backlog > 16 ? 16 : backlog;
}

uint32_t net_room(const net_sock_t *s) {
    if (!s->stream) return ring_room(&s->tx) > NET_HEAD ? ring_room(&s->tx) - NET_HEAD : 0;
    if (s->stage != NET_OPEN || s->finished || s->cut) return 0;
    return !s->local ? ring_room(&s->tx) : s->pair ? ring_room(&s->pair->rx) : 0;
}
uint32_t net_send(net_sock_t *s, const void *data, uint32_t n) {
    const uint32_t room = net_room(s);
    if (n > room) n = room;
    ring_put(s->local ? &s->pair->rx : &s->tx, data, n);
    return n;
}

void net_datagram_in(net_sock_t *s, uint32_t ip, uint16_t port, const void *data, uint32_t n) {
    const datagram_t head = { ip, port, (uint16_t)n };
    if (ring_room(&s->rx) < NET_HEAD + n) return;       /* as on any wire */
    ring_put(&s->rx, &head, NET_HEAD);
    ring_put(&s->rx, data, n);
}
bool net_send_to(net_sock_t *s, const void *data, uint32_t n, uint32_t ip, uint16_t port) {
    if (!s->bound) net_bind(s, 0, 0);
    if (ours(ip)) {
        net_sock_t *to = at_port(false, port);
        if (to) net_datagram_in(to, ip, s->port, data, n);
        return true;
    }
    if (ring_room(&s->tx) < NET_HEAD + n) return false;
    const datagram_t head = { ip, port, (uint16_t)n };
    ring_put(&s->tx, &head, NET_HEAD);
    ring_put(&s->tx, data, n);
    return true;
}
bool net_datagram(const net_sock_t *s, datagram_t *head) {
    return ring_get((net_ring_t *)&s->rx, head, NET_HEAD, true) == NET_HEAD;
}

void net_finish(net_sock_t *s) {
    s->finished = true;
    if (s->pair) s->pair->ended = true;
}
void net_done(net_sock_t *s) {
    net_sock_t **p = &net_socks;
    while (*p && *p != s) p = &(*p)->next;
    if (*p) *p = s->next;
    if (s != ntp_sock) net_free(s);
}
/* What is with the module: a connection, or data for one */
static bool is_out(const net_sock_t *s) {
    return s->link >= 0 || s->pcb || (s->stage == NET_OPEN && !s->local && ring_used(&s->tx));
}
void net_close(net_sock_t *s) {
    for (net_sock_t *c = net_socks, *next; s->listens && c; c = next) { next = c->next; if (c->of == s) net_close(c); }
    if (s->pair) {
        if (ring_used(&s->rx)) net_fail(s->pair, NET_RESET);
        s->pair->ended = true;
        s->pair->pair = NULL;
        s->pair = NULL;
    }
    s->listens = false;
    s->gone = s->finished = true;
    if (!is_out(s)) net_done(s);
}
void net_close_all(void) {
    for (net_sock_t *s = net_socks, *next; s; s = next) { next = s->next; if (s != ntp_sock && !s->gone && !s->of) { net_close(s); next = net_socks; } }
}
static net_sock_t *closed_one(void) {
    for (net_sock_t *s = net_socks; s; s = s->next) if (s->gone) return s;
    return NULL;
}
bool net_all_closed(void) { return !closed_one(); }
void net_forget(void) {
    for (net_sock_t *s; (s = closed_one()); net_done(s)) { esp_forget(s); stack_forget(s); }
}

/* ---- names ---- */

static bool is_address(const char *s, uint32_t *ip) {
    unsigned a[4];
    char rest;
    if (strspn(s, "0123456789.") != strlen(s) || sscanf(s, "%3u.%3u.%3u.%3u%c", a, a + 1, a + 2, a + 3, &rest) != 4) return false;
    if ((a[0] | a[1] | a[2] | a[3]) > 255) return false;
    *ip = a[0] | a[1] << 8 | a[2] << 16 | a[3] << 24;
    return true;
}
int net_lookup(const char *name, uint32_t *ip) {
    if (is_address(name, ip)) return 1;
    for (const char *c = name; *c; c++)         /* it goes into the module's command line */
        if (!((*c >= '0' && *c <= '9') || (((unsigned)*c | 32) >= 'a' && ((unsigned)*c | 32) <= 'z') || *c == '-' || *c == '.' || *c == '_')) return 0;
    if (!*name || strlen(name) >= sizeof net_ask.name || !net_coming()) return 0;
    const bool same = !strcmp(name, net_ask.name);
    if (net_ask.stage == ASK_WANTED || net_ask.stage == ASK_ON_ITS_WAY) return -1;      /* maybe another thread's */
    if (net_ask.stage == ASK_NOTHING || !same) {
        strcpy(net_ask.name, name);
        net_ask.stage = ASK_WANTED;
        return -1;
    }
    const bool known = net_ask.stage == ASK_KNOWN;
    net_ask.stage = ASK_NOTHING;
    *ip = net_ask.ip;
    return known;
}

/* ---- the time: SNTP, RFC 4330 ---- */

static struct { net_sock_t s; uint8_t rx[128], tx[128]; bool open, asked, known; uint32_t ip, due, tries; } ntp CE_COLD_BSS;

bool net_time_known(void) { return ntp.known; }
static void time_poll(void) {
    static const char server[] = "pool.ntp.org";
    uint8_t p[48] = { 0x23 };                   /* version 4, a client */
    datagram_t head;
    if (ntp.known || ntp.tries >= 5) return;
    if (!ntp.open) { net_open(&ntp.s, false, ntp.rx, sizeof ntp.rx, ntp.tx, sizeof ntp.tx); ntp.open = true; ntp_sock = &ntp.s; }
    if (!ntp.ip) {
        const int found = net_ask.stage == ASK_NOTHING || !strcmp(net_ask.name, server) ? net_lookup(server, &ntp.ip) : -1;
        if (!found) ntp.tries++;
        return;
    }
    if (ntp.asked && net_datagram(&ntp.s, &head)) {
        ring_get(&ntp.s.rx, NULL, NET_HEAD, false);
        const uint32_t n = ring_get(&ntp.s.rx, p, head.bytes < sizeof p ? head.bytes : sizeof p, false);
        ring_get(&ntp.s.rx, NULL, head.bytes - n, false);
        if (n < sizeof p || (p[0] & 7) != 4 || p[0] >> 6 == 3 || !p[1] || p[1] > 15) return;    /* no server's, or its clock is not set */
        net_time((((uint32_t)p[40] << 24) | (uint32_t)p[41] << 16 | (uint32_t)p[42] << 8 | p[43]) - 2208988800u);
        ntp.known = true;
        net_close(&ntp.s);
    } else if (!ntp.asked || (int32_t)(net_ms() - ntp.due) >= 0) {
        if (ntp.asked) ntp.tries++;
        ntp.asked = true;
        ntp.due = net_ms() + 3000;
        net_send_to(&ntp.s, p, sizeof p, ntp.ip, 123);
        if (ntp.tries == 5) net_close(&ntp.s);
    }
}

/* ---- the module ---- */

static net_wire_t wire;
static uint32_t asked_speed;                    /* by the settings; net_speed may be lower: what the wire can do */
static enum { K_SEEK, K_ESP, K_MODEM } kind;

void net_start(net_wire_t w, uint32_t speed) {
    if (w == wire && speed == asked_speed) return;
    if (kind == K_MODEM) stack_down();
    for (net_sock_t *s = net_socks; s; s = s->next) {
        esp_forget(s);
        if (!s->local && (s->stage == NET_CONNECTING || (s->stream && s->stage == NET_OPEN))) net_fail(s, NET_RESET);
    }
    wire = w;
    net_speed = asked_speed = speed;
    kind = K_SEEK;
    memset(&net_facts, 0, sizeof net_facts);
    serial_open(w);
    at_seek(w);
}
net_state_t net_state(void) { return net_facts.state; }
uint32_t net_ip(void) { return net_facts.ip; }

/* Worth to wait for: some time from the start, or since the Wi-Fi was lost */
bool net_coming(void) {
    static uint32_t since;
    static net_state_t was;
    const net_state_t is = net_facts.state;
    if (is != was && (is == NET_UP || was == NET_UP || was == NET_OFF)) since = net_ms();
    was = is;
    return is == NET_UP || (is != NET_OFF && net_ms() - since < 25000 && (is != NET_LOOKING || serial_there()));
}

void net_poll(void) {
    if (wire != WIRE_NONE) {
        if (kind != K_SEEK && !(kind == K_ESP ? esp_poll() : modem_poll())) {
            if (kind == K_MODEM) stack_down();
            kind = K_SEEK;
            at_seek(wire);
        }
        if (kind == K_SEEK) {
            net_facts.state = NET_LOOKING;
            net_facts.ip = 0;
            const at_found_t f = at_seek_poll();
            if (f == AT_FOUND_ESP) { kind = K_ESP; esp_start(); }
            if (f == AT_FOUND_MODEM) { kind = K_MODEM; modem_start(); }
        }
        if (net_facts.state == NET_UP) time_poll();
    }
    if (net_facts.state == NET_UP) return;
    const bool wait = net_coming();
    if (!wait && net_ask.stage == ASK_WANTED) net_ask.stage = ASK_UNKNOWN;
    for (net_sock_t *s = net_socks, *next; s; s = next) {
        next = s->next;
        if (!wait && s->stage == NET_WANTED) net_fail(s, NET_NO_WAY);
        if (!wait && !s->stream) s->tx.tail = s->tx.head;
        if (s->gone && s->link < 0 && !s->pcb && (!wait || !ring_used(&s->tx))) net_done(s);
    }
}

/* ---- orders, and what to tell the user ---- */

void net_join(const char *name, const char *password) {
    snprintf(net_order.name, sizeof net_order.name, "%s", name);
    snprintf(net_order.password, sizeof net_order.password, "%s", password);
    net_order.join = true;
}
bool net_joined(bool *well) { *well = net_order.well; return !net_order.join && net_order.joined; }     /* join: it has not begun: `joined` may be about what was before */
void net_list(void) { net_order.list = true; }
bool net_listed(void) { return !net_order.list && net_order.listed; }

void net_describe(char *to, uint32_t cap, uint32_t line) {
    const struct net_facts *f = &net_facts;
    const char *const at = wire == WIRE_USB ? "at the USB port" : "at the pins";
    to[0] = 0;
    if (line == 0) switch (f->state) {
    case NET_OFF: snprintf(to, cap, "off: Win+F11, Network"); break;
    case NET_LOOKING: snprintf(to, cap, wire == WIRE_USB && !serial_there() ? "no modem %s" : "no answer yet from a module %s", at); break;
    case NET_JOINING: snprintf(to, cap, "joining the Wi-Fi network"); break;
    case NET_NO_WIFI: snprintf(to, cap, "not in a Wi-Fi network"); break;
    case NET_UP: snprintf(to, cap, "%s%s%u.%u.%u.%u", f->network, *f->network ? ", " : "", (unsigned)(f->ip & 255), (unsigned)(f->ip >> 8 & 255),
                          (unsigned)(f->ip >> 16 & 255), (unsigned)(f->ip >> 24)); break;
    }
    if (line == 1 && f->state > NET_LOOKING) snprintf(to, cap, "%s, %lu baud", f->firmware, (unsigned long)f->speed);
    if (line == 2 && f->state > NET_LOOKING && (f->damaged | serial_lost())) snprintf(to, cap, "%lu damaged packets, %lu bytes lost on the wire", (unsigned long)f->damaged, (unsigned long)serial_lost());
}
