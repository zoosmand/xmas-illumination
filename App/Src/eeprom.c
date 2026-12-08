/*
 * FT24C04 EEPROM driver interface.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "eeprom.h"

static Eeprom_ConfigTypeDef eeprom_Config;
static Eeprom_TransportTypeDef eeprom_Transport;

#define EEPROM_DEFAULT_DEVICE_ADDRESS 0x50U
#define EEPROM_DEFAULT_WRITE_POLL_ATTEMPTS 100000U

/**
 * @brief Check a range using widened arithmetic to avoid uint16_t overflow.
 * @param address (uint16_t) First EEPROM byte address.
 * @param length (uint16_t) Number of bytes in the range.
 * @retval (bool) true when the entire range fits in the FT24C04.
 */
static bool eeprom_IsRangeValidInternal(uint16_t address, uint16_t length)
{
    return ((uint32_t)address + length) <= EEPROM_FT24C04_CAPACITY;
}

/**
 * @brief Add the FT24C04 high memory address bit to the I2C device address.
 * @param baseAddress (uint8_t) Seven-bit base address with block bit clear.
 * @param address (uint16_t) EEPROM byte address, 0 through 511.
 * @retval (uint8_t) Seven-bit address selecting the required 256-byte block.
 */
static uint8_t eeprom_DeviceAddress(uint8_t baseAddress, uint16_t address)
{
    /* FT24C04 uses the high memory bit in the low bit of its I2C address. */
    return (uint8_t)(baseAddress | ((address >> 8U) & 1U));
}

void Eeprom_Init(Storage_InterfaceTypeDef *storage,
                 const Eeprom_TransportTypeDef *transport,
                 const Eeprom_ConfigTypeDef *config)
{
    if (transport != 0U) {
        eeprom_Transport = *transport;
    } else {
        eeprom_Transport.context = 0U;
        eeprom_Transport.memoryRead = 0U;
        eeprom_Transport.pageWrite = 0U;
        eeprom_Transport.pollAddress = 0U;
    }
    if (config != 0U) {
        eeprom_Config = *config;
    } else {
        eeprom_Config.deviceAddress = EEPROM_DEFAULT_DEVICE_ADDRESS;
        eeprom_Config.writeCyclePollAttempts = EEPROM_DEFAULT_WRITE_POLL_ATTEMPTS;
        eeprom_Config.writesEnabled = false;
    }
    if (storage != 0U) {
        storage->capacity = EEPROM_FT24C04_CAPACITY;
        storage->read = Eeprom_Read;
        storage->write = Eeprom_Write;
    }
}

void Eeprom_InitReadOnly(Storage_InterfaceTypeDef *storage,
                         const Eeprom_TransportTypeDef *transport)
{
    if (transport != 0U) {
        eeprom_Transport = *transport;
    } else {
        eeprom_Transport.context = 0U;
        eeprom_Transport.memoryRead = 0U;
        eeprom_Transport.pageWrite = 0U;
        eeprom_Transport.pollAddress = 0U;
    }

    eeprom_Config.deviceAddress = EEPROM_DEFAULT_DEVICE_ADDRESS;
    eeprom_Config.writeCyclePollAttempts = EEPROM_DEFAULT_WRITE_POLL_ATTEMPTS;
    eeprom_Config.writesEnabled = false;

    if (storage != 0U) {
        storage->capacity = EEPROM_FT24C04_CAPACITY;
        storage->read = Eeprom_Read;
        storage->write = 0U;
    }
}

bool Eeprom_IsRangeValid(uint16_t address, uint16_t length)
{
    return eeprom_IsRangeValidInternal(address, length);
}

StorageStatus_TypeDef Eeprom_Read(uint16_t address, uint8_t *data, uint16_t length)
{
    if (data == 0U || length == 0U) {
        return STORAGE_STATUS_INVALID_ARGUMENT;
    }
    if (!eeprom_IsRangeValidInternal(address, length)) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }
    if (eeprom_Transport.memoryRead == 0U) {
        return STORAGE_STATUS_IO_ERROR;
    }
    return eeprom_Transport.memoryRead(
        eeprom_Transport.context,
        eeprom_DeviceAddress(eeprom_Config.deviceAddress, address),
        (uint8_t)address, data, length);
}

StorageStatus_TypeDef Eeprom_Write(uint16_t address, const uint8_t *data, uint16_t length)
{
    uint16_t remaining = length;
    uint16_t offset = address;
    const uint8_t *source = data;

    if (data == 0U || length == 0U) {
        return STORAGE_STATUS_INVALID_ARGUMENT;
    }
    if (!eeprom_Config.writesEnabled) {
        return STORAGE_STATUS_WRITE_PROTECTED;
    }
    if (!eeprom_IsRangeValidInternal(address, length)) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }
    if (eeprom_Transport.pageWrite == 0U || eeprom_Transport.pollAddress == 0U) {
        return STORAGE_STATUS_IO_ERROR;
    }
    while (remaining != 0U) {
        uint16_t pageOffset = offset % EEPROM_FT24C04_PAGE_SIZE;
        uint16_t pageLength = EEPROM_FT24C04_PAGE_SIZE - pageOffset;
        if (pageLength > remaining) {
            pageLength = remaining;
        }
        StorageStatus_TypeDef status = eeprom_Transport.pageWrite(
            eeprom_Transport.context,
            eeprom_DeviceAddress(eeprom_Config.deviceAddress, offset),
            (uint8_t)offset, source, pageLength);
        if (status != STORAGE_STATUS_OK) {
            return status;
        }
        status = eeprom_Transport.pollAddress(
            eeprom_Transport.context,
            eeprom_DeviceAddress(eeprom_Config.deviceAddress, offset),
            eeprom_Config.writeCyclePollAttempts);
        if (status != STORAGE_STATUS_OK) {
            return status;
        }
        offset += pageLength;
        source += pageLength;
        remaining -= pageLength;
    }
    return STORAGE_STATUS_OK;
}
