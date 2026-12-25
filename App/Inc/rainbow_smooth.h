/*
 * Sub-pixel, temporally dithered slow rainbow for a long WS2812 chain.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_RAINBOW_SMOOTH_H
#define XMAS_RAINBOW_SMOOTH_H

#include <stdbool.h>
#include <stdint.h>
#include "framebuffer.h"

/** @brief Hue wheel resolution: six sextants of 65,536 units each. */
#define RAINBOW_SMOOTH_WHEEL                (6UL * 65536UL)

typedef struct
{
    uint8_t error[FRAMEBUFFER_MAX_PIXELS][3];
    uint32_t cycleMs;
    uint32_t phaseMs;
    uint32_t lastMs;
    uint16_t periodPixels;
    uint8_t peak;
    uint8_t gain;
} RainbowSmooth_TypeDef;

/**
  * @brief Configure one colour wheel per periodPixels, moving one period per cycleMs.
  *
  * Hues follow six sextants: one channel at peak, the next ramping
  * quadratically, so the half-way hue is a quarter of peak, as in
  * scenarios/rainbow-flow.asm. At most two channels are lit; their sum is
  * between peak and twice peak.
  *
  * @param rainbow (RainbowSmooth_TypeDef*) Static renderer state.
  * @param periodPixels (uint16_t) Pixels per full wheel, 1..FRAMEBUFFER_MAX_PIXELS.
  * @param cycleMs (uint32_t) Time for each pixel to pass the whole wheel, 1..600,000.
  * @param peak (uint8_t) Transmitted level of the leading channel, nonzero.
  * @param nowMs (uint32_t) Current time; this is phase zero.
  * @retval (bool) false when an argument is invalid.
  */
bool RainbowSmooth_Init(RainbowSmooth_TypeDef *rainbow, uint16_t periodPixels,
                        uint32_t cycleMs, uint8_t peak, uint32_t nowMs);

/**
  * @brief Scale every later target by gain / 255 before dithering.
  * @param rainbow (RainbowSmooth_TypeDef*) Initialized renderer state.
  * @param gain (uint8_t) 255, the Init default, leaves the wheel unchanged.
  */
void RainbowSmooth_SetGain(RainbowSmooth_TypeDef *rainbow, uint8_t gain);

/**
  * @brief Render the wheel at nowMs; pixel i lags pixel 0 by i / periodPixels wheels.
  *
  * Uses MistSmooth_Dither, so each channel moves at most one level per frame
  * and fades in from a black framebuffer.
  *
  * @param rainbow (RainbowSmooth_TypeDef*) Initialized renderer state.
  * @param framebuffer (RgbFramebuffer_TypeDef*) Previous output, overwritten
  *        in place; it must not be read by an active transfer.
  * @param nowMs (uint32_t) Current time; wraps safely.
  */
void RainbowSmooth_Render(RainbowSmooth_TypeDef *rainbow, RgbFramebuffer_TypeDef *framebuffer,
                          uint32_t nowMs);

#endif
