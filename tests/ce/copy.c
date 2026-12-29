/*
 * pico-pxa: are memcpy, memmove and memset right, above all with large blocks, which are written
 * past the board's cache (src/ce/block.c)? The same is done with single bytes, and compared.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;

void NKDbgPrintfW(const WCHAR *, ...);
DWORD GetTickCount(void);
void *memcpy(void *, const void *, unsigned);
void *memmove(void *, const void *, unsigned);
void *memset(void *, int, unsigned);

enum { SIZE = 65536, TURNS = 600 };
static volatile unsigned char is[SIZE], want[SIZE];
static unsigned seed = 1;

/* no division: it would be one more import */
static unsigned below(unsigned n) { seed = seed * 69069 + 1; return (seed >> 16) * n >> 16; }

static unsigned different(unsigned from, unsigned to) {
    unsigned n = 0;
    for (; from < to; from++) n += is[from] != want[from];
    return n;
}

int WinMainCRTStartup(void) {
    unsigned wrong = 0, large = 0;
    DWORD t = GetTickCount();
    for (unsigned i = 0; i < SIZE; i++) is[i] = want[i] = (unsigned char)below(256);
    for (unsigned turn = 0; turn < TURNS; turn++) {
        unsigned n = turn % 4 ? 2000 + below(6000) : below(300), d = below(SIZE - n), s = below(SIZE - n), kind = below(4);
        if (kind == 3 && d >= 16) s = d - below(16);            /* they overlap, or nearly */
        if (turn % 8 == 1 && d >= n) { s = d - n; kind = 0; }   /* they touch */
        if (turn % 8 == 5 && d + 2 * n <= SIZE) { s = d + n; kind = 0; }
        for (unsigned i = 0; i < 16; i++) {                     /* lines in and around the block are in the cache, and new */
            unsigned at = (d + below(n + 16)) % SIZE;
            is[at] = want[at] = (unsigned char)below(256);
        }
        large += n >= 2048;
        if (kind == 2) {
            memset((void *)(is + d), (int)turn, n);
            for (unsigned i = 0; i < n; i++) want[d + i] = (unsigned char)turn;
        } else {
            (kind == 3 ? memmove : memcpy)((void *)(is + d), (const void *)(is + s), n);
            if (d < s) for (unsigned i = 0; i < n; i++) want[d + i] = want[s + i];
            else for (unsigned i = n; i--;) want[d + i] = want[s + i];
        }
        wrong += different(d < 32 ? 0 : d - 32, d + n + 32 > SIZE ? SIZE : d + n + 32);
    }
    wrong += different(0, SIZE);
    wrong += different(0, SIZE);                                /* now out of the PSRAM itself */
    NKDbgPrintfW(L"%u blocks, %u of them large: %u bytes wrong, %u ms\r\n", TURNS, large, wrong, GetTickCount() - t);
    return wrong != 0;
}
