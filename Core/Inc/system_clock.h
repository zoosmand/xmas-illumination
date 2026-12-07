/*
 * STM32F103 system clock configuration.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SYSTEM_CLOCK_H
#define XMAS_SYSTEM_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Configure the target clock tree.
 *
 * Starts the confirmed 8 MHz HSE and configures a 72 MHz SYSCLK through the
 * PLL. Every oscillator, PLL, and clock-source wait is bounded. If HSE or PLL
 * startup fails, the function restores the 8 MHz HSI clock tree.
 *
 * @retval true The 72 MHz HSE/PLL clock tree is active.
 * @retval false The safe 8 MHz HSI fallback is active.
 */
bool SystemClock_Init(void);

/**
 * @brief Return the current APB1 peripheral clock frequency.
 * @return APB1 peripheral clock frequency in hertz.
 */
uint32_t SystemClock_GetPclk1Hz(void);

/**
 * @brief Return the current APB2 peripheral clock frequency.
 * @return APB2 peripheral clock frequency in hertz.
 */
uint32_t SystemClock_GetPclk2Hz(void);

/**
 * @brief Return the current APB1 timer clock frequency.
 * @return APB1 timer clock frequency in hertz.
 */
uint32_t SystemClock_GetApb1TimerHz(void);

/**
 * @brief Return the current APB2 timer clock frequency.
 * @return APB2 timer clock frequency in hertz.
 */
uint32_t SystemClock_GetApb2TimerHz(void);

/**
 * @brief Report whether the configured HSE/PLL clock tree is active.
 * @retval true SYSCLK is the expected 72 MHz PLL clock.
 * @retval false The expected PLL clock tree is not active.
 */
bool SystemClock_IsPllActive(void);

#ifdef __cplusplus
}
#endif

#endif
