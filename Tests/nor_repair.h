/*
 * Simulator-only recovery of an interrupted final commit.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_TEST_NOR_REPAIR_H
#define XMAS_TEST_NOR_REPAIR_H

#include "nor_install.h"

#if !defined(NOR_REPAIR_SIM) || defined(__arm__) || defined(__thumb__)
#error "NOR repair is a host simulation only"
#endif

/* Experimental XMUP types, not part of the production protocol. */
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
 * @param image Immutable active cache copy, retained through verification.
 * @param transfer Exclusive transport retained through verification.
 * @param nowMs Current millisecond tick.
 */
void NorRepair_Start(ScenarioSlotChoice_TypeDef active, const uint8_t *image,
                     W25Q64Transfer_TypeDef transfer, uint32_t nowMs);

/**
 * @brief Advance one read step before offering a backup.
 * @param nowMs Current millisecond tick.
 * @retval W25Q64_DONE Only for a verified active and uncommitted next record.
 */
W25Q64Result_TypeDef NorRepair_Scan(uint32_t nowMs);

/**
 * @brief Borrow the immutable inactive sector after a successful scan.
 * @retval Pointer to 4096 bytes valid until the next start.
 */
const uint8_t *NorRepair_Backup(void);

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

#endif
