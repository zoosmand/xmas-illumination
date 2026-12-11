/*
 * Cooperative backup-gated XMUP service over USART1.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_SERVICE_H
#define XMAS_UPLOAD_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize XMUP framing, commands, and USART1.
 * Eeprom_Init() or Eeprom_InitReadOnly() must install the global transport first.
 * @param updatesEnabled (bool) true only for explicitly authorized production
 *        update activation with a writable EEPROM transport.
 */
bool UploadService_Init(bool updatesEnabled);

/**
 * @brief Advance TX, consume at most 64 RX bytes, and perform at most one
 * command-layer storage operation.
 * @param nowMs (uint32_t) Current wrapping millisecond tick.
 */
void UploadService_Process(uint32_t nowMs);

/** @brief Return true while an authorized update waits for stopped-black. */
bool UploadService_RequiresMaintenance(void);

/** @brief Release an updating command only after stopped-black is confirmed. */
bool UploadService_SetMaintenanceReady(void);

/** @brief Cancel a confirmed update before any write if black cannot complete. */
bool UploadService_CancelMaintenance(void);

/** @brief Return true when the command reached COMPLETE or terminal ERROR. */
bool UploadService_IsTerminal(void);

/** @brief Return accumulated transport-error flags for diagnostics. */
uint32_t UploadService_GetTransportErrors(void);

#endif
