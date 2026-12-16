/* Host-only XMUP RAM staging model. See docs/show-transfer.md.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_TRANSFER_H
#define XMAS_SHOW_TRANSFER_H

#include "upload_protocol.h"

/** @brief Drop any session on disconnect; single library owner only.
 * @param epoch Fresh increasing connection epoch, zero to disconnect.
 *              Never reuse across resets. Reset framing separately.
 * @retval true if a new connection was accepted.
 */
bool ShowTransfer_Connect(uint32_t epoch);

/** @brief Reserve a transfer after the simulator's installation audit.
 * @param p BEGIN payload (required).
 * @param length Payload bytes.
 * @param nowMs Service time in ms.
 * @param out Required 17-byte nonce and key receipt.
 * @retval Protocol error or zero.
 */
uint8_t ShowTransfer_Begin(const uint8_t *p, uint16_t length, uint32_t nowMs, uint8_t *out);

/** @brief Borrow validated bytes after servicing this tick, single owner only.
 * @param session Required nine-byte session identity.
 * @retval NULL unless staged; never retain across service calls or release.
 */
const uint8_t *ShowTransfer_GetStage(const uint8_t *session);

/** @brief Invalidate the current transfer and release its reservation. */
void ShowTransfer_End(void);

/** @brief Service once after ShowLibrary_Process, including while RX is idle.
 *         No I/O. Keep FINISH latched unchanged until the delayed response.
 * @param nowMs Current millisecond tick, wrap permitted.
 * @param frame Latched XMUP parser or NULL when idle.
 * @param reply Required separate buffer of UPLOAD_PROTOCOL_MAX_FRAME_SIZE bytes.
 * @retval Encoded response length (release frame), zero if idle or pending.
 */
size_t ShowTransfer_Process(uint32_t nowMs, const UploadProtocolParser_TypeDef *frame,
                            uint8_t *reply);

#endif
