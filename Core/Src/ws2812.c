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
#define WS2812_TRANSFER_TIMEOUT_MS          5U

static uint16_t ws2812DmaBuffer[WS2812_DMA_BUFFER_SLOTS];
static const RgbFramebuffer_TypeDef *ws2812Framebuffer;
static volatile WS2812_Status_TypeDef ws2812Status = WS2812_STATUS_UNINITIALIZED;
static volatile uint32_t ws2812ResetStartMs;
static uint32_t ws2812TransferStartMs;
static uint32_t ws2812DataSlotCount;
static uint32_t ws2812NextSlot;
static bool ws2812HalfTerminates[2];

_Static_assert(BOARD_WS2812_PIN >= 8U && BOARD_WS2812_PIN < 16U,
               "WS2812 DATA must use GPIO CRH");
_Static_assert(BOARD_WS2812_PIXEL_COUNT <= FRAMEBUFFER_MAX_PIXELS,
               "WS2812 strip must fit the portable framebuffer");
_Static_assert(WS2812_DMA_HALF_SLOTS == WS2812_ENCODER_BITS_PER_PIXEL,
               "Each DMA half must hold one complete pixel");
_Static_assert(BOARD_APB2_TIMER_CLOCK_HZ == 72000000U,
               "Verified WS2812 timings require a 72 MHz timer clock");

static void ws2812_ConfigureGpio(uint32_t mode)
{
    uint32_t shift = (BOARD_WS2812_PIN - 8U) * 4U;

    BOARD_WS2812_GPIO->BRR = 1UL << BOARD_WS2812_PIN;
    BOARD_WS2812_GPIO->CRH &= ~(0xFUL << shift);
    BOARD_WS2812_GPIO->CRH |= mode << shift;
}

static void ws2812_HoldDataLow(void)
{
    ws2812_ConfigureGpio(0x2U);
}

static void ws2812_ClearDmaFlags(void)
{
    DMA1->IFCR = DMA_IFCR_CGIF2 | DMA_IFCR_CTCIF2
                 | DMA_IFCR_CHTIF2 | DMA_IFCR_CTEIF2;
}

static void ws2812_StopOutput(WS2812_Status_TypeDef status)
{
    TIM1->CR1 &= ~TIM_CR1_CEN;
    TIM1->DIER &= ~TIM_DIER_CC1DE;
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    TIM1->CCER &= ~TIM_CCER_CC1E;
    DMA1_Channel2->CCR &= ~DMA_CCR_EN;
    ws2812_ClearDmaFlags();
    ws2812_HoldDataLow();

    if (status == WS2812_STATUS_RESET) {
        ws2812ResetStartMs = System_GetTick();
    }
    ws2812Status = status;
}

/*
 * CCR1 sends slot zero directly. The DMA ring therefore starts at slot one.
 * With a 24-slot half, every whole-pixel frame places its first zero-duty
 * termination value at the final entry of one half, where an IRQ can stop it.
 */
static bool ws2812_FillHalf(uint32_t half)
{
    uint32_t start = half * WS2812_DMA_HALF_SLOTS;
    uint32_t firstSlot = ws2812NextSlot;
    uint32_t endSlot = firstSlot + WS2812_DMA_HALF_SLOTS;
    bool terminates = ws2812DataSlotCount >= firstSlot
        && ws2812DataSlotCount < endSlot;

    WS2812Encoder_EncodeSlots(
        ws2812Framebuffer, firstSlot, &ws2812DmaBuffer[start],
        WS2812_DMA_HALF_SLOTS,
        WS2812_ZERO_HIGH_TICKS, WS2812_ONE_HIGH_TICKS);
    ws2812NextSlot = endSlot;

    if (terminates && ws2812DataSlotCount != (endSlot - 1U)) {
        return false;
    }

    ws2812HalfTerminates[half] = terminates;
    return true;
}

WS2812_Status_TypeDef WS2812_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_AFIOEN | RCC_APB2ENR_TIM1EN;
    RCC->AHBENR |= RCC_AHBENR_DMA1EN;
    (void)RCC->APB2ENR;
    (void)RCC->AHBENR;

    TIM1->CR1 = 0U;
    TIM1->DIER = 0U;
    TIM1->CCER = 0U;
    TIM1->BDTR = 0U;
    DMA1_Channel2->CCR = 0U;
    ws2812_ClearDmaFlags();
    ws2812_HoldDataLow();

    NVIC_DisableIRQ(DMA1_Channel2_IRQn);
    NVIC_ClearPendingIRQ(DMA1_Channel2_IRQn);
    NVIC_SetPriority(DMA1_Channel2_IRQn, 2U);
    NVIC_EnableIRQ(DMA1_Channel2_IRQn);

    ws2812Framebuffer = NULL;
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
    ws2812DataSlotCount = WS2812Encoder_GetDataSlotCount(framebuffer);
    ws2812NextSlot = 1U;
    ws2812HalfTerminates[0] = false;
    ws2812HalfTerminates[1] = false;
    firstCompare = WS2812Encoder_EncodeSlot(
        framebuffer, 0U, WS2812_ZERO_HIGH_TICKS, WS2812_ONE_HIGH_TICKS);

    if (!ws2812_FillHalf(0U) || !ws2812_FillHalf(1U)) {
        ws2812Status = WS2812_STATUS_TRANSFER_ERROR;
        return WS2812_RESULT_TRANSFER_ERROR;
    }

    TIM1->CR1 = 0U;
    TIM1->PSC = 0U;
    TIM1->ARR = WS2812_TIMER_PERIOD_TICKS - 1U;
    TIM1->CNT = 0U;
    TIM1->CCR1 = 0U;
    TIM1->CCMR1 = (6UL << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE;
    TIM1->CCER = TIM_CCER_CC1E;
    TIM1->BDTR = TIM_BDTR_MOE;
    TIM1->DIER = TIM_DIER_CC1DE;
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
    TIM1->SR = 0U;
    ws2812_ConfigureGpio(0xBU);

    ws2812TransferStartMs = System_GetTick();
    ws2812Status = WS2812_STATUS_BUSY;
    __DMB();
    DMA1_Channel2->CCR |= DMA_CCR_EN;
    TIM1->CR1 |= TIM_CR1_CEN;
    return WS2812_RESULT_OK;
}

void WS2812_Process(uint32_t nowMs)
{
    if (ws2812Status == WS2812_STATUS_BUSY
        && (uint32_t)(nowMs - ws2812TransferStartMs) >= WS2812_TRANSFER_TIMEOUT_MS) {
        uint32_t interruptMask = __get_PRIMASK();

        __disable_irq();
        if (ws2812Status == WS2812_STATUS_BUSY) {
            ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
        }
        __set_PRIMASK(interruptMask);
    } else if (ws2812Status == WS2812_STATUS_RESET
               && (uint32_t)(nowMs - ws2812ResetStartMs)
                  >= WS2812_RESET_INTERVAL_MS) {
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
        || ws2812Status == WS2812_STATUS_RESET;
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
        } else if (!ws2812_FillHalf(0U)) {
            ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
        }
    } else if (transferComplete) {
        DMA1->IFCR = DMA_IFCR_CTCIF2 | DMA_IFCR_CGIF2;
        if (ws2812HalfTerminates[1]) {
            ws2812_StopOutput(WS2812_STATUS_RESET);
        } else if (!ws2812_FillHalf(1U)) {
            ws2812_StopOutput(WS2812_STATUS_TRANSFER_ERROR);
        }
    } else {
        ws2812_ClearDmaFlags();
    }
}
