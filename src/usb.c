/*
 * pico-pxa: the USB port: for a keyboard, a mouse, a pad, a stick, or for a computer.
 * SPDX-License-Identifier: MIT
 *
 * TinyUSB is here in both roles, one at a time. The host is murr's. The device is the SDK's stdio_usb,
 * the console, to which card.c adds the disk; the SDK leaves it out of an image that has a host as well,
 * so CMakeLists.txt compiles it as if there were none, and it starts here, not with the rest of stdio.
 * Each start resets the controller, so a new role finds it as after a restart of the board.
 */
#include <stdio.h>

#include "frank/platform.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "pico/critical_section.h"
#include "pico/stdlib.h"

#include "usb.h"
#include "usbserial.h"

#if FRANK_USB_HOST
#include "usbhid.h"

static volatile bool host = true, busy;

/* murr's keyboard and its stick come here (-Wl,--wrap) */
void __real_frank_usb_poll(void (*task)(void));
void __wrap_frank_usb_poll(void (*task)(void)) {
    if (!host || __get_current_exception()) return;
    busy = true;
    __real_frank_usb_poll(task);
    usbserial_task();
    busy = false;
}
bool usb_busy(void) { return busy; }
bool usb_key_held(uint8_t hid) { return host && usbhid_key_held(hid); }
bool usb_mouse(void) { return host && usbhid_mouse_connected(); }
#else
bool usb_busy(void) { return false; }
bool usb_key_held(uint8_t hid) { (void)hid; return false; }
bool usb_mouse(void) { return false; }
#endif

#if FRANK_USB_HOST == 1
#include "pico/stdio_usb.h"
#include "tusb.h"
#include "host/hcd.h"

enum { NOBODY = 30, GONE = 5 };                 /* s; the first is murm386's */
static uint32_t since;                          /* us: when the role began, or the computer was last there */
static bool seen, stays;

extern critical_section_t rp2usb_lock;          /* of TinyUSB's driver: each start takes a new one */

/* All devices go first, while the controller still runs: TinyUSB stops their transfers in it, and
 * waits for that. murr restarts the host through here as well. */
bool __real_tuh_deinit(uint8_t port);
bool __wrap_tuh_deinit(uint8_t port) {
    if (!tuh_inited()) return true;
    irq_set_enabled(USBCTRL_IRQ, false);
    hcd_event_device_remove(port, false);
    tuh_task();
    bool ok = __real_tuh_deinit(port);
    critical_section_deinit(&rp2usb_lock);
    return ok;
}

/* The settings, read before murr's input starts, may have given the port away */
void __real_usbhid_init(void);
void __wrap_usbhid_init(void) { if (host) __real_usbhid_init(); }

bool __real_stdio_usb_init(void);
bool __wrap_stdio_usb_init(void) { return false; }

bool usb_can_change(void) { return true; }
usb_role_t usb_role(void) { return host ? USB_FOR_KEYBOARD : USB_FOR_COMPUTER; }

void usb_be(usb_role_t role, bool always) {
    stays = always;
    if (role == usb_role()) return;
    busy = true;
    if (role == USB_FOR_COMPUTER) {
        tuh_deinit(0);
        host = false;
        seen = false;
        since = time_us_32();
        __real_stdio_usb_init();
    } else {
        stdio_usb_deinit();
        critical_section_deinit(&rp2usb_lock);
        host = true;
        usbhid_init();
    }
    busy = false;
}

uint32_t usb_seconds_left(void) {
    if (tud_ready()) { seen = true; since = time_us_32(); return ~0u; }
    if (host || (seen && stays)) return ~0u;
    uint32_t s = (time_us_32() - since) / 1000000, all = seen ? GONE : NOBODY;
    return s < all ? all - s : 0;
}
bool usb_poll_due(void) { return host || !usb_seconds_left(); }
void usb_poll(void) {
    if (host) frank_usb_poll(usbhid_task);
    else if (usb_poll_due()) {
        printf("%s: the USB port is for a keyboard or a stick again\n", seen ? "the computer has gone" : "no computer");
        usb_be(USB_FOR_KEYBOARD, true);
    }
}
#else
bool usb_can_change(void) { return false; }
usb_role_t usb_role(void) { return FRANK_USB_HOST == 3 ? USB_FOR_KEYBOARD : USB_FOR_COMPUTER; }
void usb_be(usb_role_t role, bool always) { (void)role; (void)always; }
uint32_t usb_seconds_left(void) { return ~0u; }
bool usb_poll_due(void) { return FRANK_USB_HOST; }
void usb_poll(void) {
#if FRANK_USB_HOST
    frank_usb_poll(usbhid_task);
#endif
}
#endif
