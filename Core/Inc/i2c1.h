/*
 * STM32F1 I2C1 polling transport.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_I2C1_H
#define XMAS_I2C1_H

#include <stdbool.h>
#include <stdint.h>
#include "storage.h"

typedef struct
{
    uint32_t timeoutIterations;
} I2c1_ConfigTypeDef;

void I2c1_Init(const I2c1_ConfigTypeDef *config);
StorageStatus_TypeDef I2c1_EepromRead(uint8_t deviceAddress, uint16_t memoryAddress,
                                      uint8_t *data, uint16_t length);
StorageStatus_TypeDef I2c1_EepromWrite(uint8_t deviceAddress, uint16_t memoryAddress,
                                       const uint8_t *data, uint16_t length);

#endif
