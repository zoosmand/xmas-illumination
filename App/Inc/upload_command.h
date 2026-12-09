/*
 * Portable scenario upload command processor.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_COMMAND_H
#define XMAS_UPLOAD_COMMAND_H

#include <stdbool.h>
#include <stdint.h>
#include "scenario_updater.h"
#include "upload_protocol.h"

#define UPLOAD_COMMAND_NONCE_SIZE       8U
#define UPLOAD_COMMAND_FRAME_BUFFER_SIZE 520U
#define UPLOAD_COMMAND_STATUS_SIZE      16U

/** @brief Stable version-1 command processor states serialized in status. */
typedef enum
{
    UPLOAD_COMMAND_STATE_IDLE = 0,
    UPLOAD_COMMAND_STATE_READING_IMAGE,
    UPLOAD_COMMAND_STATE_BACKING_UP,
    UPLOAD_COMMAND_STATE_BACKUP_READY,
    UPLOAD_COMMAND_STATE_UPDATING,
    UPLOAD_COMMAND_STATE_COMPLETE,
    UPLOAD_COMMAND_STATE_ERROR
} UploadCommandState_TypeDef;

/** @brief Stable version-1 ERROR payload codes. */
typedef enum
{
    UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE = 1,
    UPLOAD_COMMAND_ERROR_INVALID_LENGTH,
    UPLOAD_COMMAND_ERROR_INVALID_STATE,
    UPLOAD_COMMAND_ERROR_INVALID_IMAGE,
    UPLOAD_COMMAND_ERROR_INVALID_NONCE,
    UPLOAD_COMMAND_ERROR_SESSION_MISMATCH,
    UPLOAD_COMMAND_ERROR_BACKUP_CRC_MISMATCH,
    UPLOAD_COMMAND_ERROR_STORAGE,
    UPLOAD_COMMAND_ERROR_CONFIGURATION
} UploadCommandError_TypeDef;

/** @brief One response payload valid until the next command/process call. */
typedef struct
{
    const uint8_t *payload;
    uint16_t payloadLength;
    uint8_t type;
    uint8_t sequence;
} UploadCommandResponse_TypeDef;

/**
 * @brief Fixed-allocation command processor state.
 *
 * sourceFrame and backupFrame are caller-owned, non-overlapping 520-byte
 * buffers retained for the complete session. Bytes 0..7 hold the nonce and
 * bytes 8..519 hold the image or backup.
 */
typedef struct
{
    Storage_InterfaceTypeDef storage;
    ScenarioUpdater_TypeDef updater;
    uint8_t *sourceFrame;
    uint8_t *backupFrame;
    uint16_t address;
    uint8_t failedAttempts;
    uint8_t maxAttempts;
    uint8_t requiredPixelCount;
    uint8_t requestSequence;
    UploadCommandState_TypeDef state;
    StorageStatus_TypeDef storageStatus;
    ScenarioImageStatus_TypeDef imageStatus;
    uint8_t responsePayload[UPLOAD_COMMAND_STATUS_SIZE];
    uint8_t lastNonce[UPLOAD_COMMAND_NONCE_SIZE];
    bool hasLastNonce;
    bool updaterActive;
    bool updateStarted;
} UploadCommand_TypeDef;

/**
 * @brief Initialize a command processor without accessing storage.
 */
void UploadCommand_Init(UploadCommand_TypeDef *command,
                        const Storage_InterfaceTypeDef *storage,
                        uint8_t *sourceFrame, uint16_t sourceFrameLength,
                        uint8_t *backupFrame, uint16_t backupFrameLength,
                        uint8_t requiredPixelCount, uint8_t maxAttempts);

/**
 * @brief Handle one complete decoded request without a storage operation.
 *
 * Accepted STAGE_IMAGE and READ_IMAGE requests return false because their
 * direct response is produced later by UploadCommand_Process(). Other valid or
 * rejected requests produce an immediate response and return true.
 */
bool UploadCommand_Handle(UploadCommand_TypeDef *command, uint8_t type,
                          uint8_t sequence, const uint8_t *payload,
                          uint16_t payloadLength,
                          UploadCommandResponse_TypeDef *response);

/**
 * @brief Advance cooperative reading/updating by at most one storage operation.
 * @retval (bool) true when a delayed response/event is available.
 */
bool UploadCommand_Process(UploadCommand_TypeDef *command,
                           UploadCommandResponse_TypeDef *response);

#endif
