/*
 * pico-pxa: put before murr's drivers/audio/frank_audio.c (CMakeLists.txt).
 * SPDX-License-Identifier: MIT
 *
 * While the flash is being written no interrupt comes for a second. The DMA that feeds the PWM would
 * then read on behind its buffer, up to the end of the SRAM, and stop there for good. murr's I2S has
 * this solved: each channel's address wraps at its buffer, which is aligned to its size, and it plays
 * the same again. So here, for the PWM.
 */
#include "frank/platform.h"
#include "hardware/dma.h"

enum { PWM_BYTES = FRANK_AUDIO_DMA_FRAMES * 4, PWM_BITS = __builtin_ctz(PWM_BYTES) };

static inline void *pwm_buffers(size_t n) {     /* never freed */
    uintptr_t p = (uintptr_t)frank_sram_malloc(n + PWM_BYTES - 8);
    return p ? (void *)((p + PWM_BYTES - 1) & ~(uintptr_t)(PWM_BYTES - 1)) : NULL;
}
static inline void pwm_chain(dma_channel_config *c, uint to) {
    channel_config_set_chain_to(c, to);
    channel_config_set_ring(c, false, PWM_BITS);
}
#define frank_sram_malloc pwm_buffers
#define channel_config_set_chain_to pwm_chain
