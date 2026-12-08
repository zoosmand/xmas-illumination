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

    return 0;
}
