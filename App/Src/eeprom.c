/*
 * FT24C04 EEPROM driver interface.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "eeprom.h"
#include "i2c1.h"

static Eeprom_ConfigTypeDef eeprom_Config;
static Storage_InterfaceTypeDef *eeprom_Storage;

static bool eeprom_IsRangeValidInternal(uint16_t address, uint16_t length)
{
    return ((uint32_t)address + length) <= EEPROM_FT24C04_CAPACITY;
}

void Eeprom_Init(Storage_InterfaceTypeDef *storage, const Eeprom_ConfigTypeDef *config)
{
    eeprom_Storage = storage;
    eeprom_Config = *config;
    if (storage != 0U) {
        storage->capacity = EEPROM_FT24C04_CAPACITY;
        storage->read = Eeprom_Read;
        storage->write = Eeprom_Write;
    }
}

bool Eeprom_IsRangeValid(uint16_t address, uint16_t length)
{
    return eeprom_IsRangeValidInternal(address, length);
}

StorageStatus_TypeDef Eeprom_Read(uint16_t address, uint8_t *data, uint16_t length)
{
    if (!eeprom_IsRangeValidInternal(address, length) || data == 0U) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }
    return I2c1_EepromRead((uint8_t)(eeprom_Config.deviceAddress | (address >> 8U)),
                           (uint8_t)address, data, length);
}

StorageStatus_TypeDef Eeprom_Write(uint16_t address, const uint8_t *data, uint16_t length)
{
    uint16_t remaining = length;
    uint16_t offset = address;
    const uint8_t *source = data;

    if (!eeprom_IsRangeValidInternal(address, length) || data == 0U) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }
    while (remaining != 0U) {
        uint16_t pageOffset = offset % EEPROM_FT24C04_PAGE_SIZE;
        uint16_t pageLength = EEPROM_FT24C04_PAGE_SIZE - pageOffset;
        if (pageLength > remaining) {
            pageLength = remaining;
        }
        StorageStatus_TypeDef status = I2c1_EepromWrite(
            (uint8_t)(eeprom_Config.deviceAddress | (offset >> 8U)),
            (uint8_t)offset, source, pageLength);
        if (status != STORAGE_STATUS_OK) {
            return status;
        }
        offset += pageLength;
        source += pageLength;
        remaining -= pageLength;
    }
    return STORAGE_STATUS_OK;
}
