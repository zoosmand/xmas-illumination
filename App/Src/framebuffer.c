/*
 * Static RGB framebuffer.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "framebuffer.h"

static uint8_t framebuffer_Scale(uint8_t value, uint8_t brightness)
{
    return (uint8_t)(((uint16_t)value * brightness + 127U) / 255U);
}

void RgbFramebuffer_Init(RgbFramebuffer_TypeDef *framebuffer, uint16_t pixelCount)
{
    framebuffer->pixelCount = pixelCount > FRAMEBUFFER_MAX_PIXELS
        ? FRAMEBUFFER_MAX_PIXELS : pixelCount;
    RgbFramebuffer_Clear(framebuffer);
}

void RgbFramebuffer_Clear(RgbFramebuffer_TypeDef *framebuffer)
{
    RgbFramebuffer_Fill(framebuffer, (RgbColor_TypeDef){0U, 0U, 0U});
}

bool RgbFramebuffer_SetPixel(RgbFramebuffer_TypeDef *framebuffer, uint16_t index,
                             RgbColor_TypeDef color)
{
    if (index >= framebuffer->pixelCount) {
        return false;
    }

    framebuffer->pixels[index] = color;
    return true;
}

bool RgbFramebuffer_GetPixel(const RgbFramebuffer_TypeDef *framebuffer, uint16_t index,
                             RgbColor_TypeDef *color)
{
    if (index >= framebuffer->pixelCount || color == 0) {
        return false;
    }

    *color = framebuffer->pixels[index];
    return true;
}

void RgbFramebuffer_Fill(RgbFramebuffer_TypeDef *framebuffer, RgbColor_TypeDef color)
{
    for (uint16_t index = 0U; index < framebuffer->pixelCount; ++index) {
        framebuffer->pixels[index] = color;
    }
}

void RgbFramebuffer_ApplyBrightness(RgbFramebuffer_TypeDef *framebuffer, uint8_t brightness)
{
    for (uint16_t index = 0U; index < framebuffer->pixelCount; ++index) {
        framebuffer->pixels[index].red = framebuffer_Scale(framebuffer->pixels[index].red,
                                                            brightness);
        framebuffer->pixels[index].green = framebuffer_Scale(framebuffer->pixels[index].green,
                                                              brightness);
        framebuffer->pixels[index].blue = framebuffer_Scale(framebuffer->pixels[index].blue,
                                                             brightness);
    }
}
