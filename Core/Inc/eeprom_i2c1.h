/*
 * FT24C04 transport adapter for the STM32F1 I2C1 driver.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_EEPROM_I2C1_H
#define XMAS_EEPROM_I2C1_H

#include "eeprom.h"

/**
 * @brief Get the statically allocated STM32 I2C1 EEPROM transport.
 * @retval (const Eeprom_TransportTypeDef*) Transport descriptor valid for the
 *         lifetime of the firmware.
 */
const Eeprom_TransportTypeDef *EepromI2C1_GetTransport(void);

#endif
