/*
 * W25Q64 read-only SPI1 transport for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_SPI1_H
#define XMAS_NOR_SPI1_H

#include "w25q64.h"

/** @brief Configure dedicated SPI1 for read-only boot discovery, task only. */
void NorSpi1_Init(void);

/**
 * @brief Spend one of 16 extra application passes per tick for pending RX.
 * @param nowMs Current millisecond tick, wrap permitted.
 * @retval true to run another full pass instead of sleeping. Task only;
 *         call at most once per pass when otherwise ready to sleep.
 */
bool NorSpi1_RequestPass(uint32_t nowMs);

/**
 * @brief Service one received and one transmitted byte without waiting.
 * @param frame Same in-place read frame until done, or NULL to abort.
 * @retval Pending, done, or I/O error with CS released.
 */
W25Q64Result_TypeDef NorSpi1_Transfer(W25Q64Frame_TypeDef *frame);

#ifdef NOR_SHOW_PROVISION
/** @brief Compare one staged image chunk against the fixed plan before WREN.
 * @param position Image offset, aligned to 32 bytes.
 * @param bytes Required 32-byte candidate chunk.
 * @retval True if equal, including erased padding.
 */
bool NorSpi1_MatchesPlan(unsigned position, const uint8_t *bytes);

/** @brief Advance only the private show provisioner's current frame, task only.
 * @retval Pending, done, or terminal I/O error.
 */
W25Q64Result_TypeDef NorSpi1_ShowTransfer(void);
#endif

#ifdef NOR_UPDATE_PROFILE
/** @brief Exclusive task-owned FV transport for NorUpload after discovery.
 * @param frame Stable in-place request until completion, or NULL to abort.
 * @retval Pending, done or error. Mutations restricted to the inactive slot.
 */
W25Q64Result_TypeDef NorSpi1_UpdateTransfer(W25Q64Frame_TypeDef *frame);
#ifdef NOR_FIRST_INSTALL
/** @brief Report explicit first-install permission; absent in replacement builds. */
bool NorSpi1_FirstInstall(void);
#endif
#endif

#endif
