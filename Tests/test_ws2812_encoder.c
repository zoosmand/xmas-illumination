/*
 * Host tests for portable WS2812 slot encoding.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdint.h>
#include "framebuffer.h"
#include "ws2812_encoder.h"

#define ZERO_COMPARE 29U
#define ONE_COMPARE  58U

static void testFrameHalfPlanning(uint16_t pixelCount)
{
    RgbFramebuffer_TypeDef framebuffer;
    uint16_t values[WS2812_ENCODER_BITS_PER_PIXEL];
    uint16_t pixelIndex;
    uint32_t valueIndex;

    RgbFramebuffer_Init(&framebuffer, pixelCount);
    for (pixelIndex = 0U; pixelIndex < pixelCount; pixelIndex++) {
        framebuffer.pixels[pixelIndex] = (RgbColor_TypeDef){
            (uint8_t)(0x81U + pixelIndex),
            (uint8_t)(0x42U + pixelIndex),
            (uint8_t)(0x24U + pixelIndex)
        };
    }

    for (pixelIndex = 0U; pixelIndex <= pixelCount; pixelIndex++) {
        bool terminates = WS2812Encoder_EncodeFrameHalf(
            &framebuffer, pixelIndex, values, ZERO_COMPARE, ONE_COMPARE);

        if (pixelIndex < pixelCount) {
            for (valueIndex = 0U;
                 valueIndex < WS2812_ENCODER_BITS_PER_PIXEL;
                 valueIndex++) {
                assert(values[valueIndex] == WS2812Encoder_EncodeSlot(
                    &framebuffer,
                    (uint32_t)pixelIndex * WS2812_ENCODER_BITS_PER_PIXEL
                        + 1U + valueIndex,
                    ZERO_COMPARE, ONE_COMPARE));
            }
            assert(terminates == (pixelIndex == (uint16_t)(pixelCount - 1U)));
        } else {
            for (valueIndex = 0U;
                 valueIndex < WS2812_ENCODER_BITS_PER_PIXEL;
                 valueIndex++) {
                assert(values[valueIndex] == 0U);
            }
            assert(!terminates);
        }
    }
}

int main(void)
{
    RgbFramebuffer_TypeDef framebuffer;
    uint16_t values[26];
    uint32_t index;

    RgbFramebuffer_Init(&framebuffer, 2U);
    framebuffer.pixels[0] = (RgbColor_TypeDef){0x80U, 0x40U, 0x20U};
    framebuffer.pixels[1] = (RgbColor_TypeDef){0x01U, 0x02U, 0x04U};

    assert(WS2812Encoder_GetDataSlotCount(0) == 0U);
    assert(WS2812Encoder_GetDataSlotCount(&framebuffer) == 48U);

    assert(WS2812Encoder_EncodeSlot(&framebuffer, 0U, ZERO_COMPARE, ONE_COMPARE)
           == ZERO_COMPARE);
    assert(WS2812Encoder_EncodeSlot(&framebuffer, 1U, ZERO_COMPARE, ONE_COMPARE)
           == ONE_COMPARE);
    assert(WS2812Encoder_EncodeSlot(&framebuffer, 8U, ZERO_COMPARE, ONE_COMPARE)
           == ONE_COMPARE);
    assert(WS2812Encoder_EncodeSlot(&framebuffer, 16U, ZERO_COMPARE, ONE_COMPARE)
           == ZERO_COMPARE);
    assert(WS2812Encoder_EncodeSlot(&framebuffer, 18U, ZERO_COMPARE, ONE_COMPARE)
           == ONE_COMPARE);

    assert(WS2812Encoder_EncodeSlot(&framebuffer, 30U, ZERO_COMPARE, ONE_COMPARE)
           == ONE_COMPARE);
    assert(WS2812Encoder_EncodeSlot(&framebuffer, 39U, ZERO_COMPARE, ONE_COMPARE)
           == ONE_COMPARE);
    assert(WS2812Encoder_EncodeSlot(&framebuffer, 45U, ZERO_COMPARE, ONE_COMPARE)
           == ONE_COMPARE);

    assert(WS2812Encoder_EncodeSlot(&framebuffer, 48U, ZERO_COMPARE, ONE_COMPARE) == 0U);
    assert(WS2812Encoder_EncodeSlot(0, 0U, ZERO_COMPARE, ONE_COMPARE) == 0U);

    WS2812Encoder_EncodeSlots(
        &framebuffer, 23U, values, 26U, ZERO_COMPARE, ONE_COMPARE);
    for (index = 0U; index < 26U; index++) {
        assert(values[index] == WS2812Encoder_EncodeSlot(
            &framebuffer, 23U + index, ZERO_COMPARE, ONE_COMPARE));
    }
    assert(values[25] == 0U);

    testFrameHalfPlanning(1U);
    testFrameHalfPlanning(2U);
    testFrameHalfPlanning(3U);
    testFrameHalfPlanning(16U);
    testFrameHalfPlanning(20U);

    /* Independent GRB wire positions: first green MSB, last red MSB/blue LSB. */
    RgbFramebuffer_Init(&framebuffer, 20U);
    framebuffer.pixels[0] = (RgbColor_TypeDef){0U, 0x80U, 0U};
    framebuffer.pixels[19] = (RgbColor_TypeDef){0x80U, 0U, 0x01U};
    assert(WS2812Encoder_GetDataSlotCount(&framebuffer) == 480U);
    for (uint32_t slot = 0U; slot < 480U; ++slot) {
        bool one = slot == 0U || slot == 464U || slot == 479U;
        assert(WS2812Encoder_EncodeSlot(&framebuffer, slot, ZERO_COMPARE, ONE_COMPARE)
               == (one ? ONE_COMPARE : ZERO_COMPARE));
    }

    return 0;
}
