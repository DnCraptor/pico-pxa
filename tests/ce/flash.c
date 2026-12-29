/*
 * pico-pxa: a program with much that never changes: tables, which the loader puts into the board's
 * flash with the code (src/ce/pe.c), and what does change right behind them, in memory.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;

int printf(const char *, ...);
void *malloc(unsigned);
void *memcpy(void *, const void *, unsigned);
int memcmp(const void *, const void *, unsigned);

enum { N = 70000 };
extern const unsigned table[N];
__asm__(".section .rodata\n\t.align 2\n\t.global table\ntable:\n\t.set i, 0\n\t.rept 70000\n\t.long (i * 0x9e3779b1) & 0xffffffff\n\t.set i, i + 1\n\t.endr\n\t.text");
static unsigned changes[20000] = { 1, 2, 3 }, zero[1000];

int WinMainCRTStartup(void) {
    unsigned wrong = 0;
    for (unsigned i = 0; i < N; i++) wrong += table[i] != i * 0x9e3779b1u;
    unsigned *copy = malloc(sizeof table);
    if (!copy) return 2;
    memcpy(copy, table, sizeof table);
    wrong += memcmp(copy, table, sizeof table) != 0;
    wrong += changes[0] != 1 || changes[2] != 3 || changes[3];
    for (unsigned i = 0; i < 1000; i++) { wrong += zero[i]; zero[i] = changes[i * 20] = i; }
    for (unsigned i = 0; i < 1000; i++) wrong += zero[i] != i || changes[i * 20] != i;
    printf(wrong ? "%u WRONG\n" : "all right\n", wrong);
    return wrong != 0;
}
