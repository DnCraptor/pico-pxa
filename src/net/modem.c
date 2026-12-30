/*
 * pico-pxa: a modem with the ZiModem firmware: it joins the Wi-Fi network by AT commands, and passes IP
 * packets on by PPP; TCP/IP is on this side then: stack.c.
 * SPDX-License-Identifier: MIT
 *
 * What it answers, and when it does not, is as murm386's src/netdrv.c has found out (MIT, too).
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

enum { PPP_IP = 0x0021, PPP_IPCP = 0x8021, PPP_LCP = 0xc021 };
enum { CONF_REQ = 1, CONF_ACK, CONF_NAK, CONF_REJ, TERM_REQ, TERM_ACK, ECHO_REQ = 9, ECHO_REPLY };
enum { IPCP_IP = 3, IPCP_DNS = 129, MTU = 1500 };
enum { USUAL_SPEED = 230400 };

static bool ppp;                                /* what goes over the wire is that now */
static bool lcp, ipcp, listing;                 /* the modem agrees with our side of it */
static bool said;                               /* packets went to it since it was heard */
static uint8_t id;
static uint32_t heard, questions, ip, dns;      /* when it last said something right; what it has not answered since */
static uint8_t out_bytes[8192] CE_COLD_BSS, frame[MTU + 8] CE_COLD_BSS;
static net_ring_t out = { out_bytes, sizeof out_bytes, 0, 0 };
static uint32_t frame_n;
static uint16_t fcs_in, fcs_out;                /* RFC 1662's check: 0xf0b8 with itself */
static uint8_t escape;

static uint16_t fcs(uint16_t f, uint8_t c) {
    c ^= (uint8_t)f;
    c ^= (uint8_t)(c << 4);
    return (uint16_t)((f >> 8 | c << 8) ^ c >> 4 ^ c << 3);
}

/* ---- out ---- */

static void pump(void) {
    const uint8_t *p;
    for (uint32_t n; (n = ring_piece(&out, 0, &p)); ) {
        n = serial_write(p, n);
        if (!n) return;
        out.tail += n;
    }
}
bool modem_room(uint32_t n) { return ring_room(&out) >= 2 * n + 20; }   /* every byte may need an escape */
void modem_part(const void *data, uint32_t n) {
    for (const uint8_t *p = data; n--; p++) {
        uint8_t c = *p;
        fcs_out = fcs(fcs_out, c);
        if (c == 0x7e || c == 0x7d) { out.at[out.head++ % sizeof out_bytes] = 0x7d; c ^= 0x20; }
        out.at[out.head++ % sizeof out_bytes] = c;
    }
}
static void begin(uint16_t protocol) {          /* ZiModem takes only the long form of the head */
    const uint8_t head[4] = { 0xff, 0x03, (uint8_t)(protocol >> 8), (uint8_t)protocol };
    out.at[out.head++ % sizeof out_bytes] = 0x7e;
    fcs_out = 0xffff;
    modem_part(head, 4);
}
void modem_begin(void) { said = true; begin(PPP_IP); }
void modem_end(void) {
    const uint8_t tail[2] = { (uint8_t)~fcs_out, (uint8_t)(~fcs_out >> 8) };
    modem_part(tail, 2);
    out.at[out.head++ % sizeof out_bytes] = 0x7e;
    pump();
}
static void control(uint16_t protocol, uint8_t code, uint8_t number, const void *data, uint32_t n) {
    const uint8_t head[4] = { code, number, (uint8_t)((n + 4) >> 8), (uint8_t)(n + 4) };
    if (!modem_room(n + 4)) return;
    begin(protocol);
    modem_part(head, 4);
    modem_part(data, n);
    modem_end();
}
static void ask_lcp(void) {
    static const uint8_t options[4] = { 7, 2, 8, 2 };           /* the short form of the head, for what comes */
    control(PPP_LCP, CONF_REQ, ++id, options, sizeof options);
}
/* 0.0.0.0 asks for a value; before its version 4.0.3.4 the modem does not know that for DNS, and agrees
 * with it. Its own LCP request comes only once, and until that is confirmed it passes nothing on: one
 * damaged byte must not be the end of it, so here it is confirmed again; the number does not matter. */
static void ask_ipcp(void) {
    uint8_t options[12] = { IPCP_IP, 6, 0, 0, 0, 0, IPCP_DNS, 6 };
    memcpy(options + 2, &ip, 4);
    memcpy(options + 8, &dns, 4);
    control(PPP_LCP, CONF_ACK, 0, NULL, 0);
    control(PPP_IPCP, CONF_REQ, ++id, options, sizeof options);
}

/* ---- in ---- */

static void control_in(uint16_t protocol, const uint8_t *p, uint32_t n) {
    if (n < 4 || (uint32_t)(p[2] << 8 | p[3]) < 4 || (uint32_t)(p[2] << 8 | p[3]) > n) return;
    n = (uint32_t)(p[2] << 8 | p[3]) - 4;
    const uint8_t code = p[0], number = p[1];
    p += 4;
    if (code == CONF_REQ) control(protocol, CONF_ACK, number, p, n);
    else if (protocol == PPP_LCP) {
        if (code == CONF_ACK && number == id && !lcp) { lcp = true; ask_ipcp(); }
        if (code == ECHO_REQ) control(PPP_LCP, ECHO_REPLY, number, p, n);
    } else if (number == id && code == CONF_ACK) ipcp = true;
    else if (number == id && code == CONF_NAK) {
        for (; n >= 6 && p[1] == 6; p += 6, n -= 6) {
            if (p[0] == IPCP_IP) memcpy(&ip, p + 2, 4);
            if (p[0] == IPCP_DNS) memcpy(&dns, p + 2, 4);
        }
        ask_ipcp();
    }
}
static void frame_in(void) {
    const uint8_t *p = frame;
    uint32_t n = frame_n;
    if (n < 5 || n > sizeof frame || fcs_in != 0xf0b8) { if (n && ipcp) net_facts.damaged++; return; }     /* between two of them there may be anything */
    heard = net_ms();
    questions = 0;
    said = false;
    n -= 2;
    if (p[0] == 0xff && p[1] == 0x03) { p += 2; n -= 2; }
    uint16_t protocol = *p++;
    n--;
    if (!(protocol & 1) && n) { protocol = (uint16_t)(protocol << 8 | *p++); n--; }
    if (protocol == PPP_LCP || protocol == PPP_IPCP) control_in(protocol, p, n);
    if (protocol == PPP_IP && net_facts.state == NET_UP) stack_in(p, n);
}
static void frames_in(void) {
    const uint8_t *p;
    for (uint32_t n; (n = serial_read(&p)); serial_read_done(n)) for (uint32_t i = 0; i < n; i++) {
        uint8_t c = p[i];
        if (c == 0x7e) { frame_in(); frame_n = 0; fcs_in = 0xffff; escape = 0; continue; }
        if (c == 0x7d) { escape = 0x20; continue; }
        c ^= escape;
        escape = 0;
        fcs_in = fcs(fcs_in, c);
        if (frame_n < sizeof frame) frame[frame_n] = c;
        frame_n++;
    }
}

/* ---- commands ---- */

static at_answer_t line(char *l) { if (listing) net_say(l); return AT_WAITS; }
static const at_kind_t kind = { "\r", line, NULL, NULL };

static uint32_t work_at, *at_at, pause_ends;
#define AT_GOES_ON true

static bool work(void) {
    static uint32_t i, found, wanted, next_try, dead;
    BEGIN(work_at)
    found = net_facts.speed;
    wanted = net_speed ? net_speed : USUAL_SPEED;
    next_try = net_ms();                        /* to join: at its start it has tried that itself, before it answered */
    for (;;) {
        /* AT&W stores the speed, too: before that it gets its own one back */
        if (net_facts.speed != (net_order.join ? found : wanted)) {
            dead = net_order.join ? found : wanted;
            ASK(200, "ATB%u", (unsigned)dead);  /* it says OK half a second later, with the new speed */
            PAUSE(500);
            serial_speed(dead);
            WAIT(serial_ready());
            for (i = 0; i < 6; i++) { ASK(dead < 9600 ? 1200 : 350, "\rATQ0V1"); if (at_answer == AT_OK) break; }
            if (at_answer != AT_OK) { net_speed = dead > 115200 ? 115200 : 0; serial_reset(); return false; }    /* only that brings it back */
            PAUSE(200);
            at_read();
            net_facts.speed = dead;
        }
        if (net_order.join) {
            net_order.join = net_order.joined = false;
            net_facts.state = NET_JOINING;
            net_order.well = false;
            for (i = 0; i < 2 && !net_order.well && !strpbrk(net_order.name, ",\"") && !strchr(net_order.password, '"'); i++) {        /* a weak signal needs a second try */
                ASK(20000, "ATW\"%s,%s\"", net_order.name, net_order.password);
                net_order.well = at_answer == AT_OK;
            }
            memset(net_order.password, 0, sizeof net_order.password);
            if (net_order.well) ASK(10000, "AT&W");
            next_try = net_ms() + 60000;
            net_order.joined = !net_order.well;
            continue;
        }
        if (net_order.list) {
            net_order.list = net_order.listed = false;
            listing = true;
            ASK(30000, "ATW");
            listing = false;
            net_order.listed = true;
        }
        ASK(1000, "ATI3");
        if (at_answer == AT_OK) snprintf(net_facts.network, sizeof net_facts.network, "%.32s", at_line);
        ASK(1000, "ATI2");
        if (at_answer != AT_OK) { ASK(1000, "ATI2"); if (at_answer != AT_OK) return false; }
        if (!at_line[0] || !strcmp(at_line, "0.0.0.0")) {
            if (*net_facts.network && (int32_t)(net_ms() - next_try) >= 0) {
                net_facts.state = NET_JOINING;
                ASK(20000, "ATC");
                next_try = net_ms() + 30000;
                if (at_answer == AT_OK) continue;
            }
            net_facts.state = NET_NO_WIFI;
            net_order.joined = true;
            for (i = net_ms(); !net_order.join && !net_order.list && net_ms() - i < 2000; ) { YIELD; at_read(); }
            continue;
        }

        ASK(400, "AT+PPP");                     /* no answer: it does that */
        if (at_answer == AT_ERROR) { PAUSE(3000); return false; }
        PAUSE(1100);                            /* what comes in the first second it throws away */
        for (const uint8_t *p; (i = serial_read(&p)); ) serial_read_done(i);
        out.head = out.tail = frame_n = 0;
        fcs_in = 0xffff;
        ip = dns = id = 0;
        lcp = ipcp = false;
        ppp = true;
        for (dead = net_ms(); !(ipcp && ip); ) {
            if (net_ms() - dead > 10000) break;
            if (lcp) ask_ipcp(); else ask_lcp();
            for (i = net_ms(); net_ms() - i < 1000 && !(ipcp && ip); ) YIELD;
        }
        while (ip && ipcp && !net_order.join && !net_order.list) {
            if (ip != net_facts.ip) {
                stack_up(ip, dns);
                net_facts.ip = ip;
                net_facts.state = NET_UP;
                net_order.joined = true;
            }
            if (net_ms() - heard > (said ? 3000 : 10000)) {     /* it confirms our address at any time, or tells the one that it has now */
                if (questions++ >= 4) break;
                ask_ipcp();
                PAUSE(1000);
            }
            YIELD;
        }
        if (net_facts.ip) stack_down();
        net_facts.ip = 0;
        net_facts.state = NET_JOINING;
        for (i = 0; i < 5; i++) {               /* back to commands */
            ppp = true;
            control(PPP_LCP, TERM_REQ, ++id, NULL, 0);
            PAUSE(100);
            ppp = false;
            at_reset();
            ASK(net_facts.speed < 9600 ? 1200 : 350, "\rATQ0V1");
            if (at_answer == AT_OK) break;
        }
        if (at_answer != AT_OK) return false;
        PAUSE(200);
        at_read();
    }
    END
    return true;
}

void modem_start(void) {
    work_at = 0;
    ppp = listing = false;
    at_kind = &kind;
    at_reset();
    net_facts.state = NET_JOINING;
}
bool modem_poll(void) {
    if (!serial_there()) return false;
    if (ppp) { pump(); frames_in(); if (net_facts.state == NET_UP) stack_poll(); }
    return work();
}
