/*
 * Cooperative read-only XMUP service over USART1.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_SERVICE_H
#define XMAS_UPLOAD_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize read-only XMUP framing, commands, and USART1.
 * Eeprom_InitReadOnly() must have installed the global read transport first.
 */
bool UploadService_Init(void);

/**
 * @brief Advance TX, consume at most 64 RX bytes, and perform at most one
 * command-layer storage operation.
 * @param nowMs (uint32_t) Current wrapping millisecond tick.
 */
void UploadService_Process(uint32_t nowMs);

/** @brief Return accumulated transport-error flags for diagnostics. */
uint32_t UploadService_GetTransportErrors(void);

#endif
