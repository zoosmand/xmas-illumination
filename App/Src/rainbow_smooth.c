/*
 * Sub-pixel, temporally dithered slow rainbow for a long WS2812 chain.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "rainbow_smooth.h"
#include "mist_smooth.h"

#define RAINBOW_SMOOTH_SEXTANT              65536UL
#define RAINBOW_SMOOTH_MAX_CYCLE_MS         600000UL

bool RainbowSmooth_Init(RainbowSmooth_TypeDef *rainbow, uint16_t periodPixels,
                        uint32_t cycleMs, uint8_t peak, uint32_t nowMs)
{
    if (rainbow == 0 || periodPixels == 0U || periodPixels > FRAMEBUFFER_MAX_PIXELS
        || cycleMs == 0U || cycleMs > RAINBOW_SMOOTH_MAX_CYCLE_MS || peak == 0U) {
        return false;
    }
    /* Same decorrelation as the mist, so neighbours never dither in step. */
    for (uint16_t index = 0U; index < FRAMEBUFFER_MAX_PIXELS; index++) {
        rainbow->error[index][0] = (uint8_t)(index * 97U);
        rainbow->error[index][1] = (uint8_t)(index * 97U + 85U);
        rainbow->error[index][2] = (uint8_t)(index * 97U + 170U);
    }
    rainbow->cycleMs = cycleMs;
    rainbow->phaseMs = 0U;
    rainbow->lastMs = nowMs;
    rainbow->periodPixels = periodPixels;
    rainbow->peak = peak;
    rainbow->gain = 255U;
    return true;
}

void RainbowSmooth_SetGain(RainbowSmooth_TypeDef *rainbow, uint8_t gain)
{
    rainbow->gain = gain;
}

/**
  * @brief Quadratic ramp of a sextant fraction, in 1/256 levels of the peak.
  * @param rainbow (const RainbowSmooth_TypeDef*) Peak and gain source.
  * @param fraction (uint32_t) 0..65,535 through the sextant.
  * @retval (uint32_t) Target level times 256.
  */
static uint32_t rainbowSmooth_Ramp(const RainbowSmooth_TypeDef *rainbow, uint32_t fraction)
{
    uint32_t square = (fraction * fraction) >> 16;  /* 0..65,534 */

    /* At most 255 * 65,534 >> 8 before the gain; fits easily in 32 bits. */
    return ((uint32_t)rainbow->peak * square >> 8) * rainbow->gain / 255U;
}

void RainbowSmooth_Render(RainbowSmooth_TypeDef *rainbow, RgbFramebuffer_TypeDef *framebuffer,
                          uint32_t nowMs)
{
    uint32_t full = (uint32_t)rainbow->peak * 256U * rainbow->gain / 255U;
    uint32_t position;

    rainbow->phaseMs = (rainbow->phaseMs + (uint32_t)(nowMs - rainbow->lastMs) % rainbow->cycleMs)
                       % rainbow->cycleMs;
    rainbow->lastMs = nowMs;
    /* phaseMs < 600,000, so 64-bit only for this one product per frame. */
    position = (uint32_t)((uint64_t)rainbow->phaseMs * RAINBOW_SMOOTH_WHEEL / rainbow->cycleMs);

    for (uint16_t index = 0U; index < framebuffer->pixelCount; index++) {
        /* index * wheel < 256 * 393,216, below 2^27. */
        uint32_t lag = (uint32_t)index * RAINBOW_SMOOTH_WHEEL / rainbow->periodPixels
                       % RAINBOW_SMOOTH_WHEEL;
        uint32_t hue = (position + RAINBOW_SMOOTH_WHEEL - lag) % RAINBOW_SMOOTH_WHEEL;
        uint32_t sextant = hue / RAINBOW_SMOOTH_SEXTANT;
        uint32_t fraction = hue % RAINBOW_SMOOTH_SEXTANT;
        uint32_t rising = rainbowSmooth_Ramp(rainbow, fraction);
        uint32_t falling = rainbowSmooth_Ramp(rainbow, RAINBOW_SMOOTH_SEXTANT - 1U - fraction);
        uint32_t target[3] = {0U, 0U, 0U};
        uint8_t *channel = &framebuffer->pixels[index].red;

        /* Red, yellow, green, cyan, blue, magenta. */
        switch (sextant) {
        case 0U: target[0] = full; target[1] = rising; break;
        case 1U: target[1] = full; target[0] = falling; break;
        case 2U: target[1] = full; target[2] = rising; break;
        case 3U: target[2] = full; target[1] = falling; break;
        case 4U: target[2] = full; target[0] = rising; break;
        default: target[0] = full; target[2] = falling; break;
        }
        for (unsigned c = 0U; c < 3U; ++c) {
            channel[c] = MistSmooth_Dither(target[c], &rainbow->error[index][c], channel[c]);
        }
    }
}
