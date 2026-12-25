/*
 * Sub-pixel, temporally dithered rendering of the Slow Smooth Mist profile.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_MIST_SMOOTH_H
#define XMAS_MIST_SMOOTH_H

#include <stdbool.h>
#include <stdint.h>
#include "framebuffer.h"

#define MIST_SMOOTH_MAX_STEPS               64U

typedef struct
{
    RgbColor_TypeDef profile[MIST_SMOOTH_MAX_STEPS];
    uint8_t error[FRAMEBUFFER_MAX_PIXELS][3];
    uint16_t stepCount;
    uint16_t stepMs;
    uint8_t gain;
    uint32_t phaseMs;
    uint32_t lastMs;
} MistSmooth_TypeDef;

/**
  * @brief Emit one channel from a target in 1/256 output levels.
  *
  * First-order error feedback, limited to one level per frame. A limited frame
  * saturates the carried error, so the next frames catch up without a jump.
  * Targets below half a level are black, avoiding sparse low-level blinks.
  * Shared by every smooth full-strip renderer.
  *
  * @param targetQ8 (uint32_t) Target level times 256, at most 255 * 256.
  * @param error (uint8_t*) Carried fractional error for this channel.
  * @param previous (uint8_t) Level emitted for this channel in the last frame.
  * @retval (uint8_t) Transmitted level.
  */
uint8_t MistSmooth_Dither(uint32_t targetQ8, uint8_t *error, uint8_t previous);

/**
  * @brief Load a transmitted-level profile that moves one pixel per stepMs.
  * @param mist (MistSmooth_TypeDef*) Static renderer state.
  * @param profile (const RgbColor_TypeDef*) Output levels, one per pixel step.
  * @param stepCount (uint16_t) Profile length, 2..MIST_SMOOTH_MAX_STEPS.
  * @param stepMs (uint16_t) Time for the pattern to move one pixel, nonzero.
  * @param nowMs (uint32_t) Current time; this is phase zero.
  * @retval (bool) false when an argument is invalid.
  */
bool MistSmooth_Init(MistSmooth_TypeDef *mist, const RgbColor_TypeDef *profile,
                     uint16_t stepCount, uint16_t stepMs, uint32_t nowMs);

/**
  * @brief Scale every later target by gain / 255 before dithering.
  * @param mist (MistSmooth_TypeDef*) Initialized renderer state.
  * @param gain (uint8_t) 255, the Init default, leaves the profile unchanged.
  */
void MistSmooth_SetGain(MistSmooth_TypeDef *mist, uint8_t gain);

/**
  * @brief Render the pattern at nowMs with linear sub-pixel interpolation.
  *
  * Pixel i at phase n + f equals the shift-register frame n blended toward
  * frame n + 1 by f. Fractional levels are emitted by per-channel first-order
  * temporal dithering, so every settled output is the floor or ceiling of its
  * target and never exceeds the brighter of the two blended profile entries.
  * Each channel moves at most one level per frame, which also fades in from
  * an initially black framebuffer. Targets below half a level are emitted as
  * black to avoid sparse low-level blinks.
  *
  * @param mist (MistSmooth_TypeDef*) Initialized renderer state.
  * @param framebuffer (RgbFramebuffer_TypeDef*) Previous output, overwritten
  *        in place; it must not be read by an active transfer.
  * @param nowMs (uint32_t) Current time; wraps safely.
  */
void MistSmooth_Render(MistSmooth_TypeDef *mist, RgbFramebuffer_TypeDef *framebuffer,
                       uint32_t nowMs);

#endif
