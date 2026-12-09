/*
 * Portable scenario upload protocol framing.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_PROTOCOL_H
#define XMAS_UPLOAD_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define UPLOAD_PROTOCOL_VERSION          1U
#define UPLOAD_PROTOCOL_MAX_PAYLOAD      512U
#define UPLOAD_PROTOCOL_MAGIC_SIZE       4U
#define UPLOAD_PROTOCOL_HEADER_SIZE      9U
#define UPLOAD_PROTOCOL_CRC_SIZE         4U
#define UPLOAD_PROTOCOL_MAX_FRAME_SIZE   525U

/** @brief Version-1 request and response frame types. */
typedef enum
{
    UPLOAD_PROTOCOL_TYPE_GET_INFO = 0x01,
    UPLOAD_PROTOCOL_TYPE_READ_IMAGE = 0x02,
    UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE = 0x03,
    UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP = 0x04,
    UPLOAD_PROTOCOL_TYPE_GET_STATUS = 0x05,
    UPLOAD_PROTOCOL_TYPE_ABORT = 0x06,
    UPLOAD_PROTOCOL_TYPE_INFO = 0x81,
    UPLOAD_PROTOCOL_TYPE_IMAGE = 0x82,
    UPLOAD_PROTOCOL_TYPE_BACKUP_READY = 0x83,
    UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS = 0x84,
    UPLOAD_PROTOCOL_TYPE_ACK = 0x85,
    UPLOAD_PROTOCOL_TYPE_ERROR = 0xFF
} UploadProtocolType_TypeDef;

/** @brief Result of consuming one input byte. */
typedef enum
{
    UPLOAD_PROTOCOL_PARSE_NONE = 0,
    UPLOAD_PROTOCOL_PARSE_FRAME_READY,
    UPLOAD_PROTOCOL_PARSE_CRC_ERROR,
    UPLOAD_PROTOCOL_PARSE_VERSION_ERROR,
    UPLOAD_PROTOCOL_PARSE_LENGTH_ERROR
} UploadProtocolParseResult_TypeDef;

/** @brief Internal parser phase. */
typedef enum
{
    UPLOAD_PROTOCOL_STATE_MAGIC = 0,
    UPLOAD_PROTOCOL_STATE_VERSION,
    UPLOAD_PROTOCOL_STATE_TYPE,
    UPLOAD_PROTOCOL_STATE_SEQUENCE,
    UPLOAD_PROTOCOL_STATE_LENGTH_LOW,
    UPLOAD_PROTOCOL_STATE_LENGTH_HIGH,
    UPLOAD_PROTOCOL_STATE_PAYLOAD,
    UPLOAD_PROTOCOL_STATE_CRC
} UploadProtocolParserState_TypeDef;

/**
 * @brief Fixed-allocation byte-stream parser and last completed frame.
 * @param payload (uint8_t[512]) Payload retained until the next complete frame.
 * @param payloadLength (uint16_t) Declared and received payload length.
 * @param payloadReceived (uint16_t) Payload bytes received in the current frame.
 * @param runningCrc (uint32_t) Reflected CRC state before final XOR.
 * @param receivedCrc (uint32_t) Little-endian CRC bytes accumulated from input.
 * @param type (uint8_t) Last/current frame type.
 * @param sequence (uint8_t) Last/current request correlation value.
 * @param magicMatched (uint8_t) Consecutive magic bytes currently matched.
 * @param crcReceived (uint8_t) CRC bytes currently received.
 * @param state (UploadProtocolParserState_TypeDef) Current parsing phase.
 */
typedef struct
{
    uint8_t payload[UPLOAD_PROTOCOL_MAX_PAYLOAD];
    uint16_t payloadLength;
    uint16_t payloadReceived;
    uint32_t runningCrc;
    uint32_t receivedCrc;
    uint8_t type;
    uint8_t sequence;
    uint8_t magicMatched;
    uint8_t crcReceived;
    UploadProtocolParserState_TypeDef state;
} UploadProtocolParser_TypeDef;

/**
 * @brief Reset a parser to bounded magic search.
 * @param parser (UploadProtocolParser_TypeDef*) Caller-owned parser.
 */
void UploadProtocolParser_Init(UploadProtocolParser_TypeDef *parser);

/**
 * @brief Consume exactly one stream byte.
 *
 * On FRAME_READY, type, sequence, payloadLength, and payload contain the frame.
 * The parser has already returned to magic search and may consume the next
 * back-to-back frame on the following call.
 *
 * @param parser (UploadProtocolParser_TypeDef*) Initialized parser.
 * @param byte (uint8_t) Next UART byte.
 * @retval (UploadProtocolParseResult_TypeDef) Incremental parse result.
 */
UploadProtocolParseResult_TypeDef UploadProtocolParser_Consume(
    UploadProtocolParser_TypeDef *parser, uint8_t byte);

/**
 * @brief Encode one complete frame into caller-owned storage.
 * @param output (uint8_t*) Destination buffer.
 * @param outputCapacity (size_t) Accessible destination size.
 * @param type (uint8_t) Request or response type.
 * @param sequence (uint8_t) Correlation value copied by responses.
 * @param payload (const uint8_t*) Payload, NULL only when length is zero.
 * @param payloadLength (uint16_t) Payload size, zero through 512.
 * @retval (size_t) Encoded frame size, or zero for invalid arguments/capacity.
 */
size_t UploadProtocol_Encode(uint8_t *output, size_t outputCapacity,
                             uint8_t type, uint8_t sequence,
                             const uint8_t *payload, uint16_t payloadLength);

#endif
