/*
 * pico-pxa: waveOut. The board's sound is still to come: blocks are played in silence, each in its
 * own time, and come back as from a sound card. Programs count on that: a game's clock is often the
 * sound's, and some do not check that there is a card.
 * SPDX-License-Identifier: MIT
 *
 * Each open device has a thread here, as in CE: it calls the program when a block is done.
 */
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;

enum { INFINITE = -1, WHDR_DONE = 1, WHDR_PREPARED = 2, WHDR_INQUEUE = 0x10, WAVE_FORMAT_QUERY = 1,
       CALLBACK_WINDOW = 1, CALLBACK_THREAD, CALLBACK_FUNCTION, CALLBACK_EVENT = 5,       /* flags >> 16 */
       WOM_OPEN = 0x3bb, WOM_CLOSE, WOM_DONE,
       MMSYSERR_BADDEVICEID = 2, MMSYSERR_INVALHANDLE = 5, MMSYSERR_NOMEM = 7, MMSYSERR_NOTSUPPORTED = 8,
       MMSYSERR_INVALPARAM = 11, WAVERR_BADFORMAT = 32, WAVERR_STILLPLAYING, WAVERR_UNPREPARED };

typedef struct { u32 data, length, recorded, user, flags, loops, next, reserved; } WAVEHDR;
typedef struct { uint16_t tag, channels; u32 rate, bytes_per_second; uint16_t align, bits; } WAVEFORMAT;
typedef struct wave {
    struct wave *next;
    u32 bytes_per_second, align, bits, callback, instance, kind;
    u32 first, last;                            /* the blocks' headers, the program's addresses */
    u32 wake;                                   /* an event: something has changed */
    u32 since, done;                            /* since that tick, so many bytes have been played */
    uint64_t total;
    bool paused, closing;
} wave_t;
static wave_t *waves;                           /* their handles are their addresses */
static u32 volume = 0xffffffff;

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
static u32 give_back(const wave_t *w, u32 h) {  /* a block; the next one */
    WAVEHDR *header = G(WAVEHDR, h);
    u32 next = header->next;
    header->flags = (header->flags & ~WHDR_INQUEUE) | WHDR_DONE;
    tell(w, WOM_DONE, h);
    return next;
}
static u32 ms_of(const wave_t *w, u32 bytes) { return (u32)((uint64_t)bytes * 1000 / w->bytes_per_second); }

static u32 player(u32 handle) {
    wave_t *w = (wave_t *)(uintptr_t)handle;
    while (!w->closing) {
        u32 ms = (u32)INFINITE;
        if (w->first && !w->paused) {
            int32_t left = (int32_t)(w->since + ms_of(w, w->done + G(WAVEHDR, w->first)->length) - plat_ticks());
            if (left <= 0) {
                u32 h = w->first, n = G(WAVEHDR, h)->length;
                w->first = G(WAVEHDR, h)->next;
                w->total += n;
                for (w->done += n; w->done >= w->bytes_per_second; w->done -= w->bytes_per_second) w->since += 1000;
                give_back(w, h);
                continue;
            }
            ms = (u32)left;
        }
        ce_WaitForSingleObject(w->wake, ms);
    }
    ce_CloseHandle(w->wake);
    plat_free(w);
    return 0;
}
static void restart(wave_t *w) { w->since = plat_ticks(); w->done = 0; ce_EventModify(w->wake, 3); }

u32 ce_waveOutOpen(u32 to, u32 device, u32 format, u32 callback, u32 instance, u32 flags) {
    const WAVEFORMAT *f = G(const WAVEFORMAT, format);
    if (device && device != ~0u) return MMSYSERR_BADDEVICEID;
    if (f->tag != 1 || f->channels - 1u > 1 || (f->bits != 8 && f->bits != 16) || f->rate < 1000 || f->rate > 192000) return WAVERR_BADFORMAT;
    if (flags & WAVE_FORMAT_QUERY) return 0;
    wave_t *w = to ? plat_alloc(sizeof *w, 8) : NULL;
    if (!w) return to ? MMSYSERR_NOMEM : MMSYSERR_INVALPARAM;
    u32 align = f->channels * f->bits / 8, h = (u32)(uintptr_t)w;
    *w = (wave_t){ .next = waves, .bytes_per_second = f->rate * align, .align = align, .bits = f->bits,
                   .callback = callback, .instance = instance, .kind = flags >> 16 & 7, .wake = ce_CreateEventW(0, 0, 0, 0) };
    u32 thread = w->wake ? ce_CreateThread(0, 0, (u32)(uintptr_t)player, h, 0, 0) : 0;
    if (!thread) { if (w->wake) ce_CloseHandle(w->wake); plat_free(w); return MMSYSERR_NOMEM; }
    ce_CeSetThreadPriority(thread, 249);        /* the driver's in CE */
    ce_CloseHandle(thread);
    waves = w;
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
    WAVEHDR *b = G(WAVEHDR, header);
    if (!w) return MMSYSERR_INVALHANDLE;
    if (!(b->flags & WHDR_PREPARED)) return WAVERR_UNPREPARED;
    if (b->flags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
    b->flags = (b->flags & ~WHDR_DONE) | WHDR_INQUEUE;
    b->next = 0;
    if (w->first) G(WAVEHDR, w->last)->next = header;
    else {
        w->first = header;                      /* after the last one at once, or it was silent for a while */
        if ((int32_t)(plat_ticks() - w->since - ms_of(w, w->done)) > 20) restart(w);
        else ce_EventModify(w->wake, 3);
    }
    w->last = header;
    return 0;
}
u32 ce_waveOutReset(u32 h) {
    wave_t *w = wave_of(h);
    if (!w) return MMSYSERR_INVALHANDLE;
    u32 b = w->first;
    w->first = 0;                               /* the program may already write the next ones */
    while (b && wave_of(h)) b = give_back(w, b);
    if (!wave_of(h)) return 0;                  /* it has closed the device meanwhile */
    w->total = 0;
    w->paused = false;
    restart(w);
    return 0;
}
u32 ce_waveOutPause(u32 h) { wave_t *w = wave_of(h); if (!w) return MMSYSERR_INVALHANDLE; w->paused = true; return 0; }
u32 ce_waveOutRestart(u32 h) {
    wave_t *w = wave_of(h);
    if (!w) return MMSYSERR_INVALHANDLE;
    if (w->paused) { w->paused = false; restart(w); }
    return 0;
}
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
    uint64_t bytes = w->total;
    if (w->first && !w->paused) {               /* and what has been played of the first block */
        uint64_t now = (uint64_t)(plat_ticks() - w->since) * w->bytes_per_second / 1000, length = G(WAVEHDR, w->first)->length;
        now = now > w->done ? now - w->done : 0;
        bytes += (now < length ? now : length) / w->align * w->align;
    }
    if (time[0] == 1) time[1] = (u32)(bytes * 1000 / w->bytes_per_second);     /* TIME_MS, SAMPLES, else BYTES */
    else if (time[0] == 2) time[1] = (u32)(bytes / w->align);
    else { time[0] = 4; time[1] = (u32)bytes; }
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
u32 ce_waveOutGetVolume(u32 h, u32 to) { (void)h; *G(u32, to) = volume; return 0; }
u32 ce_waveOutSetVolume(u32 h, u32 v) { (void)h; volume = v; return 0; }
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
u32 ce_waveOutBreakLoop(u32 h) { return wave_of(h) ? 0 : MMSYSERR_INVALHANDLE; }
u32 ce_waveOutMessage(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutGetPitch(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutSetPitch(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutGetPlaybackRate(void) { return MMSYSERR_NOTSUPPORTED; }
u32 ce_waveOutSetPlaybackRate(void) { return MMSYSERR_NOTSUPPORTED; }

void waves_end(void) { waves = NULL; }          /* the memory goes with the program's */
