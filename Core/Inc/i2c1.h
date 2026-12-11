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
    uint32_t peripheralClockHz;
} I2C1_ConfigTypeDef;

/**
 * @brief Initialize I2C1 in standard-mode polling mode.
 * @param config (const I2C1_ConfigTypeDef*) Optional clock and bounded-wait
 *        configuration. A null configuration or zero peripheral clock derives
 *        the current APB1 clock from the active clock tree. External SCL/SDA
 *        pull-ups to 3.3 V are required.
 */
void I2C1_Init(const I2C1_ConfigTypeDef *config);

/**
 * @brief Read bytes from an I2C memory device.
 * @param deviceAddress (uint8_t) Seven-bit device address.
 * @param memoryAddress (uint16_t) Device memory address.
 * @param data (uint8_t*) Destination buffer.
 * @param length (uint16_t) Number of bytes to read.
 * @retval (StorageStatus_TypeDef) Transfer result. Every wait is bounded and
 *         a failed transfer resets I2C1 to a recoverable idle configuration.
 */
StorageStatus_TypeDef I2C1_MemoryRead(uint8_t deviceAddress, uint16_t memoryAddress,
                                       uint8_t *data, uint16_t length);

/**
 * @brief Write bytes to an I2C memory device.
 * @param deviceAddress (uint8_t) Seven-bit device address.
 * @param memoryAddress (uint16_t) Device memory address.
 * @param data (const uint8_t*) Source buffer.
 * @param length (uint16_t) Number of bytes to write.
 * @retval (StorageStatus_TypeDef) Transfer result. Every wait is bounded and
 *         a failed transfer resets I2C1 to a recoverable idle configuration.
 */
StorageStatus_TypeDef I2C1_MemoryWrite(uint8_t deviceAddress, uint16_t memoryAddress,
                                        const uint8_t *data, uint16_t length);

/**
 * @brief Poll an I2C device until it acknowledges or the bound expires.
 * @param deviceAddress (uint8_t) Seven-bit device address.
 * @param timeoutIterations (uint32_t) Maximum address attempts; zero performs none.
 * @retval (StorageStatus_TypeDef) OK on acknowledgement, TIMEOUT when attempts
 *         expire, or the first non-NACK bus failure.
 */
StorageStatus_TypeDef I2C1_PollAddress(uint8_t deviceAddress, uint32_t timeoutIterations);

#endif
