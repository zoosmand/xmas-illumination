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

/**
 * @brief Transport operations required by the portable FT24C04 driver.
 * @param context (void*) Caller-owned value passed unchanged to every callback.
 * @param memoryRead Function that reads from an eight-bit device memory address.
 * @param pageWrite Function that writes one chunk without crossing a page boundary.
 * @param pollAddress Function that retries address acknowledgement at most maxAttempts.
 */
typedef struct
{
    void *context;
    StorageStatus_TypeDef (*memoryRead)(void *context, uint8_t deviceAddress,
                                        uint8_t memoryAddress, uint8_t *data,
                                        uint16_t length);
    StorageStatus_TypeDef (*pageWrite)(void *context, uint8_t deviceAddress,
                                       uint8_t memoryAddress, const uint8_t *data,
                                       uint16_t length);
    StorageStatus_TypeDef (*pollAddress)(void *context, uint8_t deviceAddress,
                                         uint32_t maxAttempts);
} Eeprom_TransportTypeDef;

/**
 * @brief FT24C04 address, bounded write-cycle polling, and write policy.
 * @param deviceAddress (uint8_t) Seven-bit base address with block bit clear.
 * @param writeCyclePollAttempts (uint32_t) Maximum acknowledgement attempts per page.
 * @param writesEnabled (bool) true only after the caller explicitly permits writes.
 */
typedef struct
{
    uint8_t deviceAddress;
    uint32_t writeCyclePollAttempts;
    bool writesEnabled;
} Eeprom_ConfigTypeDef;

/**
 * @brief Initialize the FT24C04 storage interface.
 * @param storage (Storage_InterfaceTypeDef*) Optional output interface descriptor.
 * @param transport (const Eeprom_TransportTypeDef*) Transport callbacks copied by value;
 *        callback context storage remains owned by the caller and must stay valid.
 * @param config (const Eeprom_ConfigTypeDef*) Optional device and write-policy configuration.
 */
void Eeprom_Init(Storage_InterfaceTypeDef *storage,
                 const Eeprom_TransportTypeDef *transport,
                 const Eeprom_ConfigTypeDef *config);

/**
 * @brief Initialize a structurally read-only FT24C04 storage interface.
 *
 * The returned interface has a null write callback and default device address.
 * This entry point does not retain a reference to the EEPROM write operation.
 *
 * @param storage (Storage_InterfaceTypeDef*) Output read-only descriptor.
 * @param transport (const Eeprom_TransportTypeDef*) Read transport callbacks.
 */
void Eeprom_InitReadOnly(Storage_InterfaceTypeDef *storage,
                         const Eeprom_TransportTypeDef *transport);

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
