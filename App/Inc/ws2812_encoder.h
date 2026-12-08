/*
 * Portable WS2812 GRB slot encoder.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_WS2812_ENCODER_H
#define XMAS_WS2812_ENCODER_H

#include <stdbool.h>
#include <stdint.h>
#include "framebuffer.h"

#define WS2812_ENCODER_BITS_PER_PIXEL 24U

/**
  * @brief Return the number of PWM data slots required by a framebuffer.
  * @param framebuffer (const RgbFramebuffer_TypeDef*) Source framebuffer;
  *        may be NULL.
  * @retval (uint32_t) Number of GRB data bits, or zero for NULL.
  */
uint32_t WS2812Encoder_GetDataSlotCount(const RgbFramebuffer_TypeDef *framebuffer);

/**
  * @brief Encode one framebuffer bit as a PWM compare value.
  *
  * Pixels are serialized in GRB order, most-significant bit first. Slots at or
  * beyond the framebuffer data length encode LOW and may terminate a frame.
  *
  * @param framebuffer (const RgbFramebuffer_TypeDef*) Source framebuffer;
  *        may be NULL.
  * @param slot (uint32_t) Zero-based serialized bit index.
  * @param zeroCompare (uint16_t) Compare value for a logical zero.
  * @param oneCompare (uint16_t) Compare value for a logical one.
  * @retval (uint16_t) Selected compare value, or zero outside the data range.
  */
uint16_t WS2812Encoder_EncodeSlot(const RgbFramebuffer_TypeDef *framebuffer,
                                  uint32_t slot,
                                  uint16_t zeroCompare,
                                  uint16_t oneCompare);

/**
  * @brief Encode a consecutive range without per-slot division.
  * @param framebuffer (const RgbFramebuffer_TypeDef*) Source framebuffer;
  *        may be NULL.
  * @param firstSlot (uint32_t) First zero-based serialized bit index.
  * @param values (uint16_t*) Destination compare-value array; when NULL, the
  *        operation returns without writing output.
  * @param valueCount (uint32_t) Number of slots to encode.
  * @param zeroCompare (uint16_t) Compare value for a logical zero.
  * @param oneCompare (uint16_t) Compare value for a logical one.
  */
void WS2812Encoder_EncodeSlots(const RgbFramebuffer_TypeDef *framebuffer,
                               uint32_t firstSlot,
                               uint16_t *values,
                               uint32_t valueCount,
                               uint16_t zeroCompare,
                               uint16_t oneCompare);

/**
  * @brief Encode one 24-slot DMA half after the directly loaded first bit.
  *
  * Half index pixelIndex contains bits 1..23 of that pixel followed by bit 0
  * of the next pixel. For the last pixel, the final entry is zero duty and
  * terminates the frame at a DMA half boundary.
  *
  * @param framebuffer (const RgbFramebuffer_TypeDef*) Source framebuffer;
  *        must not be NULL.
  * @param pixelIndex (uint16_t) Pixel whose trailing 23 bits start the half.
  * @param values (uint16_t*) Destination for exactly 24 compare values; must
  *        not be NULL.
  * @param zeroCompare (uint16_t) Compare value for a logical zero.
  * @param oneCompare (uint16_t) Compare value for a logical one.
  * @retval (bool) true when the half ends with the frame termination entry.
  */
bool WS2812Encoder_EncodeFrameHalf(const RgbFramebuffer_TypeDef *framebuffer,
                                    uint16_t pixelIndex,
                                    uint16_t *values,
                                    uint16_t zeroCompare,
                                    uint16_t oneCompare);

#endif
