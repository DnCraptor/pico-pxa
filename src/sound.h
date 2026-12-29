/*
 * pico-pxa: the sound's way out: the board's DAC, PWM or HDMI.
 * SPDX-License-Identifier: MIT
 */
#ifndef SOUND_H
#define SOUND_H

#include <stdbool.h>
#include <stdint.h>

enum { SOUND_MAX = 16 };                        /* the volume: 0 to that */
/* The output (frank_audio_out_t; AUTO: a DAC if there is one, else PWM) and the volume. Before
 * sound_start() they are only kept. Not while the sound runs. */
void sound_set(uint32_t output, uint32_t volume);
void sound_start(void);                         /* when the clocks are what they will be */
void sound_run(bool on);                        /* what the program plays is heard */

#endif
