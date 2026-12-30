/*
 * pico-pxa: waveOut. Each open device has a queue of blocks; ce_wave_mix(), an interrupt of the
 * platform's, plays them all into one stream, and a thread per device, as in CE, gives the blocks
 * back and calls the program.
 * SPDX-License-Identifier: MIT
 *
 * A block is back when its last sample is in the output's queue, some 30 ms before it is heard: a
 * program with only two blocks has that long to write the next one. Without an output the time passes
 * the same way. Many games' clock is the sound's, and some do not check that there is a card.
 */
#include <arm_acle.h>
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;

enum { INFINITE = -1, WHDR_DONE = 1, WHDR_PREPARED = 2, WHDR_LOOP = 4 | 8 /* begin, end: of one block only */, WHDR_INQUEUE = 0x10, WAVE_FORMAT_QUERY = 1,
       CALLBACK_WINDOW = 1, CALLBACK_THREAD, CALLBACK_FUNCTION, CALLBACK_EVENT = 5,       /* flags >> 16 */
       WOM_OPEN = 0x3bb, WOM_CLOSE, WOM_DONE,
       MMSYSERR_BADDEVICEID = 2, MMSYSERR_INVALHANDLE = 5, MMSYSERR_NOMEM = 7, MMSYSERR_NOTSUPPORTED = 8,
       MMSYSERR_INVALPARAM = 11, WAVERR_BADFORMAT = 32, WAVERR_STILLPLAYING, WAVERR_UNPREPARED };

typedef struct { u32 data, length, recorded, user, flags, loops, next, reserved; } WAVEHDR;
typedef struct { uint16_t tag, channels; u32 rate, bytes_per_second; uint16_t align, bits; } WAVEFORMAT;
/* Not the program's list of headers: what an interrupt follows has to be ours. */
typedef struct block { struct block *next; u32 header, frames, loops; const uint8_t *data; bool played; } block_t;
typedef struct wave {
    struct wave *next;
    u32 rate, align, bits, callback, instance, kind, volume;
    block_t *first, *last;                      /* written and not yet given back */
    u32 wake;                                   /* an event: a block has been played, or the end */
    bool closing;
    /* ce_wave_mix()'s; others lock() */
    block_t *playing;                           /* NULL: all have been */
    u32 at, phase, step;                        /* the next frame in it; 16.16: from `before` to `now`, a frame of the output */
    int32_t before[2], now[2], gain[2];         /* gain: 0x8000 is 1 */
    uint64_t frames;                            /* played since the start or the last reset */
    bool paused, news;
} wave_t;
static wave_t *waves;                           /* their handles are their addresses */
static u32 volume = 0xffffffff;
volatile bool ce_wave_waits;

/* ---- the interrupt ---- */

static void next_block(wave_t *w) {
    block_t *b = w->playing;
    do { b->played = true; b = b->next; } while (b && !b->frames);
    w->playing = b;
    w->at = 0;
    w->news = ce_wave_waits = true;
}
static inline void take(wave_t *w) {
    block_t *b = w->playing;
    int32_t l = 0, r = 0;
    if (b) {
        const uint8_t *p = b->data + w->at * w->align;
        if (w->bits == 8) { l = (p[0] - 128) * 256; r = w->align == 2 ? (p[1] - 128) * 256 : l; }
        else { const int16_t *q = (const int16_t *)p; l = q[0]; r = w->align == 4 ? q[1] : l; }
        w->frames++;
        if (++w->at == b->frames) { if (b->loops > 1) { b->loops--; w->at = 0; } else next_block(w); }
    }
    w->before[0] = w->now[0]; w->before[1] = w->now[1];
    w->now[0] = l; w->now[1] = r;
}
static void mix(wave_t *w, u32 *to, u32 n) {
    u32 phase = w->phase;
    for (; n; n--, to++, phase += w->step) {
        for (; phase >= 0x10000; phase -= 0x10000) take(w);
        int32_t part = (int32_t)(phase >> 1);
        int32_t l = w->before[0] + ((w->now[0] - w->before[0]) * part >> 15), r = w->before[1] + ((w->now[1] - w->before[1]) * part >> 15);
        l = l * w->gain[0] >> 15;
        r = r * w->gain[1] >> 15;
        *to = (u32)__qadd16((int16x2_t)*to, (int16x2_t)(((u32)l & 0xffff) | (u32)r << 16));
    }
    w->phase = phase;
}
void ce_wave_mix(u32 *frames, u32 n) {
    for (u32 i = 0; i < n; i++) frames[i] = 0;
    for (wave_t *w = waves; w; w = w->next)
        if (!w->paused && (w->playing || w->now[0] | w->now[1] | w->before[0] | w->before[1])) mix(w, frames, n);
}
void waves_wake(void) {
    for (wave_t *w = waves; w; w = w->next) if (w->news) { w->news = false; ce_EventModify(w->wake, 3); }
}

/* ---- the program's side ---- */

static wave_t *wave_of(u32 h) {
    wave_t *w = waves;
    while (w && (u32)(uintptr_t)w != h) w = w->next;
    return w;
}
static void tell(const wave_t *w, u32 message, u32 header) {
    u32 h = (u32)(uintptr_t)w;
    if (w->kind == CALLBACK_FUNCTION) xlat_call(h, message, w->instance, header, w->callback);
    if (w->kind == CALLBACK_WINDOW) ce_PostMessageW(w->callback, message, h, header);
    if (w->kind == CALLBACK_THREAD) ce_PostThreadMessageW(w->callback, message, h, header);
    if (w->kind == CALLBACK_EVENT) ce_EventModify(w->callback, 3);
}
static void give_back(const wave_t *w, u32 h) {
    WAVEHDR *header = G(WAVEHDR, h);
    header->flags = (header->flags & ~WHDR_INQUEUE) | WHDR_DONE;
    tell(w, WOM_DONE, h);
}
static void set_gain(wave_t *w) {               /* left in the low half; the device's and its own */
    w->gain[0] = (int32_t)((uint64_t)((volume & 0xffff) + 1) * ((w->volume & 0xffff) + 1) >> 17);
    w->gain[1] = (int32_t)((uint64_t)((volume >> 16) + 1) * ((w->volume >> 16) + 1) >> 17);
}

static u32 player(u32 handle) {
    wave_t *w = (wave_t *)(uintptr_t)handle;
    while (!w->closing) {
        block_t *b = w->first;
        if (b && b->played) {
            u32 h = b->header;
            w->first = b->next;
            plat_free(b);
            give_back(w, h);
        } else ce_WaitForSingleObject(w->wake, (u32)INFINITE);
    }
    ce_CloseHandle(w->wake);
    plat_free(w);
    return 0;
}

u32 ce_waveOutOpen(u32 to, u32 device, u32 format, u32 callback, u32 instance, u32 flags) {
    const WAVEFORMAT *f = G(const WAVEFORMAT, format);
    if (device && device != ~0u) return MMSYSERR_BADDEVICEID;
    if (f->tag != 1 || f->channels - 1u > 1 || (f->bits != 8 && f->bits != 16) || f->rate < 1000 || f->rate > 192000) return WAVERR_BADFORMAT;
    if (flags & WAVE_FORMAT_QUERY) return 0;
    wave_t *w = to ? plat_alloc(sizeof *w, 8) : NULL;
    if (!w) return to ? MMSYSERR_NOMEM : MMSYSERR_INVALPARAM;
    u32 align = f->channels * f->bits / 8, h = (u32)(uintptr_t)w;
    *w = (wave_t){ .rate = f->rate, .align = align, .bits = f->bits, .step = (u32)(((uint64_t)f->rate << 16) / CE_WAVE_RATE), .phase = 0x10000,
                   .volume = ~0u, .callback = callback, .instance = instance, .kind = flags >> 16 & 7, .wake = ce_CreateEventW(0, 0, 0, 0) };
    set_gain(w);
    u32 thread = w->wake ? ce_CreateThread(0, 0, (u32)(uintptr_t)player, h, 0, 0) : 0;
    if (!thread) { if (w->wake) ce_CloseHandle(w->wake); plat_free(w); return MMSYSERR_NOMEM; }
    ce_CeSetThreadPriority(thread, 249);        /* the driver's in CE */
    ce_CloseHandle(thread);
    w->next = waves;
    waves = w;                                  /* the interrupt sees it whole */
    *G(u32, to) = h;
    tell(w, WOM_OPEN, 0);
    return 0;
}
u32 ce_waveOutPrepareHeader(u32 h, u32 header, u32 size) { (void)size; if (!wave_of(h)) return MMSYSERR_INVALHANDLE; G(WAVEHDR, header)->flags |= WHDR_PREPARED; return 0; }
u32 ce_waveOutUnprepareHeader(u32 h, u32 header, u32 size) {
    (void)size;
    if (!wave_of(h)) return MMSYSERR_INVALHANDLE;
    if (G(WAVEHDR, header)->flags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
    G(WAVEHDR, header)->flags &= ~WHDR_PREPARED;
    return 0;
}
u32 ce_waveOutWrite(u32 h, u32 header, u32 size) {
    (void)size;
    wave_t *w = wave_of(h);
    WAVEHDR *p = G(WAVEHDR, header);
    if (!w) return MMSYSERR_INVALHANDLE;
    if (!(p->flags & WHDR_PREPARED)) return WAVERR_UNPREPARED;
    if (p->flags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
    const uint8_t *data = G(const uint8_t, p->data);
    if (p->length) { (void)*(const volatile uint8_t *)data; (void)*(const volatile uint8_t *)(data + p->length - 1); }  /* a wrong address: here, not in the interrupt */
    block_t *b = plat_alloc(sizeof *b, 8);
    if (!b) return MMSYSERR_NOMEM;
    *b = (block_t){ .header = header, .frames = p->length / w->align, .data = data, .loops = (p->flags & WHDR_LOOP) == WHDR_LOOP ? p->loops : 1 };
    p->flags = (p->flags & ~WHDR_DONE) | WHDR_INQUEUE;
    u32 irq = lock();
    if (w->first) w->last->next = b; else w->first = b;
    w->last = b;
    if (!w->playing) {                          /* after the last one at once, or it was silent for a while */
        w->playing = b;
        w->at = 0;
        if (!b->frames) next_block(w);
    }
    unlock(irq);
    return 0;
}
u32 ce_waveOutReset(u32 h) {
    wave_t *w = wave_of(h);
    if (!w) return MMSYSERR_INVALHANDLE;
    u32 irq = lock();
    block_t *b = w->first;
    w->first = w->playing = NULL;               /* the program may already write the next ones */
    w->at = 0;
    w->frames = 0;
    w->paused = false;
    unlock(irq);
    while (b) {
        block_t *next = b->next;
        u32 header = b->header;
        plat_free(b);
        if (wave_of(h)) give_back(w, header);   /* or it has closed the device meanwhile */
        b = next;
    }
    return 0;
}
u32 ce_waveOutPause(u32 h) { wave_t *w = wave_of(h); if (!w) return MMSYSERR_INVALHANDLE; w->paused = true; return 0; }
u32 ce_waveOutRestart(u32 h) { wave_t *w = wave_of(h); if (!w) return MMSYSERR_INVALHANDLE; w->paused = false; return 0; }
u32 ce_waveOutClose(u32 h) {
    wave_t *w = wave_of(h);
    if (!w) return MMSYSERR_INVALHANDLE;
    if (w->first) return WAVERR_STILLPLAYING;
    for (wave_t **p = &waves; *p; p = &(*p)->next) if (*p == w) { *p = w->next; break; }
    tell(w, WOM_CLOSE, 0);
    w->closing = true;                          /* the thread frees it */
    ce_EventModify(w->wake, 3);
    return 0;
}
u32 ce_waveOutGetPosition(u32 h, u32 to, u32 size) {
    wave_t *w = wave_of(h);
    u32 *time = G(u32, to);                     /* MMTIME: what is wanted, the value */
    (void)size;
    if (!w) return MMSYSERR_INVALHANDLE;
    u32 irq = lock();
    uint64_t frames = w->frames;
    unlock(irq);
    if (time[0] == 1) time[1] = (u32)(frames * 1000 / w->rate);         /* TIME_MS, SAMPLES, else BYTES */
    else if (time[0] == 2) time[1] = (u32)frames;
    else { time[0] = 4; time[1] = (u32)(frames * w->align); }
    return 0;
}
u32 ce_waveOutGetNumDevs(void) { return 1; }
u32 ce_waveOutGetDevCaps(u32 device, u32 to, u32 size) {
    struct { uint16_t maker, product; u32 version; WCHAR name[32]; u32 formats; uint16_t channels, reserved; u32 can; } caps =
        { .version = 0x100, .name = u"pico-pxa", .formats = 0xfff, .channels = 2, .can = 0x0c };  /* the volume, left and right */
    if (device && device != ~0u) return MMSYSERR_BADDEVICEID;
    memcpy(G(void, to), &caps, size < sizeof caps ? size : sizeof caps);
    return 0;
}
u32 ce_waveOutGetVolume(u32 h, u32 to) { const wave_t *w = wave_of(h); *G(u32, to) = w ? w->volume : volume; return 0; }
u32 ce_waveOutSetVolume(u32 h, u32 v) {         /* a stream's, or by its number the device's */
    wave_t *one = wave_of(h);
    if (one) one->volume = v; else volume = v;
    for (wave_t *w = waves; w; w = w->next) set_gain(w);
    return 0;
}
u32 ce_waveOutGetID(u32 h, u32 to) { if (!wave_of(h)) return MMSYSERR_INVALHANDLE; *G(u32, to) = 0; return 0; }
u32 ce_waveOutGetErrorText(u32 error, u32 to, u32 cap) {
    static const struct { u32 error; const WCHAR *text; } known[] = {
        { 0, u"No error" }, { MMSYSERR_BADDEVICEID, u"No such sound device" }, { MMSYSERR_INVALHANDLE, u"Not a sound device's handle" },
        { MMSYSERR_NOMEM, u"Not enough memory" }, { WAVERR_BADFORMAT, u"The sound's format is not known" },
        { WAVERR_STILLPLAYING, u"The sound is still being played" }, { WAVERR_UNPREPARED, u"The block is not prepared" },
    };
    const WCHAR *text = u"Unknown sound error";
    WCHAR *s = G(WCHAR, to);
    for (u32 i = 0; i < sizeof known / sizeof *known; i++) if (known[i].error == error) text = known[i].text;
    while (cap > 1 && *text) { *s++ = *text++; cap--; }
    if (cap) *s = 0;
    return 0;
}
u32 ce_waveOutBreakLoop(u32 h) {
    wave_t *w = wave_of(h);
    if (!w) return MMSYSERR_INVALHANDLE;
    u32 irq = lock();
    if (w->playing) w->playing->loops = 1;
    unlock(irq);
    return 0;
}
u32 ce_waveOutMessage(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutGetPitch(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutSetPitch(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutGetPlaybackRate(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutSetPlaybackRate(void) { return MMSYSERR_NOTSUPPORTED; }

/* There is no microphone. FMOD closes and unprepares what it has never opened */
u32 ce_waveInGetNumDevs(void) { return 0; }
u32 ce_waveInOpen(void) { return MMSYSERR_BADDEVICEID; }
u32 ce_waveInClose(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInPrepareHeader(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInUnprepareHeader(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInAddBuffer(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInStart(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInStop(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInReset(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInGetPosition(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInGetID(void) { return MMSYSERR_INVALHANDLE; }
u32 ce_waveInMessage(void) { return MMSYSERR_NOTSUPPORTED; }

void waves_end(void) { waves = NULL; ce_wave_waits = false; volume = ~0u; }     /* the memory goes with the program's */
