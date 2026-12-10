/*
 * Cooperative backup-gated XMUP service over USART1.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "upload_service.h"

#include <stddef.h>
#include "board_config.h"
#include "eeprom.h"
#include "upload_command.h"
#include "upload_protocol.h"
#include "upload_usart1.h"

#define UPLOAD_SERVICE_RX_BYTES_PER_CALL 64U
#define UPLOAD_SERVICE_INTERBYTE_TIMEOUT_MS 20U
#define UPLOAD_SERVICE_TX_CHUNK_SIZE (UPLOAD_USART1_TX_BUFFER_SIZE - 1U)
#ifndef UPLOAD_SERVICE_UID_ADDRESS
#define UPLOAD_SERVICE_UID_ADDRESS 0x1FFFF7E8UL
#endif

static UploadProtocolParser_TypeDef uploadServiceParser;
static UploadCommand_TypeDef uploadServiceCommand;
static Storage_InterfaceTypeDef uploadServiceStorage;
static uint8_t uploadServiceSourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
static uint8_t uploadServiceBackupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
static uint8_t uploadServiceTxFrame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
static uint16_t uploadServiceTxLength;
static uint16_t uploadServiceTxOffset;
static uint32_t uploadServiceLastByteMs;
static uint32_t uploadServiceTransportErrors;
static bool uploadServiceMaintenanceReady;
static bool uploadServiceInitialized;

static StorageStatus_TypeDef uploadService_WriteProtected(
    uint16_t address, const uint8_t *data, uint16_t length)
{
    (void)address;
    (void)data;
    (void)length;
    return STORAGE_STATUS_WRITE_PROTECTED;
}

static uint32_t uploadService_RotateLeft(uint32_t value, uint8_t shift)
{
    return (value << shift) | (value >> (32U - shift));
}

static uint32_t uploadService_Fmix32(uint32_t value)
{
    value ^= value >> 16U;
    value *= 0x85EBCA6BUL;
    value ^= value >> 13U;
    value *= 0xC2B2AE35UL;
    value ^= value >> 16U;
    return value;
}

static uint64_t uploadService_CreateSessionSeed(uint32_t nowMs)
{
    const volatile uint32_t *uid
        = (const volatile uint32_t *)UPLOAD_SERVICE_UID_ADDRESS;
    uint32_t tag = DWT->CYCCNT;

    tag ^= uploadService_RotateLeft(nowMs, 11U);
    tag ^= uid[0];
    tag ^= uploadService_RotateLeft(uid[1], 7U);
    tag ^= uploadService_RotateLeft(uid[2], 17U);
    tag = uploadService_Fmix32(tag);
    if (tag == 0U) {
        tag = 1U;
    }
    return (uint64_t)tag << 32U;
}

static bool uploadService_QueueResponse(
    const UploadCommandResponse_TypeDef *response)
{
    size_t length;

    if (response == NULL || uploadServiceTxLength != 0U) {
        return false;
    }
    length = UploadProtocol_Encode(
        uploadServiceTxFrame, sizeof(uploadServiceTxFrame), response->type,
        response->sequence, response->payload, response->payloadLength);
    if (length == 0U || length > UINT16_MAX) {
        return false;
    }
    uploadServiceTxOffset = 0U;
    uploadServiceTxLength = (uint16_t)length;
    return true;
}

static void uploadService_ProcessTx(void)
{
    uint16_t remaining;
    uint16_t chunk;
    uint16_t accepted;

    if (uploadServiceTxLength == 0U || !UploadUsart1_IsTxIdle()) {
        return;
    }
    remaining = (uint16_t)(uploadServiceTxLength - uploadServiceTxOffset);
    chunk = remaining > UPLOAD_SERVICE_TX_CHUNK_SIZE
        ? UPLOAD_SERVICE_TX_CHUNK_SIZE : remaining;
    accepted = UploadUsart1_Write(&uploadServiceTxFrame[uploadServiceTxOffset],
                                  chunk);
    uploadServiceTxOffset = (uint16_t)(uploadServiceTxOffset + accepted);
    if (uploadServiceTxOffset == uploadServiceTxLength) {
        uploadServiceTxLength = 0U;
        uploadServiceTxOffset = 0U;
    }
}

static bool uploadService_HandleFrame(uint32_t nowMs)
{
    UploadCommandResponse_TypeDef response;
    bool responseReady;

    if (uploadServiceParser.type == UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE
        && !uploadServiceCommand.sessionTokenIssued
        && uploadServiceCommand.sessionCounter == 0U) {
        (void)UploadCommand_SetSessionSeed(
            &uploadServiceCommand, uploadService_CreateSessionSeed(nowMs));
    }
    responseReady = UploadCommand_Handle(
        &uploadServiceCommand, uploadServiceParser.type,
        uploadServiceParser.sequence, uploadServiceParser.payload,
        uploadServiceParser.payloadLength, &response);
    (void)UploadProtocolParser_Release(&uploadServiceParser);
    return !responseReady || uploadService_QueueResponse(&response);
}

bool UploadService_Init(bool updatesEnabled)
{
    if (uploadServiceInitialized) {
        return true;
    }
    uploadServiceStorage.read = Eeprom_Read;
    uploadServiceStorage.write = updatesEnabled
        ? Eeprom_Write : uploadService_WriteProtected;
    uploadServiceStorage.capacity = EEPROM_FT24C04_CAPACITY;
    UploadProtocolParser_Init(&uploadServiceParser);
    UploadCommand_Init(
        &uploadServiceCommand, &uploadServiceStorage,
        uploadServiceSourceFrame, sizeof(uploadServiceSourceFrame),
        uploadServiceBackupFrame, sizeof(uploadServiceBackupFrame),
        BOARD_WS2812_PIXEL_COUNT, BOARD_SCENARIO_LOAD_MAX_ATTEMPTS, 0U,
        updatesEnabled);
    if (uploadServiceCommand.state != UPLOAD_COMMAND_STATE_IDLE) {
        return false;
    }
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    if (!UploadUsart1_Init()) {
        return false;
    }
    uploadServiceTransportErrors = 0U;
    uploadServiceMaintenanceReady = false;
    uploadServiceTxLength = 0U;
    uploadServiceTxOffset = 0U;
    uploadServiceInitialized = true;
    return true;
}

void UploadService_Process(uint32_t nowMs)
{
    UploadCommandResponse_TypeDef response;
    uint32_t errors;
    uint8_t byte;
    uint16_t consumed = 0U;

    if (!uploadServiceInitialized) {
        return;
    }
    errors = UploadUsart1_TakeErrors();
    if (errors != 0U) {
        uploadServiceTransportErrors |= errors;
        UploadProtocolParser_Init(&uploadServiceParser);
    }
    uploadService_ProcessTx();
    if (uploadServiceTxLength != 0U) {
        return;
    }
    while (consumed < UPLOAD_SERVICE_RX_BYTES_PER_CALL
           && UploadUsart1_ReadByte(&byte)) {
        UploadProtocolParseResult_TypeDef result;

        ++consumed;
        uploadServiceLastByteMs = nowMs;
        result = UploadProtocolParser_Consume(&uploadServiceParser, byte);
        if (result == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
            (void)uploadService_HandleFrame(nowMs);
            return;
        }
    }
    if (consumed == 0U
        && (uploadServiceParser.state != UPLOAD_PROTOCOL_STATE_MAGIC
            || uploadServiceParser.magicMatched != 0U)
        && (uint32_t)(nowMs - uploadServiceLastByteMs)
           >= UPLOAD_SERVICE_INTERBYTE_TIMEOUT_MS) {
        UploadProtocolParser_Init(&uploadServiceParser);
    }

    if (uploadServiceCommand.state == UPLOAD_COMMAND_STATE_IDLE) {
        uploadServiceMaintenanceReady = false;
    }
    if (uploadServiceCommand.state == UPLOAD_COMMAND_STATE_UPDATING
        && !uploadServiceMaintenanceReady) {
        return;
    }
    if (UploadCommand_Process(&uploadServiceCommand, &response)) {
        (void)uploadService_QueueResponse(&response);
    }
}

bool UploadService_RequiresMaintenance(void)
{
    return uploadServiceInitialized
        && uploadServiceCommand.state == UPLOAD_COMMAND_STATE_UPDATING
        && !uploadServiceMaintenanceReady;
}

bool UploadService_SetMaintenanceReady(void)
{
    if (!uploadServiceInitialized
        || uploadServiceCommand.state != UPLOAD_COMMAND_STATE_UPDATING
        || uploadServiceMaintenanceReady) {
        return false;
    }
    uploadServiceMaintenanceReady = true;
    return true;
}

bool UploadService_CancelMaintenance(void)
{
    if (!uploadServiceInitialized
        || uploadServiceCommand.state != UPLOAD_COMMAND_STATE_UPDATING
        || uploadServiceMaintenanceReady) {
        return false;
    }
    uploadServiceCommand.storageStatus = STORAGE_STATUS_IO_ERROR;
    uploadServiceCommand.updaterActive = false;
    uploadServiceCommand.state = UPLOAD_COMMAND_STATE_ERROR;
    return true;
}

bool UploadService_IsTerminal(void)
{
    return uploadServiceInitialized
        && (uploadServiceCommand.state == UPLOAD_COMMAND_STATE_COMPLETE
            || uploadServiceCommand.state == UPLOAD_COMMAND_STATE_ERROR);
}

uint32_t UploadService_GetTransportErrors(void)
{
    return uploadServiceTransportErrors;
}
