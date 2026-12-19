/*
 * RET6 XMUP transport. Control-only unless the FV update profile is selected.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "xmup_control.h"
#include "scenario_ws2812.h"
#include "upload_command.h"
#include "upload_usart1.h"

#ifdef NOR_UPDATE_PROFILE
#include "nor_upload.h"
#include "nor_loader.h"
#include "nor_spi1.h"
#include "xmup_epoch.h"
#include "ws2812.h"
#endif

#ifdef NOR_LIBRARY_PROFILE
#include "show_control.h"
#ifdef NOR_SHOW_PROVISION
#include "show_provision.h"
#include "xmup_epoch.h"
static bool provisionPending;
_Static_assert(SHOW_CONTROL_STATUS_SIZE >= 33U, "provisioning reply must fit");
#endif
#include "show_library.h"
#define XMUP_RESPONSE_SIZE SHOW_CONTROL_STATUS_SIZE
_Static_assert(XMUP_RESPONSE_SIZE >= UPLOAD_COMMAND_STATUS_SIZE, "legacy STATUS must fit");
#else
#define XMUP_RESPONSE_SIZE UPLOAD_COMMAND_STATUS_SIZE
#endif

#define XMUP_RX_BUDGET 64U
#define XMUP_GAP_MS 20U
#define XMUP_TX_TIMEOUT_MS 20U

#define XMUP_CONTROL_FRAME (UPLOAD_PROTOCOL_HEADER_SIZE + XMUP_RESPONSE_SIZE \
                            + UPLOAD_PROTOCOL_CRC_SIZE)

static UploadProtocolParser_TypeDef parser;
#ifdef NOR_UPDATE_PROFILE
/* During BACKING_UP only one small control response can precede the
 * asynchronous STAGE result. Always copy borrowed payloads immediately. */
static uint8_t reply[XMUP_CONTROL_FRAME + UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
static bool loading;
static bool attachPending;
static bool ownsPlayback;
#else
static uint8_t reply[XMUP_CONTROL_FRAME];
#endif
static uint16_t replyLength;
static uint16_t replyOffset;
static uint32_t replyStartMs;
static uint32_t lastByteMs;
static volatile uint32_t transportErrors;
static volatile uint32_t txTimeouts;

#ifdef NOR_UPDATE_PROFILE
bool XmupControl_ServiceBoard(uint32_t nowMs, bool serialReady)
{
    if (!ownsPlayback) {
        ScenarioWs2812_ProcessPlayback(nowMs);
    }
    bool moreWork = serialReady && XmupControl_Process(nowMs);
    if (loading && NorLoader_Process(nowMs, NorSpi1_Transfer)) {
        loading = false;
        ScenarioWs2812_SelectSource(NorLoader_GetImage());
        attachPending = true;
    }
    /* A queued serial continuation already guarantees a pass. */
    return moreWork || NorSpi1_RequestPass(nowMs);
}

/** @brief Append one response. No further RX dispatch until the buffer drains. */
static void xmupControl_Append(const UploadCommandResponse_TypeDef *response, uint32_t nowMs)
{
    if (replyLength == 0U) {
        replyOffset = 0U;
        replyStartMs = nowMs;
    }
    size_t size = UploadProtocol_Encode(reply + replyLength, sizeof(reply) - replyLength,
        response->type, response->sequence, response->payload, response->payloadLength);
    replyLength += (uint16_t)size;
}

/** @brief Bind one boot epoch, never reseed after ABORT or a transport error. */
static void xmupControl_Attach(uint32_t nowMs)
{
    bool first = false;
#ifdef NOR_FIRST_INSTALL
    first = NorSpi1_FirstInstall();
#endif
    attachPending = false;
    ownsPlayback = NorUpload_Init(ScenarioWs2812_GetPlayer(), NorSpi1_UpdateTransfer,
                                 XmupEpoch_Seed(nowMs), first, WS2812_GetTransferErrorCount());
}
#else
_Static_assert(sizeof(reply) < UPLOAD_USART1_TX_BUFFER_SIZE,
               "Control reply must fit in an idle TX queue");
#endif

/** @brief Encode one response before releasing the validated request. */
static void xmupControl_Handle(uint32_t nowMs)
{
#ifdef NOR_UPDATE_PROFILE
    if (attachPending) {
        xmupControl_Attach(nowMs);
    }
    if (ownsPlayback) {
        UploadCommandResponse_TypeDef response;
        if (NorUpload_Handle(&parser, nowMs, WS2812_GetTransferErrorCount(), &response)) {
            xmupControl_Append(&response, nowMs);
        }
        (void)UploadProtocolParser_Release(&parser);
        return;
    }
#endif
#ifdef NOR_LIBRARY_PROFILE
    static uint8_t info[] = {
#else
    static const uint8_t info[] = {
#endif
        UPLOAD_PROTOCOL_VERSION, UPLOAD_PROTOCOL_CAP_NEXT_SCENARIO,
        (uint8_t)UPLOAD_PROTOCOL_MAX_PAYLOAD, (uint8_t)(UPLOAD_PROTOCOL_MAX_PAYLOAD >> 8U),
        (uint8_t)SCENARIO_IMAGE_CAPACITY, (uint8_t)(SCENARIO_IMAGE_CAPACITY >> 8U), 0U, 0U
    };
    static const uint8_t idle[UPLOAD_COMMAND_STATUS_SIZE] = {UPLOAD_COMMAND_STATE_IDLE};
    uint8_t error[] = {UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE, parser.type};
    const uint8_t *payload = error;
    uint16_t length = sizeof(error);
    uint8_t type = UPLOAD_PROTOCOL_TYPE_ERROR;

#ifdef NOR_SHOW_PROVISION
    if (ShowControl_IsReady() && parser.type >= 0x21U && parser.type <= 0x26U) {
        replyLength = (uint16_t)ShowProvision_Process(nowMs, &parser, reply);
        provisionPending = replyLength == 0U;
        if (!provisionPending) {
            replyOffset = 0U;
            replyStartMs = nowMs;
            (void)UploadProtocolParser_Release(&parser);
        }
        return;
    }
#endif
    switch (parser.type) {
    case UPLOAD_PROTOCOL_TYPE_GET_INFO:
    case UPLOAD_PROTOCOL_TYPE_GET_STATUS:
    case UPLOAD_PROTOCOL_TYPE_NEXT_SCENARIO:
        if (parser.payloadLength != 0U) {
            error[0] = UPLOAD_COMMAND_ERROR_INVALID_LENGTH;
        } else if (parser.type == UPLOAD_PROTOCOL_TYPE_GET_INFO) {
#ifdef NOR_LIBRARY_PROFILE
            info[1] = UPLOAD_PROTOCOL_CAP_NEXT_SCENARIO
                      | (ShowControl_IsReady() ? SHOW_CONTROL_CAP : 0U);
#ifdef NOR_SHOW_PROVISION
            if (ShowControl_IsReady() && ShowProvision_IsAvailable()) info[1] |= SHOW_PROVISION_CAP;
#endif
#endif
            type = UPLOAD_PROTOCOL_TYPE_INFO;
            payload = info;
            length = sizeof(info);
        } else if (parser.type == UPLOAD_PROTOCOL_TYPE_GET_STATUS) {
            type = UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS;
            payload = idle;
            length = sizeof(idle);
#ifdef NOR_LIBRARY_PROFILE
        } else if (ShowControl_IsReady() ? ShowLibrary_Next(nowMs)
                                         : ScenarioWs2812_RequestNext(nowMs)) {
#else
        } else if (ScenarioWs2812_RequestNext(nowMs)) {
#endif
            type = UPLOAD_PROTOCOL_TYPE_ACK;
            payload = &parser.type;
            length = 1U;
        } else {
            error[0] = UPLOAD_COMMAND_ERROR_INVALID_STATE;
        }
        break;
#ifdef NOR_LIBRARY_PROFILE
    case SHOW_CONTROL_LIST:
    case SHOW_CONTROL_SELECT:
    case SHOW_CONTROL_STATUS:
        if (!ShowControl_IsReady()) break;
        if (parser.payloadLength != (uint16_t)(parser.type == SHOW_CONTROL_LIST ? 1U
                                 : parser.type == SHOW_CONTROL_SELECT ? 2U : 0U)) {
            error[0] = UPLOAD_COMMAND_ERROR_INVALID_LENGTH;
        } else if (parser.type == SHOW_CONTROL_STATUS) {
            type = SHOW_CONTROL_REPORT;
            payload = ShowControl_GetReport();
            length = SHOW_CONTROL_STATUS_SIZE;
        } else if (parser.type == SHOW_CONTROL_LIST ? ShowLibrary_List(parser.payload[0])
                   : ShowLibrary_Select(parser.payload[0], parser.payload[1], nowMs)) {
            type = UPLOAD_PROTOCOL_TYPE_ACK;
            payload = &parser.type;
            length = 1U;
        } else {
            error[0] = UPLOAD_COMMAND_ERROR_INVALID_STATE;
        }
        break;
#endif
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
#ifdef NOR_UPDATE_PROFILE
    attachPending = false;
    ownsPlayback = false;
    loading = true;
    XmupEpoch_Start();
#endif
#ifdef NOR_SHOW_PROVISION
    XmupEpoch_Start();
#endif
    return UploadUsart1_Init();
}

bool XmupControl_Process(uint32_t nowMs)
{
    uint32_t errors = UploadUsart1_TakeErrors();
    uint8_t byte;
    uint16_t consumed = 0U;

#ifdef NOR_UPDATE_PROFILE
    if (ownsPlayback) {
        UploadCommandResponse_TypeDef response;
        WS2812_Process(nowMs);
        if (NorUpload_Process(nowMs, WS2812_GetTransferErrorCount(), &response)) {
            xmupControl_Append(&response, nowMs);
        }
    }
#endif
    if (errors != 0U) {
#ifdef NOR_SHOW_PROVISION
        ShowProvision_Abort();
        provisionPending = false;
#endif
        transportErrors |= errors;
        UploadProtocolParser_Init(&parser);
    }
#ifdef NOR_SHOW_PROVISION
    if (provisionPending) {
        xmupControl_Handle(nowMs);
        if (provisionPending) return false;
    } else {
        (void)ShowProvision_Process(nowMs, NULL, reply);
    }
#endif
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
#ifdef NOR_SHOW_PROVISION
            ShowProvision_Abort();
#endif
            ++txTimeouts;
            replyLength = 0U;
        } else if (UploadUsart1_IsTxIdle()) {
            uint16_t remaining = (uint16_t)(replyLength - replyOffset);
#ifdef NOR_UPDATE_PROFILE
            /* The queue reserves one byte. Refill only when idle; timeout
             * measures lack of progress, not the ~46 ms full frame time. */
            if (remaining >= UPLOAD_USART1_TX_BUFFER_SIZE) {
                remaining = UPLOAD_USART1_TX_BUFFER_SIZE - 1U;
            }
            uint16_t before = replyOffset;
#endif
            replyOffset = (uint16_t)(replyOffset
                          + UploadUsart1_Write(&reply[replyOffset], remaining));
#ifdef NOR_UPDATE_PROFILE
            if (replyOffset != before) {
                replyStartMs = nowMs;
            }
#endif
            if (replyOffset == replyLength) {
                replyLength = 0U;
            }
        }
        return replyLength == 0U;
    }
    return consumed == XMUP_RX_BUDGET;
}
