/*
 * Portable scenario upload protocol framing.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>
#include "upload_protocol.h"

static const uint8_t uploadProtocol_Magic[UPLOAD_PROTOCOL_MAGIC_SIZE] = {
    0x58U, 0x4DU, 0x55U, 0x50U
};

static uint32_t uploadProtocol_UpdateCrc(uint32_t crc, uint8_t byte)
{
    uint8_t bit;

    crc ^= byte;
    for (bit = 0U; bit < 8U; ++bit) {
        crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? 0xEDB88320UL : 0U);
    }
    return crc;
}

static void uploadProtocol_ResetStream(UploadProtocolParser_TypeDef *parser)
{
    parser->payloadReceived = 0U;
    parser->runningCrc = 0xFFFFFFFFUL;
    parser->receivedCrc = 0U;
    parser->magicMatched = 0U;
    parser->crcReceived = 0U;
    parser->state = UPLOAD_PROTOCOL_STATE_MAGIC;
}

static void uploadProtocol_StartFrame(UploadProtocolParser_TypeDef *parser)
{
    parser->payloadLength = 0U;
    parser->payloadReceived = 0U;
    parser->runningCrc = 0xFFFFFFFFUL;
    parser->receivedCrc = 0U;
    parser->crcReceived = 0U;
    parser->state = UPLOAD_PROTOCOL_STATE_VERSION;
}

void UploadProtocolParser_Init(UploadProtocolParser_TypeDef *parser)
{
    if (parser == NULL) {
        return;
    }
    memset(parser, 0, sizeof(*parser));
    uploadProtocol_ResetStream(parser);
}

UploadProtocolParseResult_TypeDef UploadProtocolParser_Consume(
    UploadProtocolParser_TypeDef *parser, uint8_t byte)
{
    if (parser == NULL) {
        return UPLOAD_PROTOCOL_PARSE_INVALID_ARGUMENT;
    }
    if (parser->state == UPLOAD_PROTOCOL_STATE_FRAME_READY) {
        return UPLOAD_PROTOCOL_PARSE_FRAME_PENDING;
    }

    switch (parser->state) {
    case UPLOAD_PROTOCOL_STATE_MAGIC:
        if (byte == uploadProtocol_Magic[parser->magicMatched]) {
            ++parser->magicMatched;
            if (parser->magicMatched == UPLOAD_PROTOCOL_MAGIC_SIZE) {
                uploadProtocol_StartFrame(parser);
            }
        } else {
            parser->magicMatched = byte == uploadProtocol_Magic[0] ? 1U : 0U;
        }
        break;

    case UPLOAD_PROTOCOL_STATE_VERSION:
        if (byte != UPLOAD_PROTOCOL_VERSION) {
            uploadProtocol_ResetStream(parser);
            return UPLOAD_PROTOCOL_PARSE_VERSION_ERROR;
        }
        parser->runningCrc = uploadProtocol_UpdateCrc(parser->runningCrc, byte);
        parser->state = UPLOAD_PROTOCOL_STATE_TYPE;
        break;

    case UPLOAD_PROTOCOL_STATE_TYPE:
        parser->type = byte;
        parser->runningCrc = uploadProtocol_UpdateCrc(parser->runningCrc, byte);
        parser->state = UPLOAD_PROTOCOL_STATE_SEQUENCE;
        break;

    case UPLOAD_PROTOCOL_STATE_SEQUENCE:
        parser->sequence = byte;
        parser->runningCrc = uploadProtocol_UpdateCrc(parser->runningCrc, byte);
        parser->state = UPLOAD_PROTOCOL_STATE_LENGTH_LOW;
        break;

    case UPLOAD_PROTOCOL_STATE_LENGTH_LOW:
        parser->payloadLength = byte;
        parser->runningCrc = uploadProtocol_UpdateCrc(parser->runningCrc, byte);
        parser->state = UPLOAD_PROTOCOL_STATE_LENGTH_HIGH;
        break;

    case UPLOAD_PROTOCOL_STATE_LENGTH_HIGH:
        parser->payloadLength |= (uint16_t)byte << 8U;
        parser->runningCrc = uploadProtocol_UpdateCrc(parser->runningCrc, byte);
        if (parser->payloadLength > UPLOAD_PROTOCOL_MAX_PAYLOAD) {
            uploadProtocol_ResetStream(parser);
            return UPLOAD_PROTOCOL_PARSE_LENGTH_ERROR;
        }
        parser->state = parser->payloadLength == 0U
            ? UPLOAD_PROTOCOL_STATE_CRC : UPLOAD_PROTOCOL_STATE_PAYLOAD;
        break;

    case UPLOAD_PROTOCOL_STATE_PAYLOAD:
        parser->payload[parser->payloadReceived++] = byte;
        parser->runningCrc = uploadProtocol_UpdateCrc(parser->runningCrc, byte);
        if (parser->payloadReceived == parser->payloadLength) {
            parser->state = UPLOAD_PROTOCOL_STATE_CRC;
        }
        break;

    case UPLOAD_PROTOCOL_STATE_CRC:
        parser->receivedCrc |= (uint32_t)byte << (parser->crcReceived * 8U);
        ++parser->crcReceived;
        if (parser->crcReceived == UPLOAD_PROTOCOL_CRC_SIZE) {
            uint32_t calculated = parser->runningCrc ^ 0xFFFFFFFFUL;
            uint32_t received = parser->receivedCrc;

            if (calculated == received) {
                parser->state = UPLOAD_PROTOCOL_STATE_FRAME_READY;
                return UPLOAD_PROTOCOL_PARSE_FRAME_READY;
            }
            uploadProtocol_ResetStream(parser);
            return UPLOAD_PROTOCOL_PARSE_CRC_ERROR;
        }
        break;

    default:
        uploadProtocol_ResetStream(parser);
        return UPLOAD_PROTOCOL_PARSE_LENGTH_ERROR;
    }

    return UPLOAD_PROTOCOL_PARSE_NONE;
}

bool UploadProtocolParser_Release(UploadProtocolParser_TypeDef *parser)
{
    if (parser == NULL
        || parser->state != UPLOAD_PROTOCOL_STATE_FRAME_READY) {
        return false;
    }
    uploadProtocol_ResetStream(parser);
    return true;
}

size_t UploadProtocol_Encode(uint8_t *output, size_t outputCapacity,
                             uint8_t type, uint8_t sequence,
                             const uint8_t *payload, uint16_t payloadLength)
{
    size_t frameLength = UPLOAD_PROTOCOL_HEADER_SIZE + payloadLength
        + UPLOAD_PROTOCOL_CRC_SIZE;
    uint32_t crc = 0xFFFFFFFFUL;
    uint16_t index;
    size_t crcOffset;

    if (output == NULL || payloadLength > UPLOAD_PROTOCOL_MAX_PAYLOAD
        || (payloadLength != 0U && payload == NULL)
        || outputCapacity < frameLength) {
        return 0U;
    }

    memcpy(output, uploadProtocol_Magic, UPLOAD_PROTOCOL_MAGIC_SIZE);
    output[4] = UPLOAD_PROTOCOL_VERSION;
    output[5] = type;
    output[6] = sequence;
    output[7] = (uint8_t)payloadLength;
    output[8] = (uint8_t)(payloadLength >> 8U);
    for (index = 4U; index < UPLOAD_PROTOCOL_HEADER_SIZE; ++index) {
        crc = uploadProtocol_UpdateCrc(crc, output[index]);
    }
    if (payloadLength != 0U) {
        memcpy(&output[UPLOAD_PROTOCOL_HEADER_SIZE], payload, payloadLength);
        for (index = 0U; index < payloadLength; ++index) {
            crc = uploadProtocol_UpdateCrc(crc, payload[index]);
        }
    }
    crc ^= 0xFFFFFFFFUL;
    crcOffset = UPLOAD_PROTOCOL_HEADER_SIZE + payloadLength;
    output[crcOffset] = (uint8_t)crc;
    output[crcOffset + 1U] = (uint8_t)(crc >> 8U);
    output[crcOffset + 2U] = (uint8_t)(crc >> 16U);
    output[crcOffset + 3U] = (uint8_t)(crc >> 24U);
    return frameLength;
}
