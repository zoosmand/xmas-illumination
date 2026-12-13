/*
 * Storage-free RET6 XMUP profile. No storage callbacks or updater state.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "xmup_control.h"
#include "scenario_ws2812.h"
#include "upload_command.h"
#include "upload_usart1.h"

#define XMUP_RX_BUDGET 64U
#define XMUP_GAP_MS 20U
#define XMUP_TX_TIMEOUT_MS 20U

static UploadProtocolParser_TypeDef parser;
static uint8_t reply[UPLOAD_PROTOCOL_HEADER_SIZE + UPLOAD_COMMAND_STATUS_SIZE
                     + UPLOAD_PROTOCOL_CRC_SIZE];
static uint16_t replyLength;
static uint16_t replyOffset;
static uint32_t replyStartMs;
static uint32_t lastByteMs;
static volatile uint32_t transportErrors;
static volatile uint32_t txTimeouts;

_Static_assert(sizeof(reply) < UPLOAD_USART1_TX_BUFFER_SIZE,
               "Control reply must fit in an idle TX queue");

/** @brief Encode one response before releasing the validated request. */
static void xmupControl_Handle(uint32_t nowMs)
{
    static const uint8_t info[] = {
        UPLOAD_PROTOCOL_VERSION, UPLOAD_PROTOCOL_CAP_NEXT_SCENARIO,
        (uint8_t)UPLOAD_PROTOCOL_MAX_PAYLOAD, (uint8_t)(UPLOAD_PROTOCOL_MAX_PAYLOAD >> 8U),
        (uint8_t)SCENARIO_IMAGE_CAPACITY, (uint8_t)(SCENARIO_IMAGE_CAPACITY >> 8U), 0U, 0U
    };
    static const uint8_t idle[UPLOAD_COMMAND_STATUS_SIZE] = {UPLOAD_COMMAND_STATE_IDLE};
    uint8_t error[] = {UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE, parser.type};
    const uint8_t *payload = error;
    uint16_t length = sizeof(error);
    uint8_t type = UPLOAD_PROTOCOL_TYPE_ERROR;

    switch (parser.type) {
    case UPLOAD_PROTOCOL_TYPE_GET_INFO:
    case UPLOAD_PROTOCOL_TYPE_GET_STATUS:
    case UPLOAD_PROTOCOL_TYPE_NEXT_SCENARIO:
        if (parser.payloadLength != 0U) {
            error[0] = UPLOAD_COMMAND_ERROR_INVALID_LENGTH;
        } else if (parser.type == UPLOAD_PROTOCOL_TYPE_GET_INFO) {
            type = UPLOAD_PROTOCOL_TYPE_INFO;
            payload = info;
            length = sizeof(info);
        } else if (parser.type == UPLOAD_PROTOCOL_TYPE_GET_STATUS) {
            type = UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS;
            payload = idle;
            length = sizeof(idle);
        } else if (ScenarioWs2812_RequestNext(nowMs)) {
            type = UPLOAD_PROTOCOL_TYPE_ACK;
            payload = &parser.type;
            length = 1U;
        } else {
            error[0] = UPLOAD_COMMAND_ERROR_INVALID_STATE;
        }
        break;
    case UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE:
    case UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP:
        error[0] = UPLOAD_COMMAND_ERROR_UPDATE_DISABLED;
        break;
    default:
        break;
    }
    replyLength = (uint16_t)UploadProtocol_Encode(reply, sizeof(reply), type,
        parser.sequence, payload, length);
    replyOffset = 0U;
    replyStartMs = nowMs;
    (void)UploadProtocolParser_Release(&parser);
}

bool XmupControl_Init(void)
{
    UploadProtocolParser_Init(&parser);
    replyLength = 0U;
    transportErrors = 0U;
    txTimeouts = 0U;
    return UploadUsart1_Init();
}

bool XmupControl_Process(uint32_t nowMs)
{
    uint32_t errors = UploadUsart1_TakeErrors();
    uint8_t byte;
    uint16_t consumed = 0U;

    if (errors != 0U) {
        transportErrors |= errors;
        UploadProtocolParser_Init(&parser);
    }
    if (replyLength == 0U) {
        while (consumed < XMUP_RX_BUDGET && UploadUsart1_ReadByte(&byte)) {
            ++consumed;
            lastByteMs = nowMs;
            if (UploadProtocolParser_Consume(&parser, byte) == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
                xmupControl_Handle(nowMs);
                break;
            }
        }
        /* Never expire a frame while its continuation is already buffered. */
        if (consumed == 0U && (parser.state != UPLOAD_PROTOCOL_STATE_MAGIC
                               || parser.magicMatched != 0U)
            && (uint32_t)(nowMs - lastByteMs) >= XMUP_GAP_MS) {
            UploadProtocolParser_Init(&parser);
        }
    }
    if (replyLength != 0U) {
        if ((uint32_t)(nowMs - replyStartMs) >= XMUP_TX_TIMEOUT_MS) {
            ++txTimeouts;
            replyLength = 0U;
        } else if (UploadUsart1_IsTxIdle()) {
            uint16_t remaining = (uint16_t)(replyLength - replyOffset);
            replyOffset = (uint16_t)(replyOffset
                          + UploadUsart1_Write(&reply[replyOffset], remaining));
            if (replyOffset == replyLength) {
                replyLength = 0U;
            }
        }
        return replyLength == 0U;
    }
    return consumed == XMUP_RX_BUDGET;
}
