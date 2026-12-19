/*
 * CMSIS system source for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This file is adapted from the STM32F1 CMSIS system implementation.
 */
#include "board_config.h"
#include "stm32f1xx.h"
#include "system_clock.h"

#ifndef HSI_VALUE
#define HSI_VALUE 8000000U
#endif

#ifndef HSE_VALUE
#define HSE_VALUE 8000000U
#endif

#define SYSTEM_CLOCK_FLASH_LATENCY_0        0U
#define SYSTEM_CLOCK_FLASH_LATENCY_2        2U
#define SYSTEM_CLOCK_PLL_MULTIPLIER_SHIFT   18U
#define SYSTEM_CLOCK_HPRE_SHIFT             4U

#if HSE_VALUE != BOARD_HSE_CLOCK_HZ
#error "HSE_VALUE must match the confirmed board crystal"
#endif

_Static_assert(BOARD_SYSTEM_CLOCK_HZ == (BOARD_HSE_CLOCK_HZ * 9U),
               "SYSCLK must match the HSE PLL configuration");
_Static_assert(BOARD_AHB_CLOCK_HZ == BOARD_SYSTEM_CLOCK_HZ,
               "AHB clock must match the configured prescaler");
_Static_assert(BOARD_APB1_CLOCK_HZ == (BOARD_AHB_CLOCK_HZ / 2U),
               "APB1 clock must match the configured prescaler");
_Static_assert(BOARD_APB2_CLOCK_HZ == BOARD_AHB_CLOCK_HZ,
               "APB2 clock must match the configured prescaler");
_Static_assert(BOARD_APB1_TIMER_CLOCK_HZ == (BOARD_APB1_CLOCK_HZ * 2U),
               "APB1 timer clock must match the configured prescaler");
_Static_assert(BOARD_APB2_TIMER_CLOCK_HZ == BOARD_APB2_CLOCK_HZ,
               "APB2 timer clock must match the configured prescaler");

uint32_t SystemCoreClock = HSI_VALUE;

static bool systemClock_WaitForValue(volatile uint32_t *reg,
                                     uint32_t mask,
                                     uint32_t expected)
{
    uint32_t remaining = BOARD_CLOCK_STARTUP_TIMEOUT_ITERATIONS;

    while (((*reg) & mask) != expected) {
        if (remaining == 0U) {
            return false;
        }
        remaining--;
    }

    return true;
}

static bool systemClock_UseHsiFallback(void)
{
    RCC->CR |= RCC_CR_HSION;
    if (!systemClock_WaitForValue(&RCC->CR, RCC_CR_HSIRDY, RCC_CR_HSIRDY)) {
        SystemCoreClockUpdate();
        return false;
    }

    RCC->CFGR &= ~RCC_CFGR_SW;
    if (!systemClock_WaitForValue(&RCC->CFGR, RCC_CFGR_SWS, RCC_CFGR_SWS_HSI)) {
        SystemCoreClockUpdate();
        return false;
    }

    RCC->CR &= ~RCC_CR_PLLON;
    if (!systemClock_WaitForValue(&RCC->CR, RCC_CR_PLLRDY, 0U)) {
        SystemCoreClockUpdate();
        return false;
    }

    RCC->CR &= ~(RCC_CR_HSEON | RCC_CR_HSEBYP | RCC_CR_CSSON);
    RCC->CFGR &= ~(RCC_CFGR_HPRE
                   | RCC_CFGR_PPRE1
                   | RCC_CFGR_PPRE2
                   | RCC_CFGR_ADCPRE
                   | RCC_CFGR_PLLSRC
                   | RCC_CFGR_PLLXTPRE
                   | RCC_CFGR_PLLMULL);
    FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY)
                 | FLASH_ACR_PRFTBE
                 | SYSTEM_CLOCK_FLASH_LATENCY_0;

    SystemCoreClockUpdate();
    return SystemCoreClock == HSI_VALUE;
}

void SystemInit(void)
{
    /* Clock configuration runs after data initialization in Board_Init(). */
#ifdef MIST_SRAM
    SCB->VTOR = SRAM_BASE;
    __DSB();
    __ISB();
#else
    SCB->VTOR = FLASH_BASE;
#endif
}

bool SystemClock_Init(void)
{
    uint32_t clockConfiguration;

    if (!systemClock_UseHsiFallback()) {
        return false;
    }

    RCC->CR |= RCC_CR_HSEON;
    if (!systemClock_WaitForValue(&RCC->CR, RCC_CR_HSERDY, RCC_CR_HSERDY)) {
        (void)systemClock_UseHsiFallback();
        return false;
    }

    FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY)
                 | FLASH_ACR_PRFTBE
                 | SYSTEM_CLOCK_FLASH_LATENCY_2;

    clockConfiguration = RCC->CFGR;
    clockConfiguration &= ~(RCC_CFGR_HPRE
                            | RCC_CFGR_PPRE1
                            | RCC_CFGR_PPRE2
                            | RCC_CFGR_ADCPRE
                            | RCC_CFGR_PLLSRC
                            | RCC_CFGR_PLLXTPRE
                            | RCC_CFGR_PLLMULL);
    clockConfiguration |= RCC_CFGR_HPRE_DIV1
                          | RCC_CFGR_PPRE1_DIV2
                          | RCC_CFGR_PPRE2_DIV1
                          | RCC_CFGR_ADCPRE_DIV6
                          | RCC_CFGR_PLLSRC
                          | RCC_CFGR_PLLMULL9;
    RCC->CFGR = clockConfiguration;

    RCC->CR |= RCC_CR_PLLON;
    if (!systemClock_WaitForValue(&RCC->CR, RCC_CR_PLLRDY, RCC_CR_PLLRDY)) {
        (void)systemClock_UseHsiFallback();
        return false;
    }

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    if (!systemClock_WaitForValue(&RCC->CFGR, RCC_CFGR_SWS, RCC_CFGR_SWS_PLL)) {
        (void)systemClock_UseHsiFallback();
        return false;
    }

    SystemCoreClockUpdate();
    if (SystemCoreClock != BOARD_SYSTEM_CLOCK_HZ) {
        (void)systemClock_UseHsiFallback();
        return false;
    }

    return true;
}

static uint32_t systemClock_GetPclkHz(uint32_t prescaler)
{
    static const uint8_t apbPrescalerShift[8] = {
        0U, 0U, 0U, 0U, 1U, 2U, 3U, 4U
    };

    return SystemCoreClock >> apbPrescalerShift[prescaler];
}

uint32_t SystemClock_GetPclk1Hz(void)
{
    uint32_t prescaler =
        (RCC->CFGR & RCC_CFGR_PPRE1) >> RCC_CFGR_PPRE1_Pos;

    return systemClock_GetPclkHz(prescaler);
}

uint32_t SystemClock_GetPclk2Hz(void)
{
    uint32_t prescaler =
        (RCC->CFGR & RCC_CFGR_PPRE2) >> RCC_CFGR_PPRE2_Pos;

    return systemClock_GetPclkHz(prescaler);
}

uint32_t SystemClock_GetApb1TimerHz(void)
{
    uint32_t prescaler =
        (RCC->CFGR & RCC_CFGR_PPRE1) >> RCC_CFGR_PPRE1_Pos;
    uint32_t clockHz = systemClock_GetPclkHz(prescaler);

    return prescaler < 4U ? clockHz : clockHz * 2U;
}

uint32_t SystemClock_GetApb2TimerHz(void)
{
    uint32_t prescaler =
        (RCC->CFGR & RCC_CFGR_PPRE2) >> RCC_CFGR_PPRE2_Pos;
    uint32_t clockHz = systemClock_GetPclkHz(prescaler);

    return prescaler < 4U ? clockHz : clockHz * 2U;
}

bool SystemClock_IsPllActive(void)
{
    const uint32_t clockTreeMask = RCC_CFGR_SWS
                                   | RCC_CFGR_HPRE
                                   | RCC_CFGR_PPRE1
                                   | RCC_CFGR_PPRE2
                                   | RCC_CFGR_PLLSRC
                                   | RCC_CFGR_PLLXTPRE
                                   | RCC_CFGR_PLLMULL;
    const uint32_t expectedClockTree = RCC_CFGR_SWS_PLL
                                       | RCC_CFGR_HPRE_DIV1
                                       | RCC_CFGR_PPRE1_DIV2
                                       | RCC_CFGR_PPRE2_DIV1
                                       | RCC_CFGR_PLLSRC
                                       | RCC_CFGR_PLLMULL9;

    return (RCC->CFGR & clockTreeMask) == expectedClockTree
        && SystemCoreClock == BOARD_SYSTEM_CLOCK_HZ;
}

void SystemCoreClockUpdate(void)
{
    static const uint8_t ahbPrescalerShift[16] = {
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        1U, 2U, 3U, 4U, 6U, 7U, 8U, 9U
    };
    uint32_t clockSource = RCC->CFGR & RCC_CFGR_SWS;
    uint32_t systemClockHz;
    uint32_t ahbPrescaler;

    switch (clockSource) {
    case RCC_CFGR_SWS_HSE:
        systemClockHz = HSE_VALUE;
        break;
    case RCC_CFGR_SWS_PLL: {
        uint32_t multiplierBits =
            (RCC->CFGR & RCC_CFGR_PLLMULL) >> SYSTEM_CLOCK_PLL_MULTIPLIER_SHIFT;
        uint32_t multiplier = multiplierBits < 14U ? multiplierBits + 2U : 16U;
        uint32_t pllInputHz;

        if ((RCC->CFGR & RCC_CFGR_PLLSRC) != 0U) {
            pllInputHz = HSE_VALUE;
            if ((RCC->CFGR & RCC_CFGR_PLLXTPRE) != 0U) {
                pllInputHz /= 2U;
            }
        } else {
            pllInputHz = HSI_VALUE / 2U;
        }
        systemClockHz = pllInputHz * multiplier;
        break;
    }
    case RCC_CFGR_SWS_HSI:
    default:
        systemClockHz = HSI_VALUE;
        break;
    }

    ahbPrescaler = (RCC->CFGR & RCC_CFGR_HPRE) >> SYSTEM_CLOCK_HPRE_SHIFT;
    SystemCoreClock = systemClockHz >> ahbPrescalerShift[ahbPrescaler];
}
