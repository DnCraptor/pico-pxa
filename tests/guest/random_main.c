/* pico-pxa: runs the random cases of gen_random.py. SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void (*const cases[])(void);
extern const uint32_t case_n;
uint32_t buf[96], saved[20];
extern void run_case(void (*f)(void));

int main(void) {
    for (uint32_t n = 0; n < case_n; n++) {
        for (uint32_t i = 0; i < 96; i++) buf[i] = 0x01020304u * (i + 1) ^ n * 0x9e3779b9u;
        run_case(cases[n]);
        uint32_t sum = 0;
        for (uint32_t i = 0; i < 96; i++) sum = (sum << 5 | sum >> 27) ^ buf[i];
        printf("%u:", (unsigned)n);
        for (int i = 0; i < 14; i++) printf(" %08x", (unsigned)saved[i]);
        printf(" f%x sp%d m%08x\n", (unsigned)(saved[14] >> 27), (int)saved[15], (unsigned)sum);
    }
    return 0;
}
