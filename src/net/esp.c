/*
 * pico-pxa: sockets by the AT commands of Espressif's firmware: an ESP-01S at a UART's pins, and its relatives.
 * SPDX-License-Identifier: MIT
 *
 * TCP/IP is in the module; it has five links, and does one command at a time: work() is the one who asks,
 * a function that goes on where it waited. Three generations of the firmware differ in how they give the data
 * of a stream only when asked ("passive"): without that, what the program does not read in time is lost.
 *   1.x (NONOS SDK), from 1.7 on: AT+CIPRECVMODE, answer +CIPRECVDATA,<n>:<data>
 *   2.x to 4.x: the same command, answer +CIPRECVDATA:<n>,<data>, later also +CIPRECVDATA:<n>,"<ip>",<port>,<data>
 *   5.x: AT+CIPRECVTYPE, for each link
 * Datagrams come at once, as +IPD,<link>,<n>,<ip>,<port>:<data>; the ip is in quotes from 2.x on.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "at.h"
#include "net.h"
#include "serial.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

enum { LINKS = 5, PIECE = 2048 };               /* a piece: what one command moves at most */
enum { QUIET = 2000 };                          /* ms: see wants_close() */
static struct { net_sock_t *s; bool open, more, closed, unwanted; uint32_t ip; uint16_t port; } links[LINKS];  /* more: the module has data for us; ip: a datagram without another one goes there */
static net_sock_t *now;                         /* whose turn it is; NULL: it was forgotten meanwhile */
static uint32_t work_at, *at_at, pause_ends;
static bool wifi, per_link, passive;
static uint32_t due;                            /* until then the Wi-Fi may still come */
static uint16_t server;                         /* the port that the module listens at */
static int reading = -1;                        /* the link that AT+CIPRECVDATA is about */
static struct { uint32_t link, bytes, ip; uint16_t port; } in;                  /* the data that comes now */

/* ---- what the module says ---- */

static uint32_t number(const char **p) { return strtoul(*p, (char **)p, 10); }
static uint32_t address(const char **p) {       /* maybe in quotes */
    uint32_t ip = 0;
    if (**p == '"') ++*p;
    for (uint32_t i = 0; i < 4; i++) { ip |= (number(p) & 255) << 8 * i; if (**p == '.') ++*p; }
    if (**p == '"') ++*p;
    return ip;
}

/* A line up to the comma or colon that has just come: is this the head of data? */
static uint8_t held[32] CE_COLD_BSS, packet[NET_DATAGRAM] CE_COLD_BSS;
static uint32_t n_held, n_packet;
static bool looks;                              /* "<ip>",<port>, may still come before the data */
static int32_t head(char *line) {
    const uint32_t n = strlen(line);
    const char *p = strstr(line, "+IPD,");
    in.ip = 0;
    n_packet = 0;
    if (p && line[n - 1] == ':') {
        p += 5;
        in.link = number(&p);
        if (*p++ != ',' || in.link >= LINKS) return -1;
        in.bytes = number(&p);
        if (*p == ',') { p++; in.ip = address(&p); if (*p == ',') { p++; in.port = (uint16_t)number(&p); } }
        looks = false;
        return (int32_t)in.bytes;
    }
    p = line + 12;
    if (strncmp(line, "+CIPRECVDATA", 12) || reading < 0 || p == line + n - 1 || *p == line[n - 1]) return -1;
    p++;
    in.link = (uint32_t)reading;
    in.bytes = number(&p);
    n_held = 0;
    looks = line[12] == ':';
    return (int32_t)in.bytes;
}

static int is_origin(void) {                    /* what is held: 1: it is one, 0: it may be, -1: it is not */
    uint32_t i = 1, digits = 0;
    if (held[0] != '"') return -1;
    for (; i < n_held && ((held[i] >= '0' && held[i] <= '9') || held[i] == '.'); i++) digits++;
    if (i < n_held && (held[i++] != '"' || digits < 7)) return -1;
    if (i < n_held && held[i++] != ',') return -1;
    for (digits = 0; i < n_held && held[i] >= '0' && held[i] <= '9'; i++) digits++;
    if (i < n_held) return held[i] == ',' && digits ? 1 : -1;
    return n_held < 28 ? 0 : -1;
}
static void take(net_sock_t *s, const uint8_t *p, uint32_t n, uint32_t left) {
    if (!s || !n || (s->gone && s->stream)) return;
    s->since = net_ms();
    if (s->stream) {
        if (n > ring_room(&s->rx)) { n = ring_room(&s->rx); net_fail(s, NET_RESET); }   /* a hole in it is worse than its end */
        ring_put(&s->rx, p, n);
        return;
    }
    if (n_packet + n <= sizeof packet) memcpy(packet + n_packet, p, n);
    n_packet += n;
    if (left) return;
    if (n_packet <= sizeof packet) net_datagram_in(s, in.ip ? in.ip : links[in.link].ip, in.ip ? in.port : links[in.link].port, packet, n_packet);
    n_packet = 0;
}
static void data(const uint8_t *p, uint32_t n, uint32_t left) {
    static uint32_t beyond;                     /* the number of bytes is without it: so far it is looked for after them */
    net_sock_t *s = links[in.link].s;
    while (looks && n) {
        if (!n_held) beyond = 0;
        held[n_held++] = *p++;
        n--;
        const int is = is_origin();
        if (!is) {
            if (!n && !left) { beyond++; at_more(1); }          /* if this is all, it is the CR of the next line */
            continue;
        }
        looks = false;
        const char *q = (const char *)held;
        const uint32_t ip = is > 0 ? address(&q) : 0, port = is > 0 ? (q++, number(&q)) : 0;
        if (is > 0 && (!s || !s->stream || (ip == s->peer && port == s->peer_port))) {
            in.ip = ip;
            in.port = (uint16_t)port;
            left = at_more(n_held - beyond);
        } else take(s, held, n_held - beyond, n + left);
    }
    take(s, p, n, left);
}

static at_answer_t line(char *l) {
    const uint32_t link = (uint32_t)(*l - '0');
    const char *p;
    if (!strcmp(l, "SEND OK")) return AT_SENT;
    if (!strcmp(l, "SEND FAIL")) return AT_NOT_SENT;
    if (!strncmp(l, "busy", 4)) return AT_BUSY;
    if (!strcmp(l, "ready")) at_lost = true;
    if (!strcmp(l, "WIFI GOT IP")) wifi = true;
    if (!strcmp(l, "WIFI DISCONNECT") && wifi) { wifi = false; net_facts.state = NET_JOINING; due = net_ms() + 20000; }
    if (link < LINKS && l[1] == ',') {
        if (!strcmp(l + 2, "CONNECT") && !links[link].open) {           /* somebody calls */
            net_sock_t *listener = net_listener(server), *s = listener ? net_incoming(listener, 0, 0) : NULL;
            links[link].open = true;
            links[link].closed = links[link].more = false;
            links[link].unwanted = !s;
            links[link].s = s;
            if (s) s->link = (int8_t)link;
        }
        if (!strcmp(l + 2, "CLOSED")) links[link].closed = true;
    }
    if (!strncmp(l, "+IPD,", 5)) { p = l + 5; const uint32_t k = number(&p); if (k < LINKS) links[k].more = true; }
    if (!strncmp(l, "AT version:", 11)) snprintf(net_facts.firmware, sizeof net_facts.firmware, "ESP, AT %.*s", (int)strcspn(l + 11, "( -"), l + 11);
    if (!strncmp(l, "+CIFSR:STAIP,", 13)) { p = l + 13; net_facts.ip = address(&p); }
    if (!strncmp(l, "+CWJAP:", 7) && (p = strchr(l, '"'))) snprintf(net_facts.network, sizeof net_facts.network, "%.*s", (int)strcspn(p + 1, "\""), p + 1);
    if (!strncmp(l, "+CWLAP:(", 8) && (p = strchr(l, '"'))) {
        const char *end = strstr(p + 1, "\","), *dbm = end ? end + 2 : "";
        char text[80];
        snprintf(text, sizeof text, "%-32.*s %.*s dBm%s", (int)(end ? end - p - 1 : 0), p + 1, (int)strcspn(dbm, ","), dbm, l[8] == '0' ? ", open" : "");
        net_say(text);
    }
    if (!strncmp(l, "+CIPDOMAIN:", 11) && net_ask.stage == ASK_ON_ITS_WAY) {
        p = l + 11;
        net_ask.ip = address(&p);
        if (net_ask.ip) net_ask.stage = ASK_KNOWN;
    }
    if (!strncmp(l, "+CIPSTAT", 8) && (p = strchr(l, ':'))) {   /* +CIPSTATUS:link,"TCP","ip",port,ours,1; from 5.x on +CIPSTATE */
        p++;
        const uint32_t k = number(&p);
        net_sock_t *s = k < LINKS ? links[k].s : NULL;
        if (s && s->stream && !s->peer && (p = strstr(p, "\",\""))) { p += 2; s->peer = address(&p); if (*p == ',') { p++; s->peer_port = (uint16_t)number(&p); } }
    }
    return AT_WAITS;
}
static const at_kind_t kind = { "\r\n", line, head, data };

/* ---- the work ---- */

static void link_off(uint32_t k) {
    if (links[k].s) links[k].s->link = -1;
    links[k].s = NULL;
    links[k].open = links[k].more = links[k].closed = links[k].unwanted = false;
}
/* What the module says of its links by itself, and what needs no command */
static void look(void) {
    for (uint32_t k = 0; k < LINKS; k++) {
        net_sock_t *s = links[k].s;
        if (!links[k].closed || (passive && links[k].more && s && !s->gone)) continue;
        if (s && s->stream && s->stage == NET_OPEN) {
            if (ring_used(&s->tx)) net_fail(s, NET_RESET);
            s->tx.tail = s->tx.head;
            s->ended = s->cut = true;
        }
        link_off(k);
    }
    for (net_sock_t *s = net_socks, *next; s; s = next) {
        next = s->next;
        if (s->gone && s->link < 0 && (s->stream || !ring_used(&s->tx))) net_done(s);
    }
}
static int free_link(void) {                    /* from the end: the module gives those who call the first one */
    for (int k = LINKS - 1; k >= 0; k--) if (!links[k].open) return k;
    return -1;
}
static bool wants_link(const net_sock_t *s) {
    return s->link < 0 && !s->local && (s->stream ? s->stage == NET_WANTED : s->asks || ring_used(&s->tx));
}
static bool wants_read(const net_sock_t *s) {
    if (s->link < 0 || !links[s->link].more || s->gone) return false;
    return ring_room(&s->rx) >= (!s->stream ? NET_HEAD + NET_DATAGRAM : ring_used(&s->rx) ? PIECE / 2 : 1);
}
static bool wants_send(const net_sock_t *s) {
    return s->link >= 0 && !links[s->link].closed && (s->stage == NET_OPEN || !s->stream) && ring_used(&s->tx);
}
/* The module cannot end only its half of a stream: when the program sends no more and waits for the other
 * side to end it, too, the module closes it after some quiet */
static bool wants_close(const net_sock_t *s) {
    if (s->link < 0 || links[s->link].closed) return false;
    if (s->stage == NET_FAILED) return true;
    return s->finished && !ring_used(&s->tx) && (s->gone || (!links[s->link].more && net_ms() - s->since > QUIET));
}
/* Who comes after the last one that had a turn */
static net_sock_t *next(bool (*wants)(const net_sock_t *)) {
    static uint32_t last;
    uint32_t n = 0, i = 0;
    for (net_sock_t *s = net_socks; s; s = s->next) n++;
    if (!n) return NULL;
    net_sock_t *s = net_socks;
    for (const uint32_t skip = (last + 1) % n; i < skip; i++) s = s->next;
    for (uint32_t k = 0; k < n; k++, i = i + 1 < n ? i + 1 : 0) {
        if (wants(s)) { last = i; return s; }
        s = s->next ? s->next : net_socks;
    }
    return NULL;
}

#define AT_GOES_ON true
#define IP(a) (unsigned)((a) & 255), (unsigned)((a) >> 8 & 255), (unsigned)((a) >> 16 & 255), (unsigned)((a) >> 24)
enum { USUAL_SPEED = 460800, AT_ONCE = 3000 };  /* ms: a connection that is refused fails before that */

static bool work(void) {
    static uint32_t k, n, done, before;
    static at_answer_t answer;
    static char quoted[2][140] CE_COLD_BSS;
    static datagram_t to;
    BEGIN(work_at)
    ASK(1000, "ATE0");
    ASK(1000, "AT+GMR");
    if (at_answer != AT_OK) return false;
    n = net_speed ? net_speed : USUAL_SPEED;
    if (n != net_facts.speed) {                 /* only until the module's next start */
        ASK(1000, "AT+UART_CUR=%u,8,1,0,0", (unsigned)n);
        if (at_answer == AT_OK) {
            before = net_facts.speed;
            serial_speed(n);
            WAIT(serial_ready());
            PAUSE(50);
            for (k = 0, done = 0; k < 6 && done < 3; k++) { ASK(300, "AT"); done += at_answer == AT_OK; }
            if (done < 3) {                     /* the wire is not good enough for that */
                ASK(300, "AT+UART_CUR=%u,8,1,0,0", (unsigned)before);
                net_speed = before;
                return false;
            }
            net_facts.speed = n;
        }
    }
    ASK(1000, "AT+CWMODE=1");
    ASK(1000, "AT+CIPSERVER=0");
    ASK(2000, "AT+CIPCLOSE=5");
    ASK(1000, "AT+CIPMUX=1");
    if (at_answer != AT_OK) { ASK(3000, "AT+RST"); return false; }      /* it is in the middle of something from before */
    ASK(1000, "AT+CIPRECVMODE=1");
    passive = at_answer == AT_OK;
    per_link = false;
    if (!passive) { ASK(1000, "AT+CIPRECVTYPE=5,1"); passive = per_link = at_answer == AT_OK; }
    ASK(1000, "AT+CIPDINFO=1");
    for (k = 0; k < LINKS; k++) links[k].closed = false;
    at_watch = true;
    at_lost = false;
    net_facts.state = NET_JOINING;
    due = net_ms() + 20000;                     /* after its start it joins the network that it knows, by itself */
    for (;;) {
        look();
        if (at_lost) return false;
        if (net_order.join) {
            net_order.join = net_order.joined = false;
            net_facts.state = NET_JOINING;
            at_quote(quoted[0], sizeof quoted[0], net_order.name);
            at_quote(quoted[1], sizeof quoted[1], net_order.password);
            ASK(35000, "AT+CWJAP=\"%s\",\"%s\"", quoted[0], quoted[1]);
            memset(quoted[1], 0, sizeof quoted[1]);
            memset(net_order.password, 0, sizeof net_order.password);
            net_order.well = wifi = at_answer == AT_OK;
            due = net_ms() + (wifi ? 15000 : 0);
            net_facts.ip = 0;
            if (wifi) ASK(1000, "AT+CWAUTOCONN=1");
        }
        if (net_order.list) {
            net_order.list = net_order.listed = false;
            ASK(15000, "AT+CWLAP");
            net_order.listed = true;
        }
        if (!wifi || !net_facts.ip) {           /* it may have one from before this program's start */
            net_facts.ip = 0;
            ASK(1000, "AT+CIFSR");
            if (at_answer == AT_SILENCE) return false;
            if (net_facts.ip) {
                wifi = true;
                ASK(1000, "AT+CWJAP?");
                net_facts.state = NET_UP;
            } else if ((int32_t)(net_ms() - due) >= 0) net_facts.state = NET_NO_WIFI;
            if (net_facts.state != NET_JOINING) net_order.joined = true;
            if (!net_facts.ip) {
                for (k = net_ms(); !net_order.join && !net_order.list && !(wifi && net_ms() - k > 200) && net_ms() - k < 1500; ) { YIELD; at_read(); }
                continue;
            }
        }
        if (net_ask.stage == ASK_WANTED) {
            net_ask.stage = ASK_ON_ITS_WAY;
            ASK(20000, "AT+CIPDOMAIN=\"%s\"", net_ask.name);
            if (net_ask.stage == ASK_ON_ITS_WAY) net_ask.stage = ASK_UNKNOWN;
        }
        if (server ? !net_listener(server) : net_listener(0) != NULL) {         /* the module has one at a time */
            if (server) { server = 0; ASK(2000, "AT+CIPSERVER=0"); }
            else {
                server = net_listener(0)->port;
                ASK(2000, "AT+CIPSERVER=1,%u", server);
                ASK(1000, "AT+CIPSTO=7200");    /* s; by itself it drops who is silent for three minutes */
            }
        }
        for (k = 0; k < LINKS; k++) {
            if (links[k].unwanted) { ASK(2000, "AT+CIPCLOSE=%u", (unsigned)k); link_off(k); continue; }
            if (!links[k].s || !links[k].s->of || links[k].s->peer) continue;
            if (per_link) ASK(1000, "AT+CIPRECVTYPE=%u,1", (unsigned)k);
            ASK(1000, per_link ? "AT+CIPSTATE?" : "AT+CIPSTATUS");      /* who is it? */
            if (links[k].s && !links[k].s->peer) links[k].s->peer = ~0u;
        }
        if ((int)(k = (uint32_t)free_link()) >= 0 && (now = next(wants_link))) {
            now->link = (int8_t)k;
            links[k].s = now;
            links[k].open = true;
            links[k].closed = links[k].more = false;
            before = net_ms();
            if (now->stream) {
                now->stage = NET_CONNECTING;
                ASK(75000, "AT+CIPSTART=%u,\"TCP\",\"%u.%u.%u.%u\",%u", (unsigned)k, IP(now->peer), now->peer_port);
            } else {
                to.ip = ~0u;                    /* it only listens */
                to.port = now->port;
                ring_get(&now->tx, &to, NET_HEAD, true);
                if (now->peer) { to.ip = now->peer; to.port = now->peer_port; }
                links[k].ip = to.ip;
                links[k].port = to.port;
                ASK(5000, "AT+CIPSTART=%u,\"UDP\",\"%u.%u.%u.%u\",%u,%u,0", (unsigned)k, IP(to.ip), to.port, now->port);
            }
            answer = at_answer;
            if (answer == AT_OK && per_link) ASK(1000, "AT+CIPRECVTYPE=%u,%u", (unsigned)k, now && now->stream);
            if (answer == AT_SILENCE) return false;
            if (answer != AT_OK) {
                if (now && now->stream) net_fail(now, net_ms() - before < AT_ONCE ? NET_REFUSED : NET_TIMEOUT);
                else if (now) now->tx.tail = now->tx.head;
                PAUSE(50);                      /* it may still say that it is closed */
                at_read();
                link_off(k);
            } else if (now) {
                if (now->stream) now->stage = NET_OPEN;
                now->ip = net_facts.ip;
            }
            now = NULL;
        }
        if (passive && (now = next(wants_read))) {
            k = (uint32_t)now->link;
            n = now->stream ? ring_room(&now->rx) : NET_DATAGRAM;
            if (n > PIECE) n = PIECE;
            links[k].more = false;
            in.bytes = 0;
            reading = (int)k;
            ASK(5000, "AT+CIPRECVDATA=%u,%u", (unsigned)k, (unsigned)n);
            reading = -1;
            if (at_answer == AT_SILENCE) return false;
            if (in.bytes == n || (in.bytes && now && !now->stream)) links[k].more = true;       /* maybe */
            now = NULL;
        }
        if ((now = next(wants_send))) {
            k = (uint32_t)now->link;
            n = ring_used(&now->tx);
            if (n > PIECE) n = PIECE;
            done = 0;
            if (!now->stream) { ring_get(&now->tx, &to, NET_HEAD, true); n = to.bytes; done = NET_HEAD; }
            if (now->stream || (to.ip == links[k].ip && to.port == links[k].port)) ASK(5000, "AT+CIPSEND=%u,%u", (unsigned)k, (unsigned)n);
            else ASK(5000, "AT+CIPSEND=%u,%u,\"%u.%u.%u.%u\",%u", (unsigned)k, (unsigned)n, IP(to.ip), to.port);
            if (at_answer == AT_PROMPT) {
                at_expect(60000);
                for (n += done; done < n; ) {   /* the module counts them: whatever happens, there have to be so many */
                    static const uint8_t zeros[16];
                    const uint8_t *p = zeros;
                    uint32_t size = sizeof zeros;
                    if (now) size = ring_piece(&now->tx, done, &p);
                    size = serial_write(p, size < n - done ? size : n - done);
                    done += size;
                    if (!size) { YIELD; at_read(); }
                }
                WAIT(at_done());
            }
            if (at_answer == AT_SILENCE) return false;
            if (now && (at_answer == AT_SENT || !now->stream)) ring_get(&now->tx, NULL, now->stream ? n : (uint32_t)NET_HEAD + to.bytes, false), now->since = net_ms();
            else if (now && at_answer == AT_NOT_SENT) PAUSE(200);       /* its buffer is full: later, once more */
            else if (now && !links[k].closed) net_fail(now, NET_RESET);
            now = NULL;
        }
        if ((now = next(wants_close))) {
            k = (uint32_t)now->link;
            ASK(5000, "AT+CIPCLOSE=%u", (unsigned)k);
            if (at_answer == AT_SILENCE) return false;
            if (now) { now->ended = now->cut = true; now = NULL; }
            link_off(k);
        }
        YIELD;
        at_read();
    }
    END
    return true;
}

void esp_start(void) {
    work_at = 0;
    wifi = false;
    reading = -1;
    server = 0;
    now = NULL;
    memset(links, 0, sizeof links);
    n_packet = 0;
    at_kind = &kind;
    at_reset();
}
bool esp_poll(void) {
    if (serial_there() && work()) return true;
    for (net_sock_t *s = net_socks; s; s = s->next) if (s->link >= 0) { s->link = -1; if (s->stream) net_fail(s, NET_RESET); }
    memset(links, 0, sizeof links);
    now = NULL;
    return false;
}
/* The link stays taken until the module has closed it */
void esp_forget(const net_sock_t *s) {
    if (s == now) now = NULL;
    for (uint32_t k = 0; k < LINKS; k++) if (links[k].s == s) { links[k].s = NULL; links[k].unwanted = true; }
}
