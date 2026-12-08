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

/**
  * @brief WS2812 transport state.
  */
typedef enum
{
    WS2812_STATUS_UNINITIALIZED = 0, /**< WS2812_Init() has not run. */
    WS2812_STATUS_IDLE,              /**< Ready to accept a frame. */
    WS2812_STATUS_BUSY,              /**< Timer and DMA are transmitting. */
    WS2812_STATUS_RESET,             /**< Successful frame reset-low interval. */
    WS2812_STATUS_CLOCK_ERROR,       /**< Required 72 MHz timer clock unavailable. */
    WS2812_STATUS_TRANSFER_ERROR     /**< Fault reset-low interval before recovery. */
} WS2812_Status_TypeDef;

/**
  * @brief Result of attempting to start a frame.
  */
typedef enum
{
    WS2812_RESULT_OK = 0,           /**< Frame transmission started. */
    WS2812_RESULT_BUSY,             /**< A frame or reset interval is active. */
    WS2812_RESULT_NOT_INITIALIZED,  /**< WS2812_Init() has not run. */
    WS2812_RESULT_INVALID_ARGUMENT, /**< Framebuffer is NULL or has invalid size. */
    WS2812_RESULT_CLOCK_ERROR,      /**< Required 72 MHz timer clock unavailable. */
    WS2812_RESULT_TRANSFER_ERROR    /**< Fault recovery interval is active. */
} WS2812_Result_TypeDef;

/**
  * @brief Initialize PA8/TIM1_CH1 and DMA1 channel 2 with DATA held LOW.
  *
  * The driver requires the verified 72 MHz PLL timer clock. It remains in
  * CLOCK_ERROR and refuses frames when the HSI fallback is active.
  *
  * @retval (WS2812_Status_TypeDef) Driver status after initialization.
  */
WS2812_Status_TypeDef WS2812_Init(void);

/**
  * @brief Start a non-blocking GRB frame transmission.
  *
  * The caller must not modify the framebuffer while WS2812_IsBusy() is true.
  * Encoding is performed incrementally in the DMA interrupt from a fixed-size
  * reusable buffer.
  *
  * @param framebuffer (const RgbFramebuffer_TypeDef*) Framebuffer retained by
  *        the driver until WS2812_IsBusy() becomes false; must not be NULL.
  * @retval (WS2812_Result_TypeDef) Frame start result.
  */
WS2812_Result_TypeDef WS2812_StartFrame(const RgbFramebuffer_TypeDef *framebuffer);

/**
  * @brief Advance reset-low timing and enforce the transfer timeout.
  * @param nowMs (uint32_t) Current monotonic millisecond tick.
  */
void WS2812_Process(uint32_t nowMs);

/**
  * @brief Return the current transport status.
  * @retval (WS2812_Status_TypeDef) Current state.
  */
WS2812_Status_TypeDef WS2812_GetStatus(void);

/**
  * @brief Report whether a frame, reset, or fault-recovery interval is active.
  * @retval (bool) true while the caller must retain the framebuffer.
  */
bool WS2812_IsBusy(void);

/**
  * @brief Return the number of transfer errors since initialization.
  * @retval (uint32_t) Saturating is not applied; counter wraps naturally.
  */
uint32_t WS2812_GetTransferErrorCount(void);

/**
  * @brief Return the physically configured strip pixel count.
  * @retval (uint16_t) Number of pixels configured for the board.
  */
uint16_t WS2812_GetPixelCount(void);

/**
  * @brief Service DMA1 channel 2 flags.
  *
  * Called only by DMA1_Channel2_IRQHandler. Application code must not call
  * this operation directly.
  */
void WS2812_DMA_IRQHandler(void);

#endif
