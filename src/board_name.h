/* pico-pxa: two boards by their own names (murr's board files have others). SPDX-License-Identifier: MIT */
#include "pico.h"
#if FRANK_TARGET_M2
#undef FRANK_BOARD_NAME
#define FRANK_BOARD_NAME "Murmulator 2.0"
#elif FRANK_TARGET_M1
#undef FRANK_BOARD_NAME
#define FRANK_BOARD_NAME "Murmulator 1.x"
#elif FRANK_TARGET_OP
#undef FRANK_BOARD_NAME
#define FRANK_BOARD_NAME "Olimex PICO-PC"
#endif
