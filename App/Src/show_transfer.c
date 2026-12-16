/* Host-only XMUP RAM staging, independent of legacy storage transactions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_transfer.h"
#include "show_bank_playback.h"
#include <string.h>

enum { BEGIN = 0x20, DATA, FINISH, CANCEL };
enum { UNSUPPORTED = 1, LENGTH, STATE, IMAGE, NONCE, SESSION,
       COVERAGE = 11, CHECKSUM, LOST };
static enum { IDLE, RECEIVING, CHECKING, STAGED } phase;
static uint32_t lastEpoch, connection, serial, owner, startedMs, progressMs;
static uint8_t key[9], manifest[6];
static uint16_t nextOffset;

/** @brief Decode an unaligned wire word. */
static uint32_t showTransfer_Read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
           | ((uint32_t)p[3] << 24);
}

/** @brief Serialize an identity component least significant byte first. */
static void showTransfer_Write32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

/** @brief Invalidate the current key without recycling the serial. */
static void showTransfer_Drop(void)
{
    if (phase != IDLE) ShowLibrary_ReleaseStage();
    phase = IDLE;
}

bool ShowTransfer_Connect(uint32_t epoch)
{
    showTransfer_Drop();
    connection = 0U;
    if (epoch <= lastEpoch) return false;
    lastEpoch = connection = epoch;
    serial = 0U;
    return true;
}

/** @brief Accept one command. Success payloads are constructed only after checks. */
static uint8_t showTransfer_Request(const UploadProtocolParser_TypeDef *frame, uint32_t nowMs,
                                    uint8_t *out, uint16_t *size)
{
    const uint8_t *p = frame->payload;
    uint16_t length = frame->payloadLength;
    uint8_t type = frame->type;
    if (type == UPLOAD_PROTOCOL_TYPE_GET_INFO) {
        static const uint8_t info[] = {1, 8, 8, 2, 0, 2, 0, 0};
        if (length) return LENGTH;
        memcpy(out, info, sizeof(info));
        *size = sizeof(info);
        return 0;
    }
    if (type == BEGIN) {
        if (length != 15 || (p[9] | ((uint16_t)p[10] << 8)) != SHOW_IMAGE_CAPACITY)
            return LENGTH;
        if (!showTransfer_Read32(p) && !showTransfer_Read32(p + 4)) return NONCE;
        if (!p[8] || p[8] > SHOW_BANK_SHOW_COUNT || phase != IDLE || serial == UINT32_MAX)
            return STATE;
        owner = ShowLibrary_ReserveStage();
        if (!owner) return STATE;
        phase = RECEIVING;
        startedMs = progressMs = nowMs;
        nextOffset = 0;
        showTransfer_Write32(key, ++serial);
        showTransfer_Write32(key + 4, connection);
        key[8] = p[8];
        memcpy(manifest, p + 9, sizeof(manifest));
        memcpy(out, p, 8);
        memcpy(out + 8, key, sizeof(key));
        *size = 17;
        return 0;
    }
    if (type < DATA || type > CANCEL) return UNSUPPORTED;
    if ((type == DATA && (length < 12 || length > 267))
        || (type == FINISH && length != 15) || (type == CANCEL && length != 9)) return LENGTH;
    if (phase == IDLE || memcmp(p, key, sizeof(key))) return SESSION;
    memcpy(out, key, sizeof(key));
    if (type == CANCEL) {
        showTransfer_Drop();
        *size = sizeof(key);
        return 0;
    }
    if (phase != RECEIVING) return STATE;
    if (type == DATA) {
        uint16_t offset = p[9] | ((uint16_t)p[10] << 8);
        if (offset != nextOffset || !ShowBank_AppendStage(offset, p + 11, length - 11))
            return COVERAGE;
        nextOffset = (uint16_t)(offset + length - 11U);
        progressMs = nowMs;
        out[9] = (uint8_t)nextOffset;
        out[10] = (uint8_t)(nextOffset >> 8);
        *size = 11;
        return 0;
    }
    if (memcmp(p + 9, manifest, 2)) return LENGTH;
    if (memcmp(p + 11, manifest + 2, 4)) return CHECKSUM;
    if (nextOffset != SHOW_IMAGE_CAPACITY || !ShowBank_IsStageFull()) return COVERAGE;
    phase = CHECKING;
    return 0;
}

size_t ShowTransfer_Process(uint32_t nowMs, const UploadProtocolParser_TypeDef *frame,
                            uint8_t *reply)
{
    uint8_t out[17];
    uint16_t size = 0;
    uint8_t error = 0;
    if (!connection) return 0;
    if (phase != IDLE && (!ShowLibrary_HasStage(owner) || nowMs - startedMs >= 10000U
        || (phase == RECEIVING && nowMs - progressMs >= 1000U))) {
        if (phase == CHECKING) error = LOST;
        showTransfer_Drop();
    }
    if (!frame) return 0;
    if (!error && phase == CHECKING) {
        bool mismatch;
        ShowImageResult_TypeDef result = ShowBank_CheckStage(nowMs,
            showTransfer_Read32(manifest + 2), &mismatch);
        if (result == SHOW_IMAGE_PENDING) return 0;
        if (result != SHOW_IMAGE_READY) {
            error = mismatch ? CHECKSUM : IMAGE;
            showTransfer_Drop();
        } else {
            phase = STAGED;
            memcpy(out, key, sizeof(key));
            memcpy(out + sizeof(key), manifest, sizeof(manifest));
            size = 15;
        }
    } else if (!error) {
        error = showTransfer_Request(frame, nowMs, out, &size);
        if (phase == CHECKING) return 0;
    }
    if (error) {
        out[0] = error;
        out[1] = frame->type;
        size = 2;
    }
    return UploadProtocol_Encode(reply, UPLOAD_PROTOCOL_MAX_FRAME_SIZE,
        error ? UPLOAD_PROTOCOL_TYPE_ERROR : frame->type | 0x80U, frame->sequence, out, size);
}
