/*
 * FT24C04 EEPROM driver interface.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_EEPROM_H
#define XMAS_EEPROM_H

#include <stdbool.h>
#include <stdint.h>
#include "storage.h"

#define EEPROM_FT24C04_CAPACITY 512U
#define EEPROM_FT24C04_PAGE_SIZE 16U

typedef struct
{
    uint8_t deviceAddress;
    uint32_t writeCycleTimeout;
    bool writesEnabled;
} Eeprom_ConfigTypeDef;

/**
 * @brief Initialize the FT24C04 storage interface.
 * @param storage (Storage_InterfaceTypeDef*) Output interface descriptor.
 * @param config (Eeprom_ConfigTypeDef*) Device and write-policy configuration.
 */
void Eeprom_Init(Storage_InterfaceTypeDef *storage, const Eeprom_ConfigTypeDef *config);

/**
 * @brief Read bytes from the EEPROM.
 * @param address (uint16_t) EEPROM offset, 0 through 511.
 * @param data (uint8_t*) Destination buffer.
 * @param length (uint16_t) Number of bytes.
 * @retval (StorageStatus_TypeDef) Operation result.
 */
StorageStatus_TypeDef Eeprom_Read(uint16_t address, uint8_t *data, uint16_t length);

/**
 * @brief Write bytes when writes have explicitly been enabled.
 * @param address (uint16_t) EEPROM offset, 0 through 511.
 * @param data (const uint8_t*) Source buffer.
 * @param length (uint16_t) Number of bytes.
 * @retval (StorageStatus_TypeDef) Operation result.
 */
StorageStatus_TypeDef Eeprom_Write(uint16_t address, const uint8_t *data, uint16_t length);

/**
 * @brief Check an EEPROM address range.
 * @param address (uint16_t) First EEPROM offset.
 * @param length (uint16_t) Number of bytes.
 * @retval (bool) true when the complete range is within the device.
 */
bool Eeprom_IsRangeValid(uint16_t address, uint16_t length);

#endif
