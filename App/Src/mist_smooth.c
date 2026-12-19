/*
 * Sub-pixel, temporally dithered rendering of the Slow Smooth Mist profile.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "mist_smooth.h"

#define MIST_SMOOTH_FRACTION_ONE            256U
#define MIST_SMOOTH_BLACK_BELOW             128U

/**
  * @brief Emit one channel from a target in 1/256 output levels.
  *
  * First-order error feedback, limited to one level per frame. A limited frame
  * saturates the carried error, so the next frames catch up without a jump.
  *
  * @param targetQ8 (uint32_t) Target level times 256.
  * @param error (uint8_t*) Carried fractional error for this channel.
  * @param previous (uint8_t) Level emitted for this channel in the last frame.
  * @retval (uint8_t) Transmitted level.
  */
static uint8_t mistSmooth_Dither(uint32_t targetQ8, uint8_t *error, uint8_t previous)
{
    uint32_t value = targetQ8 + *error;
    uint32_t level = value / MIST_SMOOTH_FRACTION_ONE;

    if (targetQ8 < MIST_SMOOTH_BLACK_BELOW) {
        level = 0U;
        value = 0U;
    }
    if (level > (uint32_t)previous + 1U) {
        level = (uint32_t)previous + 1U;
        *error = (uint8_t)(MIST_SMOOTH_FRACTION_ONE - 1U);
    } else if (previous > 0U && level < (uint32_t)previous - 1U) {
        level = (uint32_t)previous - 1U;
        *error = 0U;
    } else if (targetQ8 >= MIST_SMOOTH_BLACK_BELOW) {
        *error = (uint8_t)(value - level * MIST_SMOOTH_FRACTION_ONE);
    }
    return (uint8_t)level;
}

/**
  * @brief Blend two levels by fraction / 256.
  * @retval (uint32_t) Blended level times 256.
  */
static uint32_t mistSmooth_Blend(uint8_t from, uint8_t to, uint32_t fraction)
{
    return (uint32_t)from * (MIST_SMOOTH_FRACTION_ONE - fraction)
        + (uint32_t)to * fraction;
}

bool MistSmooth_Init(MistSmooth_TypeDef *mist, const RgbColor_TypeDef *profile,
                     uint16_t stepCount, uint16_t stepMs, uint32_t nowMs)
{
    uint16_t index;

    if (mist == 0 || profile == 0 || stepCount < 2U
        || stepCount > MIST_SMOOTH_MAX_STEPS || stepMs == 0U) {
        return false;
    }
    for (index = 0U; index < stepCount; index++) {
        mist->profile[index] = profile[index];
    }
    /* Decorrelate neighbouring pixels so the strip never dithers in step. */
    for (index = 0U; index < FRAMEBUFFER_MAX_PIXELS; index++) {
        mist->error[index][0] = (uint8_t)(index * 97U);
        mist->error[index][1] = (uint8_t)(index * 97U + 85U);
        mist->error[index][2] = (uint8_t)(index * 97U + 170U);
    }
    mist->stepCount = stepCount;
    mist->stepMs = stepMs;
    mist->phaseMs = 0U;
    mist->lastMs = nowMs;
    return true;
}

void MistSmooth_Render(MistSmooth_TypeDef *mist, RgbFramebuffer_TypeDef *framebuffer,
                       uint32_t nowMs)
{
    uint32_t periodMs = (uint32_t)mist->stepCount * mist->stepMs;
    uint32_t periodQ8 = (uint32_t)mist->stepCount * MIST_SMOOTH_FRACTION_ONE;
    uint32_t positionQ8;
    uint32_t sampleQ8;
    uint16_t index;

    mist->phaseMs = (mist->phaseMs + (uint32_t)(nowMs - mist->lastMs) % periodMs)
                    % periodMs;
    mist->lastMs = nowMs;
    positionQ8 = mist->phaseMs * MIST_SMOOTH_FRACTION_ONE / mist->stepMs;

    /* Pixel i shows profile step (position - i); start at pixel zero and
     * move backwards through the profile one whole step per pixel. */
    sampleQ8 = positionQ8;
    for (index = 0U; index < framebuffer->pixelCount; index++) {
        uint32_t step = sampleQ8 / MIST_SMOOTH_FRACTION_ONE;
        uint32_t fraction = sampleQ8 % MIST_SMOOTH_FRACTION_ONE;
        const RgbColor_TypeDef *from = &mist->profile[step];
        const RgbColor_TypeDef *to = &mist->profile[(step + 1U) % mist->stepCount];
        uint8_t *error = mist->error[index];

        framebuffer->pixels[index].red = mistSmooth_Dither(
            mistSmooth_Blend(from->red, to->red, fraction), &error[0],
            framebuffer->pixels[index].red);
        framebuffer->pixels[index].green = mistSmooth_Dither(
            mistSmooth_Blend(from->green, to->green, fraction), &error[1],
            framebuffer->pixels[index].green);
        framebuffer->pixels[index].blue = mistSmooth_Dither(
            mistSmooth_Blend(from->blue, to->blue, fraction), &error[2],
            framebuffer->pixels[index].blue);

        sampleQ8 = (sampleQ8 + periodQ8 - MIST_SMOOTH_FRACTION_ONE) % periodQ8;
    }
}
