/*
 * pico-pxa: sockets by lwIP, for a modem that passes IP packets on.
 * SPDX-License-Identifier: MIT
 *
 * What a program sends stays in its socket's ring until the other side has confirmed it: lwIP gets no
 * copy. So a socket's memory may go only when lwIP has forgotten it.
 */
#include <string.h>

#include "lwip/dns.h"
#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "net.h"

_Static_assert(TCP_WND <= NET_STREAM_IN && TCP_SND_BUF >= NET_STREAM_OUT, "lwIP's windows and the sockets' rings");

static struct netif wire;
static bool begun, up, full;                    /* full: the modem did not take a packet */

uint32_t sys_now(void) { return net_ms(); }

static err_t packet_out(struct netif *n, struct pbuf *p, const ip4_addr_t *to) {
    (void)n; (void)to;
    if (!modem_room(p->tot_len)) { full = true; return ERR_MEM; }
    modem_begin();
    for (; p; p = p->next) modem_part(p->payload, p->len);
    modem_end();
    return ERR_OK;
}
void stack_in(const uint8_t *packet, uint32_t n) {
    struct pbuf *p = up && n >= 20 && n <= 1500 ? pbuf_alloc(PBUF_RAW, (uint16_t)n, PBUF_POOL) : NULL;
    if (!p) return;
    pbuf_take(p, packet, (uint16_t)n);
    if (wire.input(p, &wire) != ERR_OK) pbuf_free(p);
}

/* ---- streams ---- */

static err_t received(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t e) {
    net_sock_t *s = arg;
    (void)e;
    if (!p) { s->ended = true; return ERR_OK; }
    if (s->gone) {                              /* nobody reads it */
        tcp_recved(pcb, p->tot_len);
        pbuf_free(p);
        return ERR_OK;
    }
    if (ring_room(&s->rx) < p->tot_len) return ERR_MEM;         /* it comes again */
    for (struct pbuf *q = p; q; q = q->next) ring_put(&s->rx, q->payload, q->len);
    pbuf_free(p);
    return ERR_OK;
}
static err_t confirmed(void *arg, struct tcp_pcb *pcb, uint16_t n) {
    net_sock_t *s = arg;
    (void)pcb;
    s->tx.tail += n;
    s->flying -= n;
    return ERR_OK;
}
static void failed(void *arg, err_t e) {        /* lwIP has forgotten it already */
    net_sock_t *s = arg;
    s->pcb = NULL;
    s->flying = 0;
    s->tx.tail = s->tx.head;
    if (s->stage == NET_CONNECTING) net_fail(s, e == ERR_RST ? NET_REFUSED : NET_TIMEOUT);
    else if (!s->ended || !s->cut) net_fail(s, e == ERR_ABRT ? NET_TIMEOUT : NET_RESET);
}
static err_t connected(void *arg, struct tcp_pcb *pcb, err_t e) {
    net_sock_t *s = arg;
    (void)pcb; (void)e;
    s->stage = NET_OPEN;
    s->ip = net_facts.ip;
    return ERR_OK;
}
static void take(net_sock_t *s, struct tcp_pcb *pcb) {
    s->pcb = pcb;
    s->flying = 0;
    s->shown = s->rx.tail;
    tcp_arg(pcb, s);
    tcp_recv(pcb, received);
    tcp_sent(pcb, confirmed);
    tcp_err(pcb, failed);
}
static err_t accepted(void *arg, struct tcp_pcb *pcb, err_t e) {
    if (e != ERR_OK || !pcb) return ERR_VAL;
    net_sock_t *s = net_incoming(arg, pcb->remote_ip.addr, pcb->remote_port);
    if (!s) return ERR_MEM;
    take(s, pcb);
    return ERR_OK;
}
static bool is_listener(const net_sock_t *s) { return s->pcb && s->stream && ((const struct tcp_pcb *)s->pcb)->state == LISTEN; }
static void drop(net_sock_t *s) {               /* at once */
    if (!s->pcb) return;
    if (!s->stream) udp_remove(s->pcb);
    else if (is_listener(s)) { tcp_arg(s->pcb, NULL); tcp_close(s->pcb); }
    else { tcp_arg(s->pcb, NULL); tcp_recv(s->pcb, NULL); tcp_sent(s->pcb, NULL); tcp_err(s->pcb, NULL); tcp_abort(s->pcb); }
    s->pcb = NULL;
    s->flying = 0;
}
static struct tcp_pcb *new_stream(const net_sock_t *s) {
    struct tcp_pcb *pcb = tcp_new();
    if (!pcb) return NULL;
    ip_set_option(pcb, SOF_REUSEADDR);
    tcp_nagle_disable(pcb);                     /* the ring gathers what is sent while the wire is busy */
    if (tcp_bind(pcb, IP_ADDR_ANY, s->port) == ERR_OK) return pcb;
    tcp_abort(pcb);
    return NULL;
}
static void stream(net_sock_t *s) {
    struct tcp_pcb *pcb = s->pcb;
    if (s->listens) {
        if (pcb || !(pcb = new_stream(s))) return;
        struct tcp_pcb *l = tcp_listen_with_backlog(pcb, s->backlog);
        if (!l) { tcp_abort(pcb); return; }
        s->pcb = l;
        tcp_arg(l, s);
        tcp_accept(l, accepted);
        return;
    }
    if (s->stage == NET_WANTED) {
        const ip_addr_t to = IPADDR4_INIT(s->peer);
        if (!(pcb = new_stream(s))) return;
        take(s, pcb);
        s->stage = NET_CONNECTING;
        if (tcp_connect(pcb, &to, s->peer_port, connected) != ERR_OK) { drop(s); net_fail(s, NET_NO_WAY); }
        return;
    }
    if (!pcb) return;
    if (s->gone && (s->stage == NET_CONNECTING || is_listener(s))) { drop(s); return; }
    if (s->stage != NET_OPEN) return;
    const uint32_t read = s->rx.tail - s->shown;
    if (read >= TCP_MSS || (read && !ring_used(&s->rx))) { tcp_recved(pcb, (uint16_t)read); s->shown += read; }
    bool more = full;
    while (!s->cut && ring_used(&s->tx) > s->flying) {
        const uint8_t *p;
        uint32_t n = ring_piece(&s->tx, s->flying, &p);
        if (n > tcp_sndbuf(pcb)) n = tcp_sndbuf(pcb);
        if (!n || tcp_write(pcb, p, (uint16_t)n, 0) != ERR_OK) break;
        s->flying += n;
        more = true;
    }
    if (s->finished && !s->cut && ring_used(&s->tx) == s->flying && tcp_shutdown(pcb, 0, 1) == ERR_OK) s->cut = true;
    if (s->cut && !s->flying && (s->gone || s->ended)) {        /* the rest is lwIP's own; it frees such a one without a word */
        tcp_arg(pcb, NULL); tcp_recv(pcb, NULL); tcp_sent(pcb, NULL); tcp_err(pcb, NULL);
        tcp_close(pcb);
        s->pcb = NULL;
        return;
    }
    if (more) tcp_output(pcb);
}

/* ---- datagrams ---- */

static void datagram(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *from, uint16_t port) {
    static uint8_t one[NET_DATAGRAM] CE_COLD_BSS;
    (void)pcb;
    if (p->tot_len <= sizeof one) {
        const uint32_t n = pbuf_copy_partial(p, one, p->tot_len, 0);
        net_datagram_in(arg, ip4_addr_get_u32(ip_2_ip4(from)), port, one, n);
    }
    pbuf_free(p);
}
static void datagrams(net_sock_t *s) {
    if (!s->pcb && (s->asks || ring_used(&s->tx))) {
        struct udp_pcb *pcb = udp_new();
        if (!pcb) return;
        ip_set_option(pcb, SOF_REUSEADDR | SOF_BROADCAST);
        if (udp_bind(pcb, IP_ADDR_ANY, s->port) != ERR_OK) { udp_remove(pcb); s->tx.tail = s->tx.head; return; }
        udp_recv(pcb, datagram, s);
        s->pcb = pcb;
        s->ip = net_facts.ip;
    }
    for (datagram_t to; s->pcb && ring_used(&s->tx); ) {
        ring_get(&s->tx, &to, NET_HEAD, true);
        if (!modem_room(to.bytes + 28u)) return;
        struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, to.bytes, PBUF_RAM);
        if (!p) return;
        const ip_addr_t at = IPADDR4_INIT(to.ip);
        ring_get(&s->tx, NULL, NET_HEAD, false);
        ring_get(&s->tx, p->payload, to.bytes, false);
        udp_sendto(s->pcb, p, &at, to.port);
        pbuf_free(p);
    }
}

/* ---- all ---- */

static void found(const char *name, const ip_addr_t *a, void *arg) {
    (void)arg;
    if (net_ask.stage != ASK_ON_ITS_WAY || strcmp(name, net_ask.name)) return;
    net_ask.stage = a ? ASK_KNOWN : ASK_UNKNOWN;
    if (a) net_ask.ip = ip4_addr_get_u32(ip_2_ip4(a));
}
void stack_poll(void) {
    if (!up) return;
    if (net_ask.stage == ASK_WANTED) {
        ip_addr_t a;
        net_ask.stage = ASK_ON_ITS_WAY;
        const err_t e = dns_gethostbyname(net_ask.name, &a, found, NULL);
        if (e == ERR_OK) found(net_ask.name, &a, NULL);
        else if (e != ERR_INPROGRESS) net_ask.stage = ASK_UNKNOWN;
    }
    for (net_sock_t *s = net_socks, *next; s; s = next) {
        next = s->next;
        if (s->local) continue;
        if (s->stream) stream(s); else datagrams(s);
        if (s->gone && (!s->pcb || !s->stream) && !ring_used(&s->tx)) { drop(s); net_done(s); }
    }
    full = false;
    sys_check_timeouts();
}

static err_t begin(struct netif *n) {
    n->name[0] = 'p';
    n->name[1] = 'p';
    n->mtu = 1500;
    n->output = packet_out;
    return ERR_OK;
}
void stack_up(uint32_t ip, uint32_t dns) {
    static const uint32_t others[2] = { 0x01010101, 0x08080808 };
    const ip4_addr_t ours = { ip }, mask = { ~0u }, way = { 0 };
    const uint32_t servers[4] = { dns ? dns : (ip & 0xffffff) | 1u << 24, dns ? (ip & 0xffffff) | 1u << 24 : others[1], others[0], dns ? others[1] : (ip & 0xffffff) | 254u << 24 };
    if (up) stack_down();
    if (!begun) lwip_init();
    begun = true;
    netif_add(&wire, &ours, &mask, &way, NULL, begin, ip_input);
    netif_set_default(&wire);
    netif_set_link_up(&wire);
    netif_set_up(&wire);
    for (uint8_t i = 0; i < 4; i++) { const ip_addr_t a = IPADDR4_INIT(servers[i]); dns_setserver(i, &a); }
    up = true;
}
void stack_down(void) {
    if (!up) return;
    for (net_sock_t *s = net_socks; s; s = s->next) {
        if (!s->pcb) continue;
        drop(s);
        s->tx.tail = s->tx.head;
        if (s->stream && !s->listens) net_fail(s, NET_RESET);
    }
    if (net_ask.stage == ASK_ON_ITS_WAY) net_ask.stage = ASK_UNKNOWN;
    netif_remove(&wire);
    up = false;
}
void stack_forget(net_sock_t *s) { drop(s); }
