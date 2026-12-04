/*
 * CMSIS system source for STM32F103C8T6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This file is adapted from the STM32F1 CMSIS system implementation.
 */
#include "stm32f1xx.h"

#ifndef HSI_VALUE
#define HSI_VALUE 8000000U
#endif

#ifndef HSE_VALUE
#define HSE_VALUE 8000000U
#endif

uint32_t SystemCoreClock = HSI_VALUE;

void SystemInit(void)
{
    /* Keep the reset clock configuration until the board clock is confirmed. */
    SCB->VTOR = FLASH_BASE;
}

void SystemCoreClockUpdate(void)
{
    uint32_t clockSource = RCC->CFGR & RCC_CFGR_SWS;

    switch (clockSource) {
    case RCC_CFGR_SWS_HSE:
        SystemCoreClock = HSE_VALUE;
        break;
    case RCC_CFGR_SWS_PLL: {
        uint32_t multiplier = ((RCC->CFGR & RCC_CFGR_PLLMULL) >> 18U) + 2U;
        uint32_t source = (RCC->CFGR & RCC_CFGR_PLLSRC) != 0U;
        SystemCoreClock = source ? (HSE_VALUE * multiplier) : ((HSI_VALUE / 2U) * multiplier);
        break;
    }
    case RCC_CFGR_SWS_HSI:
    default:
        SystemCoreClock = HSI_VALUE;
        break;
    }
}
