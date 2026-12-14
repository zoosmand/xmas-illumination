/*
 * Commit-last scenario installation under exclusive maintenance ownership.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_INSTALL_H
#define XMAS_NOR_INSTALL_H

#include "nor_audit.h"

typedef enum
{
    NOR_INSTALL_PENDING,
    NOR_INSTALL_VERIFIED,
    NOR_INSTALL_FAILED,
    NOR_INSTALL_LOCKED
} NorInstallResult_TypeDef;

/**
 * @brief Start a confirmed installation after black hold, with no loader activity.
 * @param previous Successful pre-confirmation audit retained until terminal.
 * @param backup Confirmed immutable 512-byte logical backup.
 * @param source Validated immutable 512-byte replacement.
 * @param adapter Exclusive SPI transport, retained until terminal.
 * @param nowMs Current millisecond tick.
 */
void NorInstall_Start(const NorAudit_TypeDef *previous, const uint8_t *backup,
                      const uint8_t *source, W25Q64Transfer_TypeDef adapter, uint32_t nowMs);

/**
 * @brief Advance one bounded step until terminal. Never retry a mutation.
 * @param nowMs Current millisecond tick.
 * @retval LOCKED forbids any storage access; other terminal results require rescan.
 */
NorInstallResult_TypeDef NorInstall_Process(uint32_t nowMs);

#endif
