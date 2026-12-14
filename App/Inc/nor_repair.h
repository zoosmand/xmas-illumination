/*
 * Opt-in recovery of an interrupted final commit.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_REPAIR_H
#define XMAS_NOR_REPAIR_H

#include "nor_install.h"

#if !defined(NOR_REPAIR_PROFILE) || defined(NOR_FIRST_INSTALL)
#error "NOR repair requires the recovery profile without provisioning"
#endif

/* Recovery-only XMUP requests and responses. */
#define NOR_REPAIR_BEGIN 0x70U
#define NOR_REPAIR_READ 0x71U
#define NOR_REPAIR_CONFIRM 0x72U
#define NOR_REPAIR_READY 0xF0U
#define NOR_REPAIR_PAGE 0xF1U
#define NOR_REPAIR_PAGE_SIZE 256U
#define NOR_REPAIR_PAGES (SCENARIO_SLOT_SECTOR_SIZE / NOR_REPAIR_PAGE_SIZE)

/**
 * @brief Start the exclusive read-only scan of both sectors in the application task.
 * @param active Unambiguous A or B loader choice.
 * @param cached Immutable loader image, retained through verification.
 * @param keep Exclusive 512-byte active snapshot, retained through reload.
 * @param peer Separate 512-byte inactive snapshot, retained through verification.
 * @param transfer Exclusive transport retained through verification.
 * @param nowMs Current millisecond tick.
 */
void NorRepair_Start(ScenarioSlotChoice_TypeDef active, const uint8_t *cached,
                     uint8_t *keep, uint8_t *peer,
                     W25Q64Transfer_TypeDef transfer, uint32_t nowMs);

/**
 * @brief Advance one read step before offering a backup.
 * @param nowMs Current millisecond tick.
 * @retval W25Q64_DONE Only for a verified active and uncommitted next record.
 */
W25Q64Result_TypeDef NorRepair_Scan(uint32_t nowMs);

/**
 * @brief Reconstruct one exact raw page after a successful scan.
 * @param page Zero-based page number in the inactive sector.
 * @param output Destination for NOR_REPAIR_PAGE_SIZE bytes.
 * @retval false Invalid page, destination or state; nothing copied.
 */
bool NorRepair_CopyPage(uint8_t page, uint8_t *output);

/** @brief Return the captured inactive sector CRC for confirmation in READY. */
uint32_t NorRepair_BackupCrc(void);

/**
 * @brief Begin a fresh byte comparison only after confirmation and stopped black.
 * @param nowMs Current millisecond tick.
 */
void NorRepair_Recheck(uint32_t nowMs);

/**
 * @brief Advance recheck, one erase, verification or bounded writer recovery.
 * @param nowMs Current millisecond tick.
 * @retval NOR_INSTALL_VERIFIED Only after erase and full post-erase audit.
 */
NorInstallResult_TypeDef NorRepair_Process(uint32_t nowMs);

/** @brief Return the rechecked inactive base only during the writer erase step, else zero. */
uint32_t NorRepair_EraseTarget(void);

/** @brief True only while recovering the writer after an uncertain operation. */
bool NorRepair_IsCleaningUp(void);

#endif
