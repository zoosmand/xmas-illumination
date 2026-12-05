/*
 * Deterministic RGB effect primitives.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "effects.h"

static uint8_t effects_Scale(uint8_t value, uint8_t level)
{
    return (uint8_t)(((uint16_t)value * level + 127U) / 255U);
}

static RgbColor_TypeDef effects_ColorWheel(uint8_t position)
{
    position = (uint8_t)(255U - position);
    if (position < 85U) {
        return (RgbColor_TypeDef){(uint8_t)(255U - position * 3U), 0U,
                                  (uint8_t)(position * 3U)};
    }
    if (position < 170U) {
        position = (uint8_t)(position - 85U);
        return (RgbColor_TypeDef){0U, (uint8_t)(position * 3U),
                                  (uint8_t)(255U - position * 3U)};
    }
    position = (uint8_t)(position - 170U);
    return (RgbColor_TypeDef){(uint8_t)(position * 3U),
                              (uint8_t)(255U - position * 3U), 0U};
}

void Effects_Fill(RgbFramebuffer_TypeDef *framebuffer, RgbColor_TypeDef color)
{
    RgbFramebuffer_Fill(framebuffer, color);
}

void Effects_Rainbow(RgbFramebuffer_TypeDef *framebuffer, uint8_t phase)
{
    for (uint16_t index = 0U; index < framebuffer->pixelCount; ++index) {
        uint8_t offset = (uint8_t)(((uint32_t)index * 256U) / framebuffer->pixelCount);
        framebuffer->pixels[index] = effects_ColorWheel((uint8_t)(offset + phase));
    }
}

void Effects_Breathe(RgbFramebuffer_TypeDef *framebuffer, RgbColor_TypeDef color,
                     uint8_t level)
{
    RgbColor_TypeDef scaled = {
        effects_Scale(color.red, level), effects_Scale(color.green, level),
        effects_Scale(color.blue, level)
    };
    RgbFramebuffer_Fill(framebuffer, scaled);
}
