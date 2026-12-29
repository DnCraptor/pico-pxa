/*
 * pico-pxa: the sound's way out: the board's DAC, PWM or HDMI.
 * SPDX-License-Identifier: MIT
 *
 * A timer's interrupt on core 0 keeps murr's queue full of what the program plays (src/ce/wave.c):
 * 23 ms, and 6 more in murr's DMA buffers. That is how late the interrupt may be, and how late the
 * sound is. With no output the program's sound goes on in the same time, unheard.
 */
#include "sound.h"

#include "frank/audio.h"
#include "pico/stdlib.h"

#include "ce.h"

enum { EVERY_MS = 4, PART = 64, MOST = 1024 };  /* frames */
static uint32_t output, volume = SOUND_MAX;
static bool started, heard;
static repeating_timer_t timer;
static uint32_t since;                          /* no output: so far it would have played, in us */

static bool feed(repeating_timer_t *t) {
    (void)t;
    static uint32_t part[PART];
    uint32_t n, gain = volume * volume;         /* of 256 */
    if (heard) n = frank_audio_free();
    else {
        n = (uint32_t)((uint64_t)(time_us_32() - since) * CE_WAVE_RATE / 1000000);
        if (n > MOST) { n = MOST; since = time_us_32(); }
        else since += n / PART * PART * 1000 / (CE_WAVE_RATE / 100) * 10;
    }
    for (; n >= PART; n -= PART) {
        ce_wave_mix(part, PART);
        if (!heard) continue;
        for (uint32_t i = 0; i < PART; i++) {
            int32_t l = (int16_t)part[i] * (int32_t)gain >> 8, r = (int32_t)part[i] >> 16;
            part[i] = ((uint32_t)l & 0xffff) | (uint32_t)(r * (int32_t)gain >> 8) << 16;
        }
        frank_audio_write(part, PART);
    }
    return true;
}

void sound_set(uint32_t out, uint32_t v) {
    bool other = out != output;
    output = out;
    volume = v;
    if (started && other) sound_start();
}
void sound_start(void) {
    started = true;                             /* what the settings ask for may not be there: HDMI's with VGA */
    heard = frank_audio_switch(output, CE_WAVE_RATE) >= 0 || frank_audio_switch(FRANK_AUDIO_AUTO, CE_WAVE_RATE) >= 0;
}
void sound_run(bool on) {
    cancel_repeating_timer(&timer);
    since = time_us_32();
    if (on) add_repeating_timer_ms(-EVERY_MS, feed, NULL, &timer);
}
