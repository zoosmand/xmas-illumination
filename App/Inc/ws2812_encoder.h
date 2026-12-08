/*
 * Portable WS2812 GRB slot encoder.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_WS2812_ENCODER_H
#define XMAS_WS2812_ENCODER_H

#include <stdint.h>
#include "framebuffer.h"

#define WS2812_ENCODER_BITS_PER_PIXEL 24U

/**
 * @brief Return the number of PWM data slots required by a framebuffer.
 * @param framebuffer Source framebuffer.
 * @return Number of GRB data bits, or zero for a null framebuffer.
 */
uint32_t WS2812Encoder_GetDataSlotCount(const RgbFramebuffer_TypeDef *framebuffer);

/**
 * @brief Encode one framebuffer bit as a PWM compare value.
 *
 * Pixels are serialized in GRB order, most-significant bit first. Slots at or
 * beyond the framebuffer data length encode LOW and may be used for transport
 * termination.
 *
 * @param framebuffer Source framebuffer.
 * @param slot Zero-based serialized bit index.
 * @param zeroCompare Compare value for a logical zero.
 * @param oneCompare Compare value for a logical one.
 * @return Selected compare value, or zero outside the data range.
 */
uint16_t WS2812Encoder_EncodeSlot(const RgbFramebuffer_TypeDef *framebuffer,
                                  uint32_t slot,
                                  uint16_t zeroCompare,
                                  uint16_t oneCompare);

/**
 * @brief Encode a consecutive range without per-slot division.
 * @param framebuffer Source framebuffer.
 * @param firstSlot First zero-based serialized bit index.
 * @param values Destination compare-value array.
 * @param valueCount Number of slots to encode.
 * @param zeroCompare Compare value for a logical zero.
 * @param oneCompare Compare value for a logical one.
 */
void WS2812Encoder_EncodeSlots(const RgbFramebuffer_TypeDef *framebuffer,
                               uint32_t firstSlot,
                               uint16_t *values,
                               uint32_t valueCount,
                               uint16_t zeroCompare,
                               uint16_t oneCompare);

#endif
