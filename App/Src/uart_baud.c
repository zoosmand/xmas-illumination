/*
 * Portable STM32 oversampling-by-16 UART baud divisor calculation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "uart_baud.h"

#include <stddef.h>

bool UartBaud_CalculateBrr(uint32_t peripheralClockHz, uint32_t baud,
                           uint16_t *brr)
{
    uint32_t divisor;

    if (baud == 0U || brr == NULL || peripheralClockHz < baud) {
        return false;
    }
    divisor = peripheralClockHz / baud;
    if ((peripheralClockHz % baud) >= ((baud / 2U) + (baud & 1U))) {
        ++divisor;
    }
    if (divisor < 16U || divisor > UINT16_MAX) {
        return false;
    }
    *brr = (uint16_t)divisor;
    return true;
}
