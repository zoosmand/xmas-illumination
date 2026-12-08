/*
 * STM32F1 WS2812 timer PWM and DMA transport.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_WS2812_H
#define XMAS_WS2812_H

#include <stdbool.h>
#include <stdint.h>
#include "framebuffer.h"

typedef enum
{
    WS2812_STATUS_UNINITIALIZED = 0,
    WS2812_STATUS_IDLE,
    WS2812_STATUS_BUSY,
    WS2812_STATUS_RESET,
    WS2812_STATUS_CLOCK_ERROR,
    WS2812_STATUS_TRANSFER_ERROR
} WS2812_Status_TypeDef;

typedef enum
{
    WS2812_RESULT_OK = 0,
    WS2812_RESULT_BUSY,
    WS2812_RESULT_NOT_INITIALIZED,
    WS2812_RESULT_INVALID_ARGUMENT,
    WS2812_RESULT_CLOCK_ERROR,
    WS2812_RESULT_TRANSFER_ERROR
} WS2812_Result_TypeDef;

/**
 * @brief Initialize PA8/TIM1_CH1 and DMA1 channel 2 with DATA held LOW.
 * @return Driver status after initialization.
 *
 * The driver requires the verified 72 MHz PLL timer clock. It remains in
 * CLOCK_ERROR and refuses frames when the HSI fallback is active.
 */
WS2812_Status_TypeDef WS2812_Init(void);

/**
 * @brief Start a non-blocking GRB frame transmission.
 * @param framebuffer Framebuffer retained by the driver until it becomes idle.
 * @return Start result.
 *
 * The caller must not modify the framebuffer while WS2812_IsBusy() is true.
 * Encoding is performed incrementally in the DMA interrupt from a fixed-size
 * reusable buffer.
 */
WS2812_Result_TypeDef WS2812_StartFrame(const RgbFramebuffer_TypeDef *framebuffer);

/**
 * @brief Advance reset-low timing and enforce the transfer timeout.
 * @param nowMs Current monotonic millisecond tick.
 */
void WS2812_Process(uint32_t nowMs);

/**
 * @brief Return the current transport status.
 */
WS2812_Status_TypeDef WS2812_GetStatus(void);

/**
 * @brief Report whether a frame or its reset interval is active.
 */
bool WS2812_IsBusy(void);

/**
 * @brief Return the physically configured strip pixel count.
 */
uint16_t WS2812_GetPixelCount(void);

/**
 * @brief Service DMA1 channel 2 flags.
 * @note Called only by DMA1_Channel2_IRQHandler.
 */
void WS2812_DMA_IRQHandler(void);

#endif
