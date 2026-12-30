/*
 * pico-pxa: the wire to a network module for ce.c. FILE.net, if it is there, says which one: "pins" or "usb",
 * and maybe a speed. UART 0 of the board is the wire then; UART 1 tells the model at its other end
 * (tests/net) what a wire has besides bytes: "speed N", "reset".
 * SPDX-License-Identifier: MIT
 */
#include <stdlib.h>
#include <time.h>

#include "host.h"
#include "ce.h"
#include "../../src/net/net.h"
#include "../../src/net/serial.h"

#define UART(n, reg) (*(volatile uint32_t *)(uintptr_t)(0x50200000 + (n) * 0x1000 + (reg)))    /* CMSDK: 0 data, 4 state, 8 control, 16 divider */
#ifndef MS
#define MS 20000
#endif

static uint8_t in[8192];
static volatile uint32_t head;
static uint32_t tail, reset_at, lost, changed;
static bool there;

uint32_t net_ms(void) { return ticks() / MS; }
uint32_t net_random(void) { static uint32_t r = 2463534242u; r ^= ticks(); r ^= r << 13; r ^= r >> 17; return r ^= r << 5; }
void net_wrong(const char *s) { sayf("[lwip] %s\n", s); quit(5); }
void net_say(const char *s) { sayf("  %s\n", s); }
void net_time(uint32_t utc) { static char text[40]; time_t t = (time_t)utc; strftime(text, sizeof text, "%Y-%m-%d %H:%M", gmtime(&t)); sayf("[net] the time: %s\n", text); }

static void put(uint32_t n, char c) { while (UART(n, 4) & 1) { } UART(n, 0) = (uint8_t)c; }
static void order(const char *s) { while (*s) put(1, *s++); put(1, '\n'); }
void isr_wire(void) {
    UART(0, 12) = 2;                            /* seen */
    while (UART(0, 4) & 2) {
        const uint8_t c = (uint8_t)UART(0, 0);
        if (head - tail < sizeof in) in[head++ % sizeof in] = c; else lost++;
    }
}
void serial_open(net_wire_t wire) {
    there = wire != WIRE_NONE;
    for (uint32_t n = 0; there && n < 2; n++) { UART(n, 16) = 16; UART(n, 8) = n ? 3 : 11; }
    *(volatile uint32_t *)0xe000e104 = 2;       /* interrupt 33: to read, as qemu has it */
    reset_at = net_ms();
}
bool serial_there(void) { return there; }
void serial_speed(uint32_t baud) {
    char text[24] = "speed ", *p = text + sizeof text - 1;
    *p = 0;
    do *--p = (char)('0' + baud % 10); while (baud /= 10);
    memmove(text + 6, p, strlen(p) + 1);
    order(text);
    changed = net_ms();
}
bool serial_ready(void) { return net_ms() - changed >= 5; }
void serial_reset(void) { order("reset"); reset_at = net_ms(); }
uint32_t serial_awake(void) { return net_ms() - reset_at; }
uint32_t serial_read(const uint8_t **data) {
    const uint32_t at = tail % sizeof in, n = head - tail;
    *data = in + at;
    return n < sizeof in - at ? n : sizeof in - at;
}
void serial_read_done(uint32_t n) { tail += n; }
uint32_t serial_write(const void *data, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) { if (UART(0, 4) & 1) return i; UART(0, 0) = ((const uint8_t *)data)[i]; }
    return n;
}
uint32_t serial_lost(void) { return lost; }

/* What the settings and the console do on the board: FILE.net */
void net_open_file(const char *program) {
    char name[200], text[200] = "";
    strncpy(name, program, sizeof name - 5);
    strcat(name, ".net");
    uint32_t a[3] = { (uint32_t)(uintptr_t)name, 1, strlen(name) }, f = semihost(1, a), r[3] = { f, (uint32_t)(uintptr_t)text, sizeof text - 1 };
    if (f == ~0u) return;
    semihost(6, r);
    semihost(2, &f);
    const char *speed = strpbrk(text, " \n");
    net_start(!strncmp(text, "usb", 3) ? WIRE_USB : WIRE_PINS, speed ? strtoul(speed, NULL, 10) : 0);
    const char *join = strstr(text, "join ");   /* "join NAME PASSWORD" */
    if (strstr(text, "list")) net_list();
    if (join) {
        static char who[33], password[65];
        join += 5;
        const uint32_t n = strcspn(join, " \n");
        memcpy(who, join, n);
        if (join[n] == ' ') { join += n + 1; memcpy(password, join, strcspn(join, "\n")); }
        net_join(who, password);
    }
    bool well;
    for (const uint32_t from = net_ms(); net_ms() - from < 60000; ) {
        net_poll();
        if ((net_state() == NET_UP || (net_state() == NET_NO_WIFI && (!join || net_joined(&well)))) && (!strstr(text, "list") || net_listed())) break;
    }
    if (join) sayf("[net] joined: %s\n", net_joined(&well) && well ? "yes" : "no");
    for (uint32_t i = 0; i < 3; i++) { net_describe(text, sizeof text, i); if (*text) sayf("[net] %s\n", text); }
}

#ifndef WITH_LWIP                               /* no Pico SDK here: no modem */
void stack_up(uint32_t ip, uint32_t dns) { (void)ip; (void)dns; }
void stack_down(void) { }
void stack_poll(void) { }
void stack_in(const uint8_t *packet, uint32_t n) { (void)packet; (void)n; }
void stack_forget(net_sock_t *s) { (void)s; }
#endif
