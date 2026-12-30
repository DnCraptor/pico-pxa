/*
 * pico-pxa: the network on the board: which module it is, the settings, the command "wifi". The rest is
 * src/net.
 * SPDX-License-Identifier: MIT
 */
#ifndef NETWORK_H
#define NETWORK_H

#include <stdbool.h>
#include <stdint.h>

enum { NETWORK_NONE, NETWORK_USB, NETWORK_PINS };               /* and what follows: other pins */
extern const uint32_t network_kinds;
const char *network_name(uint32_t kind);        /* in config.ini: "none", "usb", "gpio38" */
const char *network_label(uint32_t kind);
bool network_can(uint32_t kind);                /* this chip has the pins, and the console is not there */
bool network_uses(uint32_t kind, uint32_t pin);
void network_be(uint32_t kind, uint32_t speed); /* speed 0: the module's usual one */
bool network_takes(uint32_t pin);               /* the pin is a module's now */

void network_start(void);                       /* the command */
bool network_due(void);                         /* there is work for the network */
void network_tell(void);                        /* says what has changed */
void network_poll(void);                        /* while no program runs, or it stands still for the menus */

void serial_pins(uint32_t tx);                  /* serial.c: for WIRE_PINS; the next one is RX */

#endif
