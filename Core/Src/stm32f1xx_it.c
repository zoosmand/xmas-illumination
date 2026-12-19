/*
 * Cortex-M3 interrupt handlers for Xmas Illumination.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "main.h"
#include "ws2812.h"
#include "upload_usart1.h"

#ifndef MIST_SRAM
/** @brief Service the static serial queues at kernel-safe priority 6. */
void USART1_IRQHandler(void)
{
    UploadUsart1_IRQHandler();
}
#endif

/** @brief Service TIM1_CH1 DMA above the kernel syscall ceiling. */
void DMA1_Channel2_IRQHandler(void)
{
    WS2812_DMA_IRQHandler();
}

void NMI_Handler(void)
{
}

void HardFault_Handler(void)
{
    for (;;) {
    }
}

void MemManage_Handler(void)
{
    for (;;) {
    }
}

void BusFault_Handler(void)
{
    for (;;) {
    }
}

void UsageFault_Handler(void)
{
    for (;;) {
    }
}

void DebugMon_Handler(void)
{
}
