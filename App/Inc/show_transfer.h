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
