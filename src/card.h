/*
 * pico-pxa: the SD card, FatFs's or, as the USB port's disk, the computer's.
 * SPDX-License-Identifier: MIT
 */
#ifndef CARD_H
#define CARD_H

#include <stdbool.h>

typedef enum { CARD_OUT, CARD_HERE, CARD_AT_COMPUTER } card_state_t;
extern card_state_t card_state;
/* Where programs and settings are, and relative paths start: "/PXA/", or "/" on a card that
 * has no such folder and is read-only. */
extern const char *card_folder;

bool card_mount(void);
void card_eject(void);
bool card_can_be_disk(void);            /* a computer may be at the USB port */
bool card_to_computer(void);
void card_take_back(void);
bool card_has_computer(void);           /* a computer has set the device up */
bool card_poll(void);                   /* from the main loop; true: the computer had work for the card */

#endif
