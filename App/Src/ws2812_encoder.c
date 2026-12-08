/*
 * Portable WS2812 GRB slot encoder.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ws2812_encoder.h"

/**
  * @brief Append selected bits of one byte as compare values.
  * @param value (uint8_t) Source byte.
  * @param firstMask (uint8_t) Most-significant mask to emit first.
  * @param values (uint16_t*) Destination array; must not be NULL.
  * @param valueIndex (uint32_t) First destination index.
  * @param zeroCompare (uint16_t) Compare value for a logical zero.
  * @param oneCompare (uint16_t) Compare value for a logical one.
  * @retval (uint32_t) Destination index after the appended bits.
  */
static uint32_t ws2812Encoder_EncodeByte(uint8_t value,
                                         uint8_t firstMask,
                                         uint16_t *values,
                                         uint32_t valueIndex,
                                         uint16_t zeroCompare,
                                         uint16_t oneCompare)
{
    uint8_t mask;

    for (mask = firstMask; mask != 0U; mask >>= 1U) {
        values[valueIndex++] = (value & mask) != 0U
            ? oneCompare : zeroCompare;
    }

    return valueIndex;
}

uint32_t WS2812Encoder_GetDataSlotCount(const RgbFramebuffer_TypeDef *framebuffer)
{
    return framebuffer == 0
        ? 0U : (uint32_t)framebuffer->pixelCount * WS2812_ENCODER_BITS_PER_PIXEL;
}

uint16_t WS2812Encoder_EncodeSlot(const RgbFramebuffer_TypeDef *framebuffer,
                                  uint32_t slot,
                                  uint16_t zeroCompare,
                                  uint16_t oneCompare)
{
    uint16_t value;

    WS2812Encoder_EncodeSlots(framebuffer, slot, &value, 1U,
                              zeroCompare, oneCompare);
    return value;
}

void WS2812Encoder_EncodeSlots(const RgbFramebuffer_TypeDef *framebuffer,
                               uint32_t firstSlot,
                               uint16_t *values,
                               uint32_t valueCount,
                               uint16_t zeroCompare,
                               uint16_t oneCompare)
{
    uint32_t dataSlotCount = WS2812Encoder_GetDataSlotCount(framebuffer);
    uint32_t pixelIndex = firstSlot / WS2812_ENCODER_BITS_PER_PIXEL;
    uint32_t pixelBit = firstSlot % WS2812_ENCODER_BITS_PER_PIXEL;
    uint32_t index;

    if (values == 0) {
        return;
    }

    for (index = 0U; index < valueCount; index++) {
        uint32_t slot = firstSlot + index;
        uint8_t channelValue;
        uint8_t mask;

        if (framebuffer == 0 || slot >= dataSlotCount) {
            values[index] = 0U;
        } else {
            if (pixelBit < 8U) {
                channelValue = framebuffer->pixels[pixelIndex].green;
            } else if (pixelBit < 16U) {
                channelValue = framebuffer->pixels[pixelIndex].red;
            } else {
                channelValue = framebuffer->pixels[pixelIndex].blue;
            }

            mask = (uint8_t)(0x80U >> (pixelBit & 7U));
            values[index] = (channelValue & mask) != 0U
                ? oneCompare : zeroCompare;
        }

        pixelBit++;
        if (pixelBit == WS2812_ENCODER_BITS_PER_PIXEL) {
            pixelBit = 0U;
            pixelIndex++;
        }
    }
}

bool WS2812Encoder_EncodeFrameHalf(const RgbFramebuffer_TypeDef *framebuffer,
                                    uint16_t pixelIndex,
                                    uint16_t *values,
                                    uint16_t zeroCompare,
                                    uint16_t oneCompare)
{
    uint32_t valueIndex = 0U;
    uint32_t index;

    if (framebuffer == 0 || values == 0 || pixelIndex >= framebuffer->pixelCount) {
        if (values != 0) {
            for (index = 0U; index < WS2812_ENCODER_BITS_PER_PIXEL; index++) {
                values[index] = 0U;
            }
        }
        return false;
    }

    valueIndex = ws2812Encoder_EncodeByte(
        framebuffer->pixels[pixelIndex].green, 0x40U, values, valueIndex,
        zeroCompare, oneCompare);
    valueIndex = ws2812Encoder_EncodeByte(
        framebuffer->pixels[pixelIndex].red, 0x80U, values, valueIndex,
        zeroCompare, oneCompare);
    valueIndex = ws2812Encoder_EncodeByte(
        framebuffer->pixels[pixelIndex].blue, 0x80U, values, valueIndex,
        zeroCompare, oneCompare);

    if ((uint16_t)(pixelIndex + 1U) < framebuffer->pixelCount) {
        values[valueIndex] = (framebuffer->pixels[pixelIndex + 1U].green & 0x80U) != 0U
            ? oneCompare : zeroCompare;
        return false;
    }

    values[valueIndex] = 0U;
    return true;
}
