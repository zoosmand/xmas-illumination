/*
 * STM32F1 independent watchdog driver.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_WATCHDOG_H
#define XMAS_WATCHDOG_H

/**
 * @brief Start the independent watchdog using the board configuration.
 *
 * Register-update polling is bounded. The watchdog cannot be stopped after
 * this function starts it, except by resetting the MCU.
 */
void Watchdog_Init(void);

/**
 * @brief Reload the independent watchdog counter.
 *
 * Call only after a complete cooperative main-loop service pass. This
 * function is safe in normal task context and must not be used by an ISR.
 */
void Watchdog_Refresh(void);

#endif
