/*
 * Xmas Illumination firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_ILLUMINATION_MAIN_H
#define XMAS_ILLUMINATION_MAIN_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32f1xx.h"

#ifdef __cplusplus
extern "C" {
#endif

extern volatile uint32_t systemTickMs;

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
 * @brief Initialize the minimal MCU platform used by the application.
 */
void Board_Init(void);

/**
 * @brief Return the millisecond system tick.
 * @return Number of milliseconds elapsed since reset, modulo 2^32.
 */
uint32_t System_GetTick(void);

/**
 * @brief Initialize the 1 ms SysTick interrupt.
 */
void System_TickInit(void);

#ifdef __cplusplus
}
#endif

#endif
