/*
 * pico-pxa: a program that goes wrong in the way its argument says: 1 writes to an address where
 * nothing is, 2 reads NULL in a second thread, 3 fills its stack, 4 calls NULL, 5 calls what is not
 * code, 6 runs an undefined instruction, 7 loads several registers from nowhere,
 * 8 has memcpy, native code, read from nowhere. It must end alone,
 * and what it had written must be on the card: 0 or nothing shows that and is right.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef void FILE;

int printf(const char *, ...);
FILE *fopen(const char *, const char *);
int fclose(FILE *);
int fprintf(FILE *, const char *, ...);
int fscanf(FILE *, const char *, ...);
void *CreateThread(void *, unsigned, unsigned (*)(void *), void *, unsigned, unsigned *);
unsigned WaitForSingleObject(void *, unsigned);
void *memcpy(void *, const void *, unsigned);

static volatile int depth;
static int large[100];
static int __attribute__((noinline)) deep(volatile int *p) { volatile int a[8]; a[depth & 7] = *p; depth++; return depth ? deep(a) + a[1] : 0; }
static unsigned reads(void *p) { return *(volatile unsigned *)p; }

int WinMainCRTStartup(void *instance, void *before, const WCHAR *line) {
    int last = 0, now = line[0] ? line[0] - '0' : 0;
    FILE *f = fopen("\\fault.txt", "r");
    if (f) { fscanf(f, "way %d", &last); fclose(f); }
    printf("the last way: %d, now %d\n", last, now);
    f = fopen("\\fault.txt", "w");
    fprintf(f, "way %d\n", now);
    if (!now) { fclose(f); return 0; }          /* else it stays open: whoever ends the program closes it */
    if (now == 1) *(volatile int *)0x70001234 = 1;
    if (now == 2) WaitForSingleObject(CreateThread(0, 0, reads, 0, 0, 0), ~0u);
    if (now == 3) deep(&depth);
    if (now == 4) ((void (*volatile)(void))0)();
    if (now == 5) ((void (*volatile)(void))0x7ffffff0)();
#ifdef __thumb__
    if (now == 6) __asm__ volatile(".short 0xde00");
    if (now == 7) __asm__ volatile("mov r0, #7\n\tlsl r0, #28\n\tldmia r0!, {r1-r6}" ::: "r0", "r1", "r2", "r3", "r4", "r5", "r6", "cc");
#else
    if (now == 6) __asm__ volatile(".word 0xe7f000f0");
    if (now == 7) __asm__ volatile("mov r0, #0x70000000\n\tldmia r0, {r1-r6}" ::: "r0", "r1", "r2", "r3", "r4", "r5", "r6");
#endif
    if (now == 8) memcpy(large, (const void *)0x70001234, 400);
    printf("it goes on: WRONG\n");
    return 1;
}
