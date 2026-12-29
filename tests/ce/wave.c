/*
 * pico-pxa: waveOut, as a program for Windows CE uses it: blocks come back in their order and in
 * their time. Every line ends with "ok" if it is right; the exit code is the number of lines that
 * are not. What is to be heard: a tune of 4 s, a tone in two halves, the second twice as low and on both
 * sides, and a chord whose lower tone is on the left. tests/wav.py checks a recording of it.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR, WORD;
typedef unsigned int DWORD;
typedef void *HANDLE;

typedef struct { WORD tag, channels; DWORD rate, bytes_per_second; WORD align, bits, extra; } WAVEFORMATEX;
typedef struct { void *data; DWORD length, recorded, user, flags, loops; void *next; DWORD reserved; } WAVEHDR;
typedef struct { DWORD type, value[2]; } MMTIME;
void NKDbgPrintfW(const WCHAR *, ...);
DWORD GetTickCount(void);
HANDLE CreateEventW(void *, int, int, const WCHAR *);
HANDLE CreateSemaphoreW(void *, int, int, const WCHAR *);
int ReleaseSemaphore(HANDLE, int, int *);
DWORD WaitForSingleObject(HANDLE, DWORD);
int CloseHandle(HANDLE);
void *LocalAlloc(DWORD, DWORD), *LocalFree(void *);
int waveOutGetNumDevs(void), waveOutGetErrorText(int, WCHAR *, DWORD);
int waveOutOpen(HANDLE *, DWORD, const WAVEFORMATEX *, DWORD, DWORD, DWORD), waveOutClose(HANDLE), waveOutReset(HANDLE);
int waveOutPrepareHeader(HANDLE, WAVEHDR *, DWORD), waveOutUnprepareHeader(HANDLE, WAVEHDR *, DWORD), waveOutWrite(HANDLE, WAVEHDR *, DWORD);
int waveOutGetPosition(HANDLE, MMTIME *, DWORD), waveOutSetVolume(HANDLE, DWORD), waveOutGetVolume(HANDLE, DWORD *), waveOutPause(HANDLE), waveOutRestart(HANDLE);
void Sleep(DWORD);

enum { WAVE_MAPPER = -1, CALLBACK_FUNCTION = 0x30000, CALLBACK_EVENT = 0x50000, WAVE_FORMAT_QUERY = 1, DONE = 1, BEGIN_LOOP = 4, END_LOOP = 8, IN_QUEUE = 16,
       OPEN = 0x3bb, CLOSE, BLOCK_DONE, RATE = 22050, BLOCKS = 40 };

static int bad;
static void line(const WCHAR *what, int ok) {
    NKDbgPrintfW(L"%s: %s\r\n", what, ok ? L"ok" : L"WRONG");
    bad += !ok;
}

static HANDLE more;                             /* a semaphore: blocks that are free */
static volatile int opened, closed, done, disorder;
static WAVEHDR *volatile next_done;
static WAVEHDR blocks[4];
static void called(HANDLE h, DWORD message, DWORD instance, DWORD a, DWORD b) {
    (void)h; (void)b;
    if (instance != 1234) disorder++;
    if (message == OPEN) opened++;
    if (message == CLOSE) closed++;
    if (message != BLOCK_DONE) return;
    WAVEHDR *block = (WAVEHDR *)a;
    if (block != next_done || !(block->flags & DONE) || block->flags & IN_QUEUE) disorder++;
    next_done = blocks + (block - blocks + 1) % 4;
    done++;
    ReleaseSemaphore(more, 1, 0);
}

/* A tenth of a second, both sides, 16 bits: a triangle wave that dies away */
static const unsigned short tune[] = { 262, 330, 392, 523, 392, 330, 262, 0, 294, 349, 440, 587, 440, 349, 294, 0 };
static void note(short *to, unsigned hz) {
    unsigned at = 0;
    for (int i = 0; i < RATE / 10; i++, at += hz * 65536 / RATE) {
        int v = at & 0x8000 ? 0x7fff - (int)(at & 0x7fff) : (int)(at & 0x7fff);
        v = hz ? (v - 0x4000) * (RATE / 10 - i) / (RATE / 10) : 0;
        *to++ = (short)v;
        *to++ = (short)v;
    }
}

int WinMainCRTStartup(void) {
    WAVEFORMATEX f = { 1, 2, RATE, RATE * 4, 4, 16, 0 }, odd = { 1, 3, RATE, RATE * 6, 6, 16, 0 }, small = { 1, 1, 8000, 8000, 1, 8, 0 };
    enum { BYTES = RATE / 10 * 4 };
    static char bytes[800];
    HANDLE h = 0, event = CreateEventW(0, 0, 0, 0);
    WCHAR text[64];
    MMTIME t = { 4, { 0 } };
    more = CreateSemaphoreW(0, 4, 4, 0);
    line(L"a device, its errors have names", waveOutGetNumDevs() == 1 && !waveOutGetErrorText(32, text, 64) && text[0]);
    line(L"three channels are refused, two are not", waveOutOpen(&h, WAVE_MAPPER, &odd, 0, 0, 0) == 32 && !waveOutOpen(0, WAVE_MAPPER, &f, 0, 0, WAVE_FORMAT_QUERY));
    line(L"open", !waveOutOpen(&h, WAVE_MAPPER, &f, (DWORD)called, 1234, CALLBACK_FUNCTION) && h && opened == 1);
    for (int i = 0; i < 4; i++) {
        blocks[i] = (WAVEHDR){ LocalAlloc(0, BYTES), BYTES };
        disorder += waveOutPrepareHeader(h, &blocks[i], sizeof blocks[i]) != 0;
    }
    next_done = blocks;
    DWORD start = GetTickCount();
    for (int i = 0; i < BLOCKS; i++) {
        WAVEHDR *b = &blocks[i % 4];
        WaitForSingleObject(more, 1000);
        note(b->data, tune[i % 16]);
        if (waveOutWrite(h, b, sizeof *b)) disorder++;
    }
    line(L"in use, so it does not close", waveOutClose(h) == 33 && waveOutUnprepareHeader(h, &blocks[(BLOCKS - 1) % 4], sizeof *blocks) == 33);
    for (int i = 0; i < 4; i++) WaitForSingleObject(more, 1000);
    DWORD ms = GetTickCount() - start;
    NKDbgPrintfW(L"%d blocks in %u ms, %d not in order\r\n", done, ms, disorder);
    line(L"every block once, in order, in its time", done == BLOCKS && !disorder && ms >= BLOCKS * 100 - 30 && ms < BLOCKS * 100 + 100);
    line(L"the position", !waveOutGetPosition(h, &t, sizeof t) && t.type == 4 && t.value[0] == BLOCKS * BYTES);
    waveOutSetVolume(h, 0);                     /* not to be heard */
    start = GetTickCount();
    next_done = blocks;
    for (int i = 0; i < 4; i++) waveOutWrite(h, &blocks[i], sizeof *blocks);
    line(L"a reset gives all back at once", !waveOutReset(h) && done == BLOCKS + 4 && !disorder && GetTickCount() - start < 50);
    for (int i = 0; i < 4; i++) { if (waveOutUnprepareHeader(h, &blocks[i], sizeof *blocks)) disorder++; LocalFree(blocks[i].data); }
    line(L"close", !disorder && !waveOutClose(h) && closed == 1 && waveOutClose(h) == 5);

    /* 8 bits, one channel, an event: 1000 Hz, 0.1 s. Then 500 Hz, 0.05 s, three times */
    static char low[400];
    WAVEHDR b = { bytes, sizeof bytes }, c = { low, sizeof low, 0, 0, BEGIN_LOOP | END_LOOP, 3 };
    for (unsigned i = 0; i < sizeof bytes; i++) bytes[i] = (char)(i / 4 % 2 ? 160 : 96);
    for (unsigned i = 0; i < sizeof low; i++) low[i] = (char)(i / 8 % 2 ? 160 : 96);
    Sleep(100);
    int ok = !waveOutOpen(&h, 0, &small, (DWORD)event, 0, CALLBACK_EVENT) && !WaitForSingleObject(event, 0);
    start = GetTickCount();
    ok = ok && !waveOutPrepareHeader(h, &b, sizeof b) && !waveOutWrite(h, &b, sizeof b) && !waveOutPrepareHeader(h, &c, sizeof c) && !waveOutWrite(h, &c, sizeof c);
    ok = ok && !WaitForSingleObject(event, 1000) && b.flags & DONE && !(c.flags & DONE);
    ms = GetTickCount() - start;
    ok = ok && !WaitForSingleObject(event, 1000) && c.flags & DONE;
    DWORD all = GetTickCount() - start;
    NKDbgPrintfW(L"%u ms, %u ms\r\n", ms, all);
    line(L"8 bits, an event, a loop", ok && ms >= 70 && ms < 130 && all >= 220 && all < 280 && !waveOutUnprepareHeader(h, &b, sizeof b));

    /* The same twice as loud on the left, with another device's on both sides; and a pause */
    HANDLE two = 0;
    WAVEHDR d = { low, sizeof low, 0, 0, BEGIN_LOOP | END_LOOP, 6 };
    DWORD v = 0;
    Sleep(50);
    ok = !waveOutOpen(&two, 0, &small, 0, 0, 0) && two != h && !waveOutPrepareHeader(two, &d, sizeof d) && !waveOutSetVolume(h, 0x00007fff) &&
         !waveOutGetVolume(h, &v) && v == 0x7fff && !waveOutGetVolume(two, &v) && v == 0xffffffff;
    c.loops = 3;
    waveOutPause(h);
    ok = ok && !waveOutWrite(h, &c, sizeof c) && !waveOutWrite(two, &d, sizeof d) && WaitForSingleObject(event, 100) == 258 && !(c.flags & DONE);
    waveOutRestart(h);
    ok = ok && !WaitForSingleObject(event, 1000) && c.flags & DONE && !(d.flags & DONE);
    for (int i = 0; i < 40 && !(d.flags & DONE); i++) Sleep(10);
    line(L"two devices, a volume, a pause", ok && d.flags & DONE && !waveOutClose(two) && !waveOutClose(h));
    CloseHandle(event);
    CloseHandle(more);
    NKDbgPrintfW(L"%d wrong\r\n", bad);
    return bad;
}
