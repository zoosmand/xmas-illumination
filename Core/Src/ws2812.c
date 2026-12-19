/*
 * STM32F1 WS2812 timer PWM and DMA transport.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include "board_config.h"
#include "main.h"
#include "stm32f1xx.h"
#include "system_clock.h"
#include "ws2812.h"
#include "ws2812_encoder.h"

#define WS2812_TIMER_PERIOD_TICKS           90U
#define WS2812_ZERO_HIGH_TICKS              29U
#define WS2812_ONE_HIGH_TICKS               58U
#define WS2812_DMA_HALF_SLOTS               24U
#define WS2812_DMA_BUFFER_SLOTS             (WS2812_DMA_HALF_SLOTS * 2U)
#define WS2812_RESET_INTERVAL_MS            1U
/* Allow the full 30 us/pixel wire time plus scheduling margin. */
#define WS2812_TRANSFER_TIMEOUT_MS          (4U + (BOARD_WS2812_PIXEL_COUNT * 30U + 999U) / 1000U)

static uint16_t ws2812DmaBuffer[WS2812_DMA_BUFFER_SLOTS];
static const RgbFramebuffer_TypeDef *ws2812Framebuffer;
static volatile WS2812_Status_TypeDef ws2812Status = WS2812_STATUS_UNINITIALIZED;
static volatile uint32_t ws2812ResetStartMs;
static volatile uint32_t ws2812TransferErrorCount;
static uint32_t ws2812TransferStartMs;
static uint16_t ws2812NextHalfPixel;
static bool ws2812HalfTerminates[2];

_Static_assert(WS2812_ZERO_HIGH_TICKS < WS2812_ONE_HIGH_TICKS
               && WS2812_ONE_HIGH_TICKS < WS2812_TIMER_PERIOD_TICKS - 1U,
               "Park TIM1 beyond both possible first compares");
_Static_assert(BOARD_WS2812_PIN >= 8U && BOARD_WS2812_PIN < 16U,
               "WS2812 DATA must use GPIO CRH");
_Static_assert(BOARD_WS2812_PIXEL_COUNT == FRAMEBUFFER_MAX_PIXELS,
               "Framebuffer must be sized exactly for the WS2812 strip");
_Static_assert(WS2812_DMA_HALF_SLOTS == WS2812_ENCODER_BITS_PER_PIXEL,
               "Each DMA half must hold one complete pixel");
_Static_assert(BOARD_APB2_TIMER_CLOCK_HZ == 72000000U,
               "Verified WS2812 timings require a 72 MHz timer clock");

/**
  * @brief Drive the DATA latch low and select a PA8 mode with one CRH write.
  * @param mode (uint32_t) STM32F1 four-bit CRH mode/configuration value.
  */
static void ws2812_ConfigureGpio(uint32_t mode)
{
    uint32_t shift = (BOARD_WS2812_PIN - 8U) * 4U;
    uint32_t configuration = BOARD_WS2812_GPIO->CRH;

    configuration &= ~(0xFUL << shift);
    configuration |= mode << shift;
    BOARD_WS2812_GPIO->BRR = 1UL << BOARD_WS2812_PIN;
    BOARD_WS2812_GPIO->CRH = configuration;
}

/**
  * @brief Configure DATA as a low-speed push-pull output held LOW.
  */
static void ws2812_HoldDataLow(void)
{
    ws2812_ConfigureGpio(0x2U);
}

/**
  * @brief Clear every DMA1 channel 2 status flag.
  */
static void ws2812_ClearDmaFlags(void)
{
    DMA1->IFCR = DMA_IFCR_CGIF2 | DMA_IFCR_CTCIF2
                 | DMA_IFCR_CHTIF2 | DMA_IFCR_CTEIF2;
}

/**
  * @brief Force DATA LOW, stop TIM1/DMA, and enter a reset-low state.
  * @param status (WS2812_Status_TypeDef) RESET or TRANSFER_ERROR state.
  */
static void ws2812_StopOutput(WS2812_Status_TypeDef status)
{
    ws2812_HoldDataLow();
    TIM1->CR1 &= ~TIM_CR1_CEN;
    TIM1->DIER &= ~TIM_DIER_CC1DE;
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    TIM1->CCER &= ~TIM_CCER_CC1E;
    DMA1_Channel2->CCR &= ~DMA_CCR_EN;
    ws2812_ClearDmaFlags();

    ws2812ResetStartMs = System_GetTick();
    if (status == WS2812_STATUS_TRANSFER_ERROR) {
        ws2812TransferErrorCount++;
    }
    ws2812Status = status;
}

/**
  * @brief Encode the next planned 24-slot range into one DMA half.
  *
  * CCR1 sends slot zero directly. DMA half p then carries bits 1..23 of pixel p
  * and bit zero of pixel p + 1. The last half therefore ends in zero duty at an
  * HT/TC boundary for every whole-pixel frame.
  *
  * @param half (uint32_t) DMA half index, zero or one.
  */
static void ws2812_FillHalf(uint32_t half)
{
    uint32_t start = half * WS2812_DMA_HALF_SLOTS;

    ws2812HalfTerminates[half] = WS2812Encoder_EncodeFrameHalf(
        ws2812Framebuffer, ws2812NextHalfPixel,
        &ws2812DmaBuffer[start],
        WS2812_ZERO_HIGH_TICKS, WS2812_ONE_HIGH_TICKS);
    ws2812NextHalfPixel++;
}

/**
  * @brief Detect whether DMA reached a half while it was being refilled.
  * @param half (uint32_t) Half that was just written, zero or one.
  * @retval (bool) true when the refill deadline was missed.
  */
static bool ws2812_DmaEnteredHalf(uint32_t half)
{
    uint32_t remaining = DMA1_Channel2->CNDTR;

    if (half == 0U) {
        return remaining > WS2812_DMA_HALF_SLOTS;
    }

    return remaining < WS2812_DMA_HALF_SLOTS;
}

WS2812_Status_TypeDef WS2812_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_AFIOEN | RCC_APB2ENR_TIM1EN;
    RCC->AHBENR |= RCC_AHBENR_DMA1EN;
    (void)RCC->APB2ENR;
    (void)RCC->AHBENR;

    TIM1->CR1 = 0U;
    TIM1->CR2 = 0U;
    TIM1->DIER = 0U;
    TIM1->CCER = 0U;
    TIM1->BDTR = 0U;
    DMA1_Channel2->CCR = 0U;
    ws2812_ClearDmaFlags();
    ws2812_HoldDataLow();

    NVIC_DisableIRQ(DMA1_Channel2_IRQn);
    NVIC_ClearPendingIRQ(DMA1_Channel2_IRQn);
    NVIC_SetPriority(DMA1_Channel2_IRQn, BOARD_IRQ_PRIORITY_DMA1_CH2);
    NVIC_EnableIRQ(DMA1_Channel2_IRQn);

    ws2812Framebuffer = NULL;
    ws2812TransferErrorCount = 0U;
    ws2812HalfTerminates[0] = false;
    ws2812HalfTerminates[1] = false;

    if (!SystemClock_IsPllActive()
        || SystemClock_GetApb2TimerHz() != BOARD_APB2_TIMER_CLOCK_HZ) {
        ws2812Status = WS2812_STATUS_CLOCK_ERROR;
    } else {
        ws2812Status = WS2812_STATUS_IDLE;
    }

    return ws2812Status;
}

WS2812_Result_TypeDef WS2812_StartFrame(const RgbFramebuffer_TypeDef *framebuffer)
{
    uint32_t gpioShift;
    uint32_t gpioAlternateFunction;
    uint32_t interruptMask;
    uint16_t firstCompare;

    if (ws2812Status == WS2812_STATUS_BUSY || ws2812Status == WS2812_STATUS_RESET) {
        return WS2812_RESULT_BUSY;
    }
    if (ws2812Status == WS2812_STATUS_UNINITIALIZED) {
        return WS2812_RESULT_NOT_INITIALIZED;
    }
    if (ws2812Status == WS2812_STATUS_CLOCK_ERROR) {
        return WS2812_RESULT_CLOCK_ERROR;
    }
    if (ws2812Status == WS2812_STATUS_TRANSFER_ERROR) {
        return WS2812_RESULT_TRANSFER_ERROR;
    }
    if (framebuffer == NULL || framebuffer->pixelCount == 0U
        || framebuffer->pixelCount > BOARD_WS2812_PIXEL_COUNT) {
        return WS2812_RESULT_INVALID_ARGUMENT;
    }
    if (!SystemClock_IsPllActive()
        || SystemClock_GetApb2TimerHz() != BOARD_APB2_TIMER_CLOCK_HZ) {
        ws2812Status = WS2812_STATUS_CLOCK_ERROR;
        return WS2812_RESULT_CLOCK_ERROR;
    }

    ws2812Framebuffer = framebuffer;
    ws2812NextHalfPixel = 0U;
    ws2812HalfTerminates[0] = false;
    ws2812HalfTerminates[1] = false;
    firstCompare = WS2812Encoder_EncodeSlot(
        framebuffer, 0U, WS2812_ZERO_HIGH_TICKS, WS2812_ONE_HIGH_TICKS);

    ws2812_FillHalf(0U);
    ws2812_FillHalf(1U);

    TIM1->CR1 = 0U;
    TIM1->CR2 = 0U;
    TIM1->PSC = 0U;
    TIM1->ARR = WS2812_TIMER_PERIOD_TICKS - 1U;
    TIM1->CNT = 0U;
    TIM1->RCR = 0U;
    TIM1->CCR1 = 0U;
    TIM1->CCMR1 = (6UL << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE;
    TIM1->CCER = TIM_CCER_CC1E;
    TIM1->BDTR = TIM_BDTR_MOE;
    TIM1->DIER = 0U;
    TIM1->CR1 = TIM_CR1_ARPE | TIM_CR1_URS;
    TIM1->EGR = TIM_EGR_UG;
    TIM1->SR = 0U;

    DMA1_Channel2->CCR = 0U;
    ws2812_ClearDmaFlags();
    DMA1_Channel2->CPAR = (uint32_t)(uintptr_t)&TIM1->CCR1;
    DMA1_Channel2->CMAR = (uint32_t)(uintptr_t)ws2812DmaBuffer;
    DMA1_Channel2->CNDTR = WS2812_DMA_BUFFER_SLOTS;
    DMA1_Channel2->CCR = DMA_CCR_DIR | DMA_CCR_CIRC | DMA_CCR_MINC
                         | DMA_CCR_PSIZE_0 | DMA_CCR_MSIZE_0
                         | DMA_CCR_PL_1 | DMA_CCR_HTIE
                         | DMA_CCR_TCIE | DMA_CCR_TEIE;

    TIM1->CCR1 = firstCompare;
    TIM1->EGR = TIM_EGR_UG;
    /* UG resets CNT to zero, which would drive PWM1 HIGH as soon as PA8
     * switches to TIM1, before CEN. Park in the LOW tail of the period.
     * The first timer tick wraps to zero and starts a full hardware pulse. */
    TIM1->CNT = WS2812_TIMER_PERIOD_TICKS - 1U;
    TIM1->SR = 0U;

    gpioShift = (BOARD_WS2812_PIN - 8U) * 4U;
    gpioAlternateFunction = BOARD_WS2812_GPIO->CRH;
    gpioAlternateFunction &= ~(0xFUL << gpioShift);
    gpioAlternateFunction |= 0xBUL << gpioShift;

    ws2812TransferStartMs = System_GetTick();
    ws2812Status = WS2812_STATUS_BUSY;
    __DMB();
    DMA1_Channel2->CCR |= DMA_CCR_EN;
    TIM1->DIER = TIM_DIER_CC1DE;

    interruptMask = __get_PRIMASK();
    __disable_irq();
    BOARD_WS2812_GPIO->CRH = gpioAlternateFunction;
    TIM1->CR1 = TIM_CR1_ARPE | TIM_CR1_URS | TIM_CR1_CEN;
    __set_PRIMASK(interruptMask);
    return WS2812_RESULT_OK;
}

void WS2812_Process(uint32_t nowMs)
{
    /* A DMA completion can publish a newer reset timestamp after the task
     * sampled nowMs. Never interpret that as a wrap-length reset interval. */
    WS2812_Status_TypeDef status = ws2812Status;

    if (status == WS2812_STATUS_BUSY
        && (uint32_t)(nowMs - ws2812TransferStartMs) > WS2812_TRANSFER_TIMEOUT_MS) {
        uint32_t interruptMask = __get_PRIMASK();

        __disable_irq();
        if (ws2812Status == WS2812_STATUS_BUSY) {
            ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
        }
        __set_PRIMASK(interruptMask);
    } else if ((status == WS2812_STATUS_RESET
                || status == WS2812_STATUS_TRANSFER_ERROR)
               && (uint32_t)(System_GetTick() - ws2812ResetStartMs)
                  > WS2812_RESET_INTERVAL_MS) {
        ws2812Framebuffer = NULL;
        ws2812Status = WS2812_STATUS_IDLE;
    }
}

WS2812_Status_TypeDef WS2812_GetStatus(void)
{
    return ws2812Status;
}

bool WS2812_IsBusy(void)
{
    return ws2812Status == WS2812_STATUS_BUSY
        || ws2812Status == WS2812_STATUS_RESET
        || ws2812Status == WS2812_STATUS_TRANSFER_ERROR;
}

uint32_t WS2812_GetTransferErrorCount(void)
{
    return ws2812TransferErrorCount;
}

uint16_t WS2812_GetPixelCount(void)
{
    return BOARD_WS2812_PIXEL_COUNT;
}

void WS2812_DMA_IRQHandler(void)
{
    uint32_t flags = DMA1->ISR;
    bool halfTransfer = (flags & DMA_ISR_HTIF2) != 0U;
    bool transferComplete = (flags & DMA_ISR_TCIF2) != 0U;

    if ((flags & DMA_ISR_TEIF2) != 0U) {
        ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
        return;
    }
    if (ws2812Status != WS2812_STATUS_BUSY) {
        ws2812_ClearDmaFlags();
        return;
    }
    if (halfTransfer && transferComplete) {
        ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
        return;
    }

    if (halfTransfer) {
        DMA1->IFCR = DMA_IFCR_CHTIF2 | DMA_IFCR_CGIF2;
        if (ws2812HalfTerminates[0]) {
            ws2812_StopOutput(WS2812_STATUS_RESET);
        } else {
            ws2812_FillHalf(0U);
            __DMB();
            if (ws2812_DmaEnteredHalf(0U)) {
                ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
            }
        }
    } else if (transferComplete) {
        DMA1->IFCR = DMA_IFCR_CTCIF2 | DMA_IFCR_CGIF2;
        if (ws2812HalfTerminates[1]) {
            ws2812_StopOutput(WS2812_STATUS_RESET);
        } else {
            ws2812_FillHalf(1U);
            __DMB();
            if (ws2812_DmaEnteredHalf(1U)) {
                ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
            }
        }
    } else {
        ws2812_ClearDmaFlags();
    }
}
