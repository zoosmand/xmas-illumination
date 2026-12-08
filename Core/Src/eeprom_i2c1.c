/*
 * FT24C04 transport adapter for the STM32F1 I2C1 driver.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "eeprom_i2c1.h"
#include "i2c1.h"

/**
 * @brief Forward a portable EEPROM read to the STM32 I2C1 driver.
 * @param context (void*) Unused adapter context.
 * @param deviceAddress (uint8_t) Seven-bit I2C device address.
 * @param memoryAddress (uint8_t) Eight-bit EEPROM address within the block.
 * @param data (uint8_t*) Destination buffer.
 * @param length (uint16_t) Number of bytes to read.
 * @retval (StorageStatus_TypeDef) I2C1 transfer result.
 */
static StorageStatus_TypeDef eepromI2C1_MemoryRead(
    void *context, uint8_t deviceAddress, uint8_t memoryAddress,
    uint8_t *data, uint16_t length)
{
    (void)context;
    return I2C1_MemoryRead(deviceAddress, memoryAddress, data, length);
}

/**
 * @brief Forward one EEPROM page chunk to the STM32 I2C1 driver.
 * @param context (void*) Unused adapter context.
 * @param deviceAddress (uint8_t) Seven-bit I2C device address.
 * @param memoryAddress (uint8_t) Eight-bit EEPROM address within the block.
 * @param data (const uint8_t*) Source buffer.
 * @param length (uint16_t) Number of bytes to write without crossing a page.
 * @retval (StorageStatus_TypeDef) I2C1 transfer result.
 */
static StorageStatus_TypeDef eepromI2C1_PageWrite(
    void *context, uint8_t deviceAddress, uint8_t memoryAddress,
    const uint8_t *data, uint16_t length)
{
    (void)context;
    return I2C1_MemoryWrite(deviceAddress, memoryAddress, data, length);
}

/**
 * @brief Forward bounded write-cycle acknowledgement polling to I2C1.
 * @param context (void*) Unused adapter context.
 * @param deviceAddress (uint8_t) Seven-bit I2C device address.
 * @param maxAttempts (uint32_t) Maximum acknowledgement attempts.
 * @retval (StorageStatus_TypeDef) Polling result.
 */
static StorageStatus_TypeDef eepromI2C1_PollAddress(
    void *context, uint8_t deviceAddress, uint32_t maxAttempts)
{
    (void)context;
    return I2C1_PollAddress(deviceAddress, maxAttempts);
}

const Eeprom_TransportTypeDef *EepromI2C1_GetReadOnlyTransport(void)
{
    static const Eeprom_TransportTypeDef transport = {
        .context = 0U,
        .memoryRead = eepromI2C1_MemoryRead,
        .pageWrite = 0U,
        .pollAddress = 0U
    };

    return &transport;
}

const Eeprom_TransportTypeDef *EepromI2C1_GetTransport(void)
{
    static const Eeprom_TransportTypeDef transport = {
        .context = 0U,
        .memoryRead = eepromI2C1_MemoryRead,
        .pageWrite = eepromI2C1_PageWrite,
        .pollAddress = eepromI2C1_PollAddress
    };

    return &transport;
}
