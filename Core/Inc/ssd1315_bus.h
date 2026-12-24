/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SSD1315_BUS_H
#define XMAS_SSD1315_BUS_H

#include <stdint.h>

typedef enum {
    SSD1315_BUS_PENDING,
    SSD1315_BUS_DONE,
    SSD1315_BUS_ERROR
} SSD1315BusResult_TypeDef;

/**
 * @brief Start or advance one I2C1 write, application task only. Never waits.
 * @param bytes (const uint8_t*) Stable non-null DMA source until terminal result.
 * @param length (uint16_t) Transfer size including control byte, 1..129 bytes.
 * @param nowMs (uint32_t) Millisecond tick.
 * @retval (SSD1315BusResult_TypeDef) Pending, complete after STOP, or aborted.
 */
SSD1315BusResult_TypeDef SSD1315Bus_Write(const uint8_t *bytes, uint16_t length,
                                         uint32_t nowMs);

#endif
