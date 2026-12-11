/*
 * Static RGB framebuffer.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_FRAMEBUFFER_H
#define XMAS_FRAMEBUFFER_H

#include <stdbool.h>
#include <stdint.h>

#ifndef FRAMEBUFFER_MAX_PIXELS
#define FRAMEBUFFER_MAX_PIXELS 32U
#endif

typedef struct
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} RgbColor_TypeDef;

typedef struct
{
    RgbColor_TypeDef pixels[FRAMEBUFFER_MAX_PIXELS];
    uint16_t pixelCount;
} RgbFramebuffer_TypeDef;

void RgbFramebuffer_Init(RgbFramebuffer_TypeDef *framebuffer, uint16_t pixelCount);
void RgbFramebuffer_Clear(RgbFramebuffer_TypeDef *framebuffer);
bool RgbFramebuffer_SetPixel(RgbFramebuffer_TypeDef *framebuffer, uint16_t index,
                             RgbColor_TypeDef color);
bool RgbFramebuffer_GetPixel(const RgbFramebuffer_TypeDef *framebuffer, uint16_t index,
                             RgbColor_TypeDef *color);
void RgbFramebuffer_Fill(RgbFramebuffer_TypeDef *framebuffer, RgbColor_TypeDef color);
void RgbFramebuffer_ApplyBrightness(RgbFramebuffer_TypeDef *framebuffer, uint8_t brightness);

#endif
