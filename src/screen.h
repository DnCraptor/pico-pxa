/*
 * pico-pxa: the picture of a program with windows, instead of the text.
 * SPDX-License-Identifier: MIT
 */
#ifndef SCREEN_H
#define SCREEN_H

#include <stdbool.h>

/* The setting: 240x320, as a Pocket PC's, instead of 320x240. For the next program. */
extern bool screen_portrait;
/* The program has windows: the mouse and the keys are its own. */
bool screen_on(void);
/* It stands still and a menu is open: the menu's window over its picture. */
void screen_menu(bool open);

#endif
