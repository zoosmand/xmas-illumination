/*
 * Portable bounded storage interface.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_STORAGE_H
#define XMAS_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    STORAGE_STATUS_OK = 0,
    STORAGE_STATUS_BUSY,
    STORAGE_STATUS_INVALID_ARGUMENT,
    STORAGE_STATUS_OUT_OF_RANGE,
    STORAGE_STATUS_TIMEOUT,
    STORAGE_STATUS_IO_ERROR,
    STORAGE_STATUS_WRITE_PROTECTED
} StorageStatus_TypeDef;

typedef struct
{
    StorageStatus_TypeDef (*read)(uint16_t address, uint8_t *data, uint16_t length);
    StorageStatus_TypeDef (*write)(uint16_t address, const uint8_t *data, uint16_t length);
    uint16_t capacity;
} Storage_InterfaceTypeDef;

/**
 * @brief Check whether an entire range belongs to a storage device.
 * @param storage (const Storage_InterfaceTypeDef*) Storage descriptor.
 * @param address (uint16_t) First byte address.
 * @param length (uint16_t) Number of bytes.
 * @retval (bool) true when the range is valid.
 */

bool Storage_IsRangeValid(const Storage_InterfaceTypeDef *storage,
                          uint16_t address, uint16_t length);

#endif
