/*
 * pico-pxa: the picture of a program with windows, instead of the text.
 * SPDX-License-Identifier: MIT
 */
#ifndef SCREEN_H
#define SCREEN_H

#include <stdbool.h>

/* The setting: 320x240 or, as a Pocket PC's, 240x320, for the next program; AUTO: what it was made for. TURNED: 240x320 for
 * a program that wants the device held sideways: the monitor shows it turned to the left or right, at once. */
enum { SCREEN_AUTO, SCREEN_WIDE, SCREEN_TALL, SCREEN_TURNED_LEFT, SCREEN_TURNED_RIGHT };
extern uint32_t screen_choice;
/* A way on the monitor as one on the program's screen */
void screen_way(int *dx, int *dy);
/* The program has windows: the mouse and the keys are its own. */
bool screen_on(void);
/* It stands still and a menu is open: the menu's window over its picture. */
void screen_menu(bool open);

#endif
