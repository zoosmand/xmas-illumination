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
} Eeprom_ConfigTypeDef;

void Eeprom_Init(Storage_InterfaceTypeDef *storage, const Eeprom_ConfigTypeDef *config);
StorageStatus_TypeDef Eeprom_Read(uint16_t address, uint8_t *data, uint16_t length);
StorageStatus_TypeDef Eeprom_Write(uint16_t address, const uint8_t *data, uint16_t length);
bool Eeprom_IsRangeValid(uint16_t address, uint16_t length);

#endif
