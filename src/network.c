/*
 * pico-pxa: the network on the board: which module it is, the settings, the command "wifi".
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "frank/platform.h"
#include "hardware/regs/sysinfo.h"
#include "pico/rand.h"
#include "pico/stdlib.h"

#include "ce.h"
#include "net/net.h"
#include "network.h"

/* ---- the platform of src/net ---- */

uint32_t net_ms(void) { return to_ms_since_boot(get_absolute_time()); }
uint32_t net_random(void) { return get_rand_32(); }
void net_say(const char *line) { printf("  %s\n", line); }
void net_wrong(const char *what) { panic("lwIP: %s", what); }
void net_time(uint32_t utc) {
    static bool said;
    ce_clock_utc(utc);
    const uint32_t t = ce_fat_time();
    if (!said) printf("network: it is %lu-%02lu-%02lu %02lu:%02lu\n", (unsigned long)(1980 + (t >> 25)), (unsigned long)(t >> 21 & 15),
                      (unsigned long)(t >> 16 & 31), (unsigned long)(t >> 11 & 31), (unsigned long)(t >> 5 & 63));
    said = true;
}

/* ---- the kinds ---- */

typedef struct { const char *name, *label; uint8_t tx; } kind_t;
static const kind_t kinds[] = {     /* NETWORK_... */
    { "none", "None", 0 }, { "usb", "ZiModem at USB", 0 },
#define PINS(tx, rx) { "gpio" #tx, "ESP-01S, GPIO " #tx "-" #rx, tx }
#if FRANK_TARGET_M2                             /* those that are free, or belong to what can be left out */
    PINS(38, 39), PINS(20, 21), PINS(0, 1), PINS(22, 23), PINS(26, 27),
#elif FRANK_TARGET_M1                           /* the pad's, the PS/2 mouse's, free (unless the board has an SPI PSRAM of its own) */
    PINS(16, 17), PINS(14, 15), PINS(20, 21),
#elif FRANK_TARGET_OP                           /* free, the pad's, the PS/2 mouse's */
    PINS(10, 11), PINS(20, 21), PINS(2, 3),
#elif FRANK_TARGET_OL                           /* the UART's, free */
    PINS(0, 1), PINS(4, 5), PINS(36, 37),
#elif FRANK_TARGET_Z0                           /* TXD and RXD of the Raspberry Pi's header, free, the PS/2 mouse's */
    PINS(14, 15), PINS(22, 23), PINS(0, 1),
#elif FRANK_TARGET_C2                           /* the UART's, free */
    PINS(0, 1), PINS(2, 3),
#elif FRANK_GPIO_ESP_TX == 38
    PINS(38, 39),
#elif FRANK_GPIO_ESP_TX == 36
    PINS(36, 37),
#elif FRANK_GPIO_ESP_TX == 20
    PINS(20, 21),
#endif
    { NULL, NULL, 0 }                           /* so that it has NETWORK_PINS + 1 on any board */
};
const uint32_t network_kinds = count_of(kinds) - 1;
static uint32_t kind;

const char *network_name(uint32_t k) { return kinds[k].name; }
const char *network_label(uint32_t k) { return kinds[k].label; }
#define UART_OF(pin) (((pin) + 4) / 8 % 2)
bool network_can(uint32_t k) {
    if (k == NETWORK_USB) return FRANK_USB_HOST;
    if (k < NETWORK_PINS) return true;
#if LIB_PICO_STDIO_UART
    if (UART_OF(kinds[k].tx) == PICO_DEFAULT_UART) return false;        /* the console's, at whichever pins */
#endif
    return kinds[k].tx < 30 || !(*(io_ro_32 *)(SYSINFO_BASE + SYSINFO_PACKAGE_SEL_OFFSET) & 1);         /* 1: an RP2350A */
}
bool network_uses(uint32_t k, uint32_t pin) { return k >= NETWORK_PINS && pin - kinds[k].tx < 2; }
bool network_takes(uint32_t pin) { return network_uses(kind, pin); }
void network_be(uint32_t k, uint32_t speed) {
    if (!network_can(k)) k = NETWORK_NONE;
    if (k != kind) net_start(WIRE_NONE, 0);
    kind = k;
    if (k >= NETWORK_PINS) serial_pins(kinds[k].tx);
    net_start(k == NETWORK_NONE ? WIRE_NONE : k == NETWORK_USB ? WIRE_USB : WIRE_PINS, speed);
}

/* ---- what the user hears of it ---- */

static bool joins, lists;
static void describe(void) {
    char line[100];
    for (uint32_t i = 0; i < 3; i++) { net_describe(line, sizeof line, i); if (*line) printf("network: %s\n", line); }
}
void network_tell(void) {
    static net_state_t was;
    const net_state_t is = net_state();
    bool well;
    if (is != was && (is == NET_UP || is == NET_NO_WIFI || is == NET_OFF || was == NET_UP)) describe();
    was = is;
    if (joins && net_joined(&well)) { joins = false; if (!well) printf("network: the Wi-Fi network does not take us: is it in reach, is the password right?\n"); }
    if (lists && net_listed()) { lists = false; printf("network: that was the list\n"); }
}
bool network_due(void) { return net_socks || net_state() != NET_OFF; }
void network_poll(void) { net_poll(); network_tell(); }

/* The next word, maybe in quotes; what is behind it */
static const char *word(const char *s, char *to, uint32_t cap) {
    s += strspn(s, " ");
    const char *end = *s == '"' ? "\"" : " ";
    s += *s == '"';
    const uint32_t n = strcspn(s, end);
    snprintf(to, cap, "%.*s", (int)n, s);
    return s + n + (s[n] != 0);
}
static void cmd_wifi(const char *line) {
    char name[33], password[65];
    word(word(line, name, sizeof name), password, sizeof password);
    if (!*name) { describe(); return; }
    if (net_state() <= NET_LOOKING) { describe(); return; }
    if (!strcasecmp(name, "/L")) { net_list(); lists = true; printf("network: looking for Wi-Fi networks\n"); return; }
    net_join(name, password);
    joins = true;
    printf("network: joining %s\n", name);
}
void network_start(void) {
    frank_console_add("wifi", cmd_wifi, "how the network is; /L: the Wi-Fi networks; NAME [PASSWORD]: joins one, and the module keeps it");
}
