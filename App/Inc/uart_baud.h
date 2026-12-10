/*
 * Portable STM32 oversampling-by-16 UART baud divisor calculation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UART_BAUD_H
#define XMAS_UART_BAUD_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Round peripheralClockHz / baud to an STM32 BRR divisor.
 * @param peripheralClockHz (uint32_t) Active UART peripheral clock.
 * @param baud (uint32_t) Requested symbols per second.
 * @param brr (uint16_t*) Rounded oversampling-by-16 BRR value.
 * @retval (bool) true when the divisor is representable and nonzero.
 */
bool UartBaud_CalculateBrr(uint32_t peripheralClockHz, uint32_t baud,
                           uint16_t *brr);

#endif
