/*
 * pico-pxa: waveOut, as a program for Windows CE uses it: blocks come back in their order and in
 * their time. Every line ends with "ok" if it is right; the exit code is the number of lines that
 * are not. The blocks hold a tune.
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
int waveOutGetPosition(HANDLE, MMTIME *, DWORD);

enum { WAVE_MAPPER = -1, CALLBACK_FUNCTION = 0x30000, CALLBACK_EVENT = 0x50000, WAVE_FORMAT_QUERY = 1, DONE = 1, IN_QUEUE = 16,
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
    line(L"every block once, in order, in its time", done == BLOCKS && !disorder && ms >= BLOCKS * 100 - 1 && ms < BLOCKS * 100 + 30);
    line(L"the position", !waveOutGetPosition(h, &t, sizeof t) && t.type == 4 && t.value[0] == BLOCKS * BYTES);
    start = GetTickCount();
    next_done = blocks;
    for (int i = 0; i < 4; i++) waveOutWrite(h, &blocks[i], sizeof *blocks);
    line(L"a reset gives all back at once", !waveOutReset(h) && done == BLOCKS + 4 && !disorder && GetTickCount() - start < 50);
    for (int i = 0; i < 4; i++) { if (waveOutUnprepareHeader(h, &blocks[i], sizeof *blocks)) disorder++; LocalFree(blocks[i].data); }
    line(L"close", !disorder && !waveOutClose(h) && closed == 1 && waveOutClose(h) == 5);

    WAVEHDR b = { bytes, sizeof bytes };        /* 8 bits, one channel, an event */
    for (unsigned i = 0; i < sizeof bytes; i++) bytes[i] = (char)(i / 8 % 2 ? 160 : 96);
    int ok = !waveOutOpen(&h, 0, &small, (DWORD)event, 0, CALLBACK_EVENT) && !WaitForSingleObject(event, 0);
    start = GetTickCount();
    ok = ok && !waveOutPrepareHeader(h, &b, sizeof b) && !waveOutWrite(h, &b, sizeof b) && !WaitForSingleObject(event, 1000) && b.flags & DONE;
    ms = GetTickCount() - start;
    line(L"8 bits and an event", ok && ms >= 99 && ms < 130 && !waveOutUnprepareHeader(h, &b, sizeof b) && !waveOutClose(h));
    CloseHandle(event);
    CloseHandle(more);
    NKDbgPrintfW(L"%d wrong\r\n", bad);
    return bad;
}
