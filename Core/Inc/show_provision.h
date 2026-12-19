/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_PROVISION_H
#define XMAS_SHOW_PROVISION_H
#include "upload_protocol.h"
#include "w25q64.h"

#define SHOW_PROVISION_CAP 0x40U

/** @brief True only while a fresh first-use attempt is available. */
bool ShowProvision_IsAvailable(void);
/** @brief Identify the stable library view, zero after an uncertain operation. */
uint32_t ShowProvision_GetView(void);
/** @brief Abort on serial error, never replay a pending mutation. */
void ShowProvision_Abort(void);
/** @brief Service one step after playback, application task only.
 * @param nowMs Tick in milliseconds.
 * @param request Latched request until reply or NULL for expiry processing.
 * @param reply Required separate output with space for a 33-byte payload and framing.
 * @retval Encoded length or zero while idle or pending.
 */
size_t ShowProvision_Process(uint32_t nowMs, const UploadProtocolParser_TypeDef *request,
                             uint8_t *reply);
/** @brief Borrow the sole authorized frame, only during confirmed maintenance.
 * @retval In-place SPI frame or NULL. No caller-supplied physical address.
 */
W25Q64Frame_TypeDef *ShowProvision_GetFrame(void);
/** @brief True only after exact uncommitted pair verification. */
bool ShowProvision_CanCommit(void);
#endif
