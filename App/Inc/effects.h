/*
 * Deterministic RGB effect primitives.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_EFFECTS_H
#define XMAS_EFFECTS_H

#include <stdint.h>
#include "framebuffer.h"

void Effects_Fill(RgbFramebuffer_TypeDef *framebuffer, RgbColor_TypeDef color);
void Effects_Rainbow(RgbFramebuffer_TypeDef *framebuffer, uint8_t phase);
void Effects_Breathe(RgbFramebuffer_TypeDef *framebuffer, RgbColor_TypeDef color,
                     uint8_t level);

#endif
