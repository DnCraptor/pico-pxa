/* pico-pxa: M2 by its own name (murr's board file has another). SPDX-License-Identifier: MIT */
#include "pico.h"
#if defined(PICO_BOARD) && FRANK_BOARD_IS_M2
#undef FRANK_BOARD_NAME
#define FRANK_BOARD_NAME "Murmulator 2.0"
#endif
