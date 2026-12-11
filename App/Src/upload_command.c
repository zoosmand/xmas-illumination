/*
 * Portable scenario upload command processor.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include <string.h>
#include "upload_command.h"

#define UPLOAD_COMMAND_IMAGE_OFFSET UPLOAD_COMMAND_NONCE_SIZE

static void uploadCommand_ClearResponse(UploadCommandResponse_TypeDef *response)
{
    response->payload = NULL;
    response->payloadLength = 0U;
    response->type = 0U;
    response->sequence = 0U;
}

static bool uploadCommand_SetResponse(UploadCommandResponse_TypeDef *response,
                                      uint8_t type, uint8_t sequence,
                                      const uint8_t *payload, uint16_t length)
{
    response->type = type;
    response->sequence = sequence;
    response->payload = payload;
    response->payloadLength = length;
    return true;
}

static bool uploadCommand_SetError(UploadCommand_TypeDef *command,
                                   UploadCommandResponse_TypeDef *response,
                                   uint8_t sequence, uint8_t requestType,
                                   UploadCommandError_TypeDef error)
{
    command->responsePayload[0] = (uint8_t)error;
    command->responsePayload[1] = requestType;
    return uploadCommand_SetResponse(response, UPLOAD_PROTOCOL_TYPE_ERROR,
                                     sequence, command->responsePayload, 2U);
}

static bool uploadCommand_SetAck(UploadCommand_TypeDef *command,
                                 UploadCommandResponse_TypeDef *response,
                                 uint8_t sequence, uint8_t requestType)
{
    command->responsePayload[0] = requestType;
    return uploadCommand_SetResponse(response, UPLOAD_PROTOCOL_TYPE_ACK,
                                     sequence, command->responsePayload, 1U);
}

static bool uploadCommand_SetStatus(UploadCommand_TypeDef *command,
                                    UploadCommandResponse_TypeDef *response,
                                    uint8_t sequence)
{
    uint8_t *payload = command->responsePayload;

    memset(payload, 0, UPLOAD_COMMAND_STATUS_SIZE);
    payload[0] = (uint8_t)command->state;
    payload[1] = command->updaterActive
        ? (uint8_t)command->updater.status : 0U;
    payload[2] = (uint8_t)command->storageStatus;
    payload[3] = command->updaterActive
        ? (uint8_t)command->imageStatus : 0U;
    payload[4] = (uint8_t)command->address;
    payload[5] = (uint8_t)(command->address >> 8U);
    if (command->state != UPLOAD_COMMAND_STATE_IDLE
        && command->sourceFrame != NULL) {
        memcpy(&payload[8], command->sourceFrame, UPLOAD_COMMAND_NONCE_SIZE);
    }
    return uploadCommand_SetResponse(response,
                                     UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS,
                                     sequence, payload,
                                     UPLOAD_COMMAND_STATUS_SIZE);
}

static bool uploadCommand_IsNonzeroNonce(const uint8_t *nonce)
{
    uint8_t combined = 0U;
    uint8_t index;

    for (index = 0U; index < UPLOAD_COMMAND_NONCE_SIZE; ++index) {
        combined |= nonce[index];
    }
    return combined != 0U;
}

static void uploadCommand_IssueSessionToken(UploadCommand_TypeDef *command)
{
    uint8_t index;

    command->sessionTokenIssued = true;
    ++command->sessionCounter;
    if (command->sessionCounter == 0U) {
        ++command->sessionCounter;
    }
    for (index = 0U; index < UPLOAD_COMMAND_NONCE_SIZE; ++index) {
        command->sourceFrame[index]
            = (uint8_t)(command->sessionCounter >> (index * 8U));
    }
}

static bool uploadCommand_IsTransient(StorageStatus_TypeDef status)
{
    return status == STORAGE_STATUS_BUSY || status == STORAGE_STATUS_TIMEOUT
        || status == STORAGE_STATUS_IO_ERROR;
}

static bool uploadCommand_ReadSucceeded(UploadCommand_TypeDef *command,
                                        StorageStatus_TypeDef status)
{
    command->storageStatus = status;
    if (status == STORAGE_STATUS_OK) {
        command->failedAttempts = 0U;
        return true;
    }
    if (!uploadCommand_IsTransient(status)) {
        command->state = UPLOAD_COMMAND_STATE_ERROR;
        return false;
    }
    ++command->failedAttempts;
    if (command->failedAttempts >= command->maxAttempts) {
        command->state = UPLOAD_COMMAND_STATE_ERROR;
    }
    return false;
}

void UploadCommand_Init(UploadCommand_TypeDef *command,
                        const Storage_InterfaceTypeDef *storage,
                        uint8_t *sourceFrame, uint16_t sourceFrameLength,
                        uint8_t *backupFrame, uint16_t backupFrameLength,
                        uint8_t requiredPixelCount, uint8_t maxAttempts,
                        uint64_t sessionSeed, bool updatesEnabled)
{
    if (command == NULL) {
        return;
    }
    *command = (UploadCommand_TypeDef){0};
    command->state = UPLOAD_COMMAND_STATE_ERROR;
    command->storageStatus = STORAGE_STATUS_INVALID_ARGUMENT;
    command->imageStatus = SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;

    if (storage == NULL || storage->read == NULL || storage->write == NULL
        || storage->capacity < SCENARIO_IMAGE_CAPACITY || sourceFrame == NULL
        || backupFrame == NULL
        || ((uintptr_t)sourceFrame <= (uintptr_t)backupFrame
                ? (uintptr_t)backupFrame - (uintptr_t)sourceFrame
                    < UPLOAD_COMMAND_FRAME_BUFFER_SIZE
                : (uintptr_t)sourceFrame - (uintptr_t)backupFrame
                    < UPLOAD_COMMAND_FRAME_BUFFER_SIZE)
        || sourceFrameLength < UPLOAD_COMMAND_FRAME_BUFFER_SIZE
        || backupFrameLength < UPLOAD_COMMAND_FRAME_BUFFER_SIZE
        || requiredPixelCount == 0U
        || requiredPixelCount > SCENARIO_IMAGE_MAX_PIXELS
        || maxAttempts == 0U) {
        return;
    }

    command->storage = *storage;
    command->sessionCounter = sessionSeed;
    command->updatesEnabled = updatesEnabled;
    command->sourceFrame = sourceFrame;
    command->backupFrame = backupFrame;
    command->requiredPixelCount = requiredPixelCount;
    command->maxAttempts = maxAttempts;
    command->storageStatus = STORAGE_STATUS_OK;
    command->imageStatus = SCENARIO_IMAGE_STATUS_OK;
    command->state = UPLOAD_COMMAND_STATE_IDLE;
}

bool UploadCommand_SetSessionSeed(UploadCommand_TypeDef *command,
                                  uint64_t sessionSeed)
{
    if (command == NULL || command->sourceFrame == NULL
        || command->backupFrame == NULL || sessionSeed == 0U
        || command->state != UPLOAD_COMMAND_STATE_IDLE
        || command->sessionTokenIssued) {
        return false;
    }
    command->sessionCounter = sessionSeed;
    return true;
}

bool UploadCommand_CancelUpdate(UploadCommand_TypeDef *command,
                                StorageStatus_TypeDef storageStatus)
{
    if (command == NULL || command->state != UPLOAD_COMMAND_STATE_UPDATING
        || !command->updaterActive || !command->updateStarted
        || command->updater.status != SCENARIO_UPDATER_STATUS_INVALIDATING
        || command->updater.failedAttempts != 0U) {
        return false;
    }

    command->storageStatus = storageStatus;
    command->updater.storageStatus = storageStatus;
    command->updaterActive = false;
    command->state = UPLOAD_COMMAND_STATE_ERROR;
    return true;
}

bool UploadCommand_Handle(UploadCommand_TypeDef *command, uint8_t type,
                          uint8_t sequence, const uint8_t *payload,
                          uint16_t payloadLength,
                          UploadCommandResponse_TypeDef *response)
{
    if (response == NULL) {
        return false;
    }
    uploadCommand_ClearResponse(response);
    if (command == NULL || command->sourceFrame == NULL
        || command->backupFrame == NULL) {
        return false;
    }
    if (payloadLength != 0U && payload == NULL) {
        return uploadCommand_SetError(command, response, sequence, type,
                                      UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
    }

    switch (type) {
    case UPLOAD_PROTOCOL_TYPE_GET_INFO:
        if (payloadLength != 0U) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        memset(command->responsePayload, 0, 8U);
        command->responsePayload[0] = UPLOAD_PROTOCOL_VERSION;
        command->responsePayload[1] = command->updatesEnabled ? 1U : 0U;
        command->responsePayload[2] = (uint8_t)UPLOAD_PROTOCOL_MAX_PAYLOAD;
        command->responsePayload[3]
            = (uint8_t)(UPLOAD_PROTOCOL_MAX_PAYLOAD >> 8U);
        command->responsePayload[4] = (uint8_t)SCENARIO_IMAGE_CAPACITY;
        command->responsePayload[5]
            = (uint8_t)(SCENARIO_IMAGE_CAPACITY >> 8U);
        return uploadCommand_SetResponse(response, UPLOAD_PROTOCOL_TYPE_INFO,
                                         sequence, command->responsePayload, 8U);

    case UPLOAD_PROTOCOL_TYPE_GET_STATUS:
        if (payloadLength != 0U) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        return uploadCommand_SetStatus(command, response, sequence);

    case UPLOAD_PROTOCOL_TYPE_READ_IMAGE:
        if (payloadLength != 0U) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        if (command->state != UPLOAD_COMMAND_STATE_IDLE) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        command->address = 0U;
        command->failedAttempts = 0U;
        command->updaterActive = false;
        command->updateStarted = false;
        command->requestSequence = sequence;
        command->state = UPLOAD_COMMAND_STATE_READING_IMAGE;
        return false;

    case UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE:
        if (payloadLength != UPLOAD_COMMAND_FRAME_BUFFER_SIZE) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        if (command->state != UPLOAD_COMMAND_STATE_IDLE) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        if (!command->updatesEnabled) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);
        }
        if (!uploadCommand_IsNonzeroNonce(payload)) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_NONCE);
        }
        memmove(command->sourceFrame, payload, UPLOAD_COMMAND_FRAME_BUFFER_SIZE);
        command->requestSequence = sequence;
        command->address = 0U;
        command->updaterActive = false;
        command->updateStarted = false;
        ScenarioUpdater_Init(
            &command->updater, &command->storage,
            &command->sourceFrame[UPLOAD_COMMAND_IMAGE_OFFSET],
            SCENARIO_IMAGE_CAPACITY,
            &command->backupFrame[UPLOAD_COMMAND_IMAGE_OFFSET],
            SCENARIO_IMAGE_CAPACITY, command->requiredPixelCount,
            command->maxAttempts);
        command->imageStatus = command->updater.imageStatus;
        command->storageStatus = command->updater.storageStatus;
        if (command->updater.status
            != SCENARIO_UPDATER_STATUS_BACKING_UP) {
            bool invalidImage = command->updater.status
                == SCENARIO_UPDATER_STATUS_INVALID_IMAGE;

            command->state = invalidImage ? UPLOAD_COMMAND_STATE_IDLE
                                          : UPLOAD_COMMAND_STATE_ERROR;
            memset(command->sourceFrame, 0, UPLOAD_COMMAND_NONCE_SIZE);
            return uploadCommand_SetError(
                command, response, sequence, type,
                invalidImage ? UPLOAD_COMMAND_ERROR_INVALID_IMAGE
                             : UPLOAD_COMMAND_ERROR_CONFIGURATION);
        }
        uploadCommand_IssueSessionToken(command);
        command->updaterActive = true;
        command->state = UPLOAD_COMMAND_STATE_BACKING_UP;
        return false;

    case UPLOAD_PROTOCOL_TYPE_GET_BACKUP:
        if (payloadLength != 0U) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        if (command->state != UPLOAD_COMMAND_STATE_BACKUP_READY) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        return uploadCommand_SetResponse(
            response, UPLOAD_PROTOCOL_TYPE_BACKUP_READY, sequence,
            command->backupFrame, UPLOAD_COMMAND_FRAME_BUFFER_SIZE);

    case UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP: {
        uint32_t expectedCrc;
        uint32_t receivedCrc;

        if (payloadLength != UPLOAD_COMMAND_NONCE_SIZE + 4U) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        if (command->state != UPLOAD_COMMAND_STATE_BACKUP_READY) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        if (memcmp(payload, command->sourceFrame,
                   UPLOAD_COMMAND_NONCE_SIZE) != 0) {
            return uploadCommand_SetError(
                command, response, sequence, type,
                UPLOAD_COMMAND_ERROR_SESSION_MISMATCH);
        }
        expectedCrc = ScenarioImage_CalculateCrc32(
            &command->backupFrame[UPLOAD_COMMAND_IMAGE_OFFSET],
            SCENARIO_IMAGE_CAPACITY);
        receivedCrc = (uint32_t)payload[8]
            | ((uint32_t)payload[9] << 8U)
            | ((uint32_t)payload[10] << 16U)
            | ((uint32_t)payload[11] << 24U);
        if (receivedCrc != expectedCrc) {
            return uploadCommand_SetError(
                command, response, sequence, type,
                UPLOAD_COMMAND_ERROR_BACKUP_CRC_MISMATCH);
        }
        if (!ScenarioUpdater_Continue(&command->updater)) {
            command->state = UPLOAD_COMMAND_STATE_ERROR;
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        command->updateStarted = true;
        command->state = UPLOAD_COMMAND_STATE_UPDATING;
        return uploadCommand_SetAck(command, response, sequence, type);
    }

    case UPLOAD_PROTOCOL_TYPE_ABORT:
        if (payloadLength != 0U) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
        }
        if (command->state != UPLOAD_COMMAND_STATE_IDLE
            && command->state != UPLOAD_COMMAND_STATE_READING_IMAGE
            && command->state != UPLOAD_COMMAND_STATE_BACKING_UP
            && command->state != UPLOAD_COMMAND_STATE_BACKUP_READY
            && command->state != UPLOAD_COMMAND_STATE_COMPLETE
            && command->state != UPLOAD_COMMAND_STATE_ERROR) {
            return uploadCommand_SetError(command, response, sequence, type,
                                          UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        command->state = UPLOAD_COMMAND_STATE_IDLE;
        command->address = 0U;
        command->failedAttempts = 0U;
        command->updaterActive = false;
        command->updateStarted = false;
        command->imageStatus = SCENARIO_IMAGE_STATUS_OK;
        command->storageStatus = STORAGE_STATUS_OK;
        memset(command->sourceFrame, 0, UPLOAD_COMMAND_NONCE_SIZE);
        memset(command->backupFrame, 0, UPLOAD_COMMAND_NONCE_SIZE);
        return uploadCommand_SetAck(command, response, sequence, type);

    default:
        return uploadCommand_SetError(command, response, sequence, type,
                                      UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE);
    }
}

bool UploadCommand_Process(UploadCommand_TypeDef *command,
                           UploadCommandResponse_TypeDef *response)
{
    if (response == NULL) {
        return false;
    }
    uploadCommand_ClearResponse(response);
    if (command == NULL || command->sourceFrame == NULL
        || command->backupFrame == NULL) {
        return false;
    }

    if (command->state == UPLOAD_COMMAND_STATE_READING_IMAGE) {
        uint16_t remaining = SCENARIO_IMAGE_CAPACITY - command->address;
        uint16_t length = remaining < SCENARIO_UPDATER_CHUNK_SIZE
            ? remaining : SCENARIO_UPDATER_CHUNK_SIZE;
        StorageStatus_TypeDef status = command->storage.read(
            command->address,
            &command->backupFrame[UPLOAD_COMMAND_IMAGE_OFFSET + command->address],
            length);

        if (!uploadCommand_ReadSucceeded(command, status)) {
            if (command->state == UPLOAD_COMMAND_STATE_ERROR) {
                return uploadCommand_SetError(
                    command, response, command->requestSequence,
                    UPLOAD_PROTOCOL_TYPE_READ_IMAGE,
                    UPLOAD_COMMAND_ERROR_STORAGE);
            }
            return false;
        }
        command->address += length;
        if (command->address == SCENARIO_IMAGE_CAPACITY) {
            command->state = UPLOAD_COMMAND_STATE_IDLE;
            return uploadCommand_SetResponse(
                response, UPLOAD_PROTOCOL_TYPE_IMAGE,
                command->requestSequence,
                &command->backupFrame[UPLOAD_COMMAND_IMAGE_OFFSET],
                SCENARIO_IMAGE_CAPACITY);
        }
        return false;
    }

    if (command->state == UPLOAD_COMMAND_STATE_BACKING_UP) {
        ScenarioUpdaterStatus_TypeDef status
            = ScenarioUpdater_Process(&command->updater);

        command->address = command->updater.address;
        command->storageStatus = command->updater.storageStatus;
        command->imageStatus = command->updater.imageStatus;
        if (status == SCENARIO_UPDATER_STATUS_BACKUP_READY) {
            memcpy(command->backupFrame, command->sourceFrame,
                   UPLOAD_COMMAND_NONCE_SIZE);
            command->state = UPLOAD_COMMAND_STATE_BACKUP_READY;
            return uploadCommand_SetResponse(
                response, UPLOAD_PROTOCOL_TYPE_BACKUP_READY,
                command->requestSequence, command->backupFrame,
                UPLOAD_COMMAND_FRAME_BUFFER_SIZE);
        }
        if (status == SCENARIO_UPDATER_STATUS_STORAGE_ERROR
            || status == SCENARIO_UPDATER_STATUS_VERIFY_ERROR
            || status == SCENARIO_UPDATER_STATUS_CONFIG_ERROR
            || status == SCENARIO_UPDATER_STATUS_INVALID_IMAGE) {
            command->state = UPLOAD_COMMAND_STATE_ERROR;
            UploadCommandError_TypeDef error
                = UPLOAD_COMMAND_ERROR_STORAGE;

            if (status == SCENARIO_UPDATER_STATUS_CONFIG_ERROR) {
                error = UPLOAD_COMMAND_ERROR_CONFIGURATION;
            } else if (status == SCENARIO_UPDATER_STATUS_INVALID_IMAGE) {
                error = UPLOAD_COMMAND_ERROR_INVALID_IMAGE;
            }
            return uploadCommand_SetError(
                command, response, command->requestSequence,
                UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, error);
        }
        return false;
    }

    if (command->state == UPLOAD_COMMAND_STATE_UPDATING) {
        ScenarioUpdaterStatus_TypeDef status
            = ScenarioUpdater_Process(&command->updater);

        command->address = command->updater.address;
        command->storageStatus = command->updater.storageStatus;
        command->imageStatus = command->updater.imageStatus;
        if (status == SCENARIO_UPDATER_STATUS_COMPLETE) {
            command->state = UPLOAD_COMMAND_STATE_COMPLETE;
            return uploadCommand_SetStatus(command, response,
                                           command->requestSequence);
        }
        if (status == SCENARIO_UPDATER_STATUS_STORAGE_ERROR
            || status == SCENARIO_UPDATER_STATUS_VERIFY_ERROR
            || status == SCENARIO_UPDATER_STATUS_CONFIG_ERROR) {
            command->state = UPLOAD_COMMAND_STATE_ERROR;
            return uploadCommand_SetStatus(command, response,
                                           command->requestSequence);
        }
    }

    return false;
}
