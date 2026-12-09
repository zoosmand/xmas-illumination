/*
 * Cooperative marker-last scenario image updater.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include <string.h>
#include "scenario_updater.h"

_Static_assert(SCENARIO_UPDATER_MARKER_ADDRESS < SCENARIO_UPDATER_CHUNK_SIZE,
               "Completion marker must belong to the first update chunk");

static uint16_t scenarioUpdater_ChunkLength(uint16_t address)
{
    uint16_t remaining = SCENARIO_IMAGE_CAPACITY - address;
    return remaining < SCENARIO_UPDATER_CHUNK_SIZE
        ? remaining : SCENARIO_UPDATER_CHUNK_SIZE;
}

static bool scenarioUpdater_IsRetriable(StorageStatus_TypeDef status)
{
    return status == STORAGE_STATUS_BUSY || status == STORAGE_STATUS_TIMEOUT
        || status == STORAGE_STATUS_IO_ERROR;
}

static bool scenarioUpdater_StorageSucceeded(
    ScenarioUpdater_TypeDef *updater, StorageStatus_TypeDef status)
{
    updater->storageStatus = status;
    if (status == STORAGE_STATUS_OK) {
        updater->failedAttempts = 0U;
        return true;
    }
    if (!scenarioUpdater_IsRetriable(status)) {
        updater->status = SCENARIO_UPDATER_STATUS_STORAGE_ERROR;
        return false;
    }
    ++updater->failedAttempts;
    if (updater->failedAttempts >= updater->maxAttempts) {
        updater->status = SCENARIO_UPDATER_STATUS_STORAGE_ERROR;
    }
    return false;
}

static bool scenarioUpdater_VerifyChunk(ScenarioUpdater_TypeDef *updater,
                                        uint16_t length, bool committed)
{
    uint16_t index;

    for (index = 0U; index < length; ++index) {
        uint16_t absolute = updater->address + index;
        uint8_t expected = updater->source[absolute];

        if (!committed && absolute == SCENARIO_UPDATER_MARKER_ADDRESS) {
            expected = 0U;
        }
        if (updater->scratch[index] != expected) {
            updater->status = SCENARIO_UPDATER_STATUS_VERIFY_ERROR;
            return false;
        }
    }
    return true;
}

void ScenarioUpdater_Init(ScenarioUpdater_TypeDef *updater,
                          const Storage_InterfaceTypeDef *storage,
                          const uint8_t *source, uint16_t sourceLength,
                          uint8_t *backup, uint16_t backupLength,
                          uint8_t requiredPixelCount, uint8_t maxAttempts)
{
    ScenarioImage_TypeDef image;

    if (updater == NULL) {
        return;
    }
    *updater = (ScenarioUpdater_TypeDef){0};
    updater->status = SCENARIO_UPDATER_STATUS_CONFIG_ERROR;
    updater->failureStatus = SCENARIO_UPDATER_STATUS_VERIFY_ERROR;
    updater->imageStatus = SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;
    updater->storageStatus = STORAGE_STATUS_INVALID_ARGUMENT;

    if (storage == NULL || storage->read == NULL || storage->write == NULL
        || storage->capacity < SCENARIO_IMAGE_CAPACITY || source == NULL
        || sourceLength != SCENARIO_IMAGE_CAPACITY || backup == NULL
        || backupLength < SCENARIO_IMAGE_CAPACITY || source == backup
        || requiredPixelCount == 0U
        || requiredPixelCount > SCENARIO_IMAGE_MAX_PIXELS
        || maxAttempts == 0U) {
        return;
    }

    updater->storage = *storage;
    updater->source = source;
    updater->backup = backup;
    updater->maxAttempts = maxAttempts;
    updater->requiredPixelCount = requiredPixelCount;
    updater->imageStatus = ScenarioImage_Validate(
        &image, source, sourceLength, requiredPixelCount);
    if (updater->imageStatus != SCENARIO_IMAGE_STATUS_OK) {
        updater->status = SCENARIO_UPDATER_STATUS_INVALID_IMAGE;
        return;
    }

    updater->storageStatus = STORAGE_STATUS_OK;
    updater->status = SCENARIO_UPDATER_STATUS_BACKING_UP;
}

bool ScenarioUpdater_Continue(ScenarioUpdater_TypeDef *updater)
{
    if (updater == NULL
        || updater->status != SCENARIO_UPDATER_STATUS_BACKUP_READY) {
        return false;
    }
    updater->status = SCENARIO_UPDATER_STATUS_INVALIDATING;
    return true;
}

ScenarioUpdaterStatus_TypeDef ScenarioUpdater_Process(
    ScenarioUpdater_TypeDef *updater)
{
    uint16_t length;
    StorageStatus_TypeDef storageStatus;

    if (updater == NULL) {
        return SCENARIO_UPDATER_STATUS_CONFIG_ERROR;
    }

    switch (updater->status) {
    case SCENARIO_UPDATER_STATUS_BACKING_UP:
        length = scenarioUpdater_ChunkLength(updater->address);
        storageStatus = updater->storage.read(
            updater->address, &updater->backup[updater->address], length);
        if (!scenarioUpdater_StorageSucceeded(updater, storageStatus)) {
            break;
        }
        updater->address += length;
        if (updater->address == SCENARIO_IMAGE_CAPACITY) {
            updater->address = 0U;
            updater->status = SCENARIO_UPDATER_STATUS_VERIFYING_BACKUP;
        }
        break;

    case SCENARIO_UPDATER_STATUS_VERIFYING_BACKUP: {
        uint16_t index;
        bool matches = true;

        length = scenarioUpdater_ChunkLength(updater->address);
        storageStatus = updater->storage.read(
            updater->address, updater->scratch, length);
        updater->storageStatus = storageStatus;
        if (storageStatus != STORAGE_STATUS_OK) {
            if (!scenarioUpdater_IsRetriable(storageStatus)) {
                updater->status = SCENARIO_UPDATER_STATUS_STORAGE_ERROR;
            } else {
                ++updater->failedAttempts;
                if (updater->failedAttempts >= updater->maxAttempts) {
                    updater->status = SCENARIO_UPDATER_STATUS_STORAGE_ERROR;
                }
            }
            break;
        }
        for (index = 0U; index < length; ++index) {
            if (updater->scratch[index]
                != updater->backup[updater->address + index]) {
                matches = false;
                break;
            }
        }
        if (!matches) {
            ++updater->failedAttempts;
            if (updater->failedAttempts >= updater->maxAttempts) {
                updater->status = SCENARIO_UPDATER_STATUS_VERIFY_ERROR;
            }
            break;
        }
        updater->failedAttempts = 0U;
        updater->address += length;
        if (updater->address == SCENARIO_IMAGE_CAPACITY) {
            updater->address = 0U;
            updater->status = SCENARIO_UPDATER_STATUS_BACKUP_READY;
        }
        break;
    }

    case SCENARIO_UPDATER_STATUS_BACKUP_READY:
        break;

    case SCENARIO_UPDATER_STATUS_INVALIDATING:
        updater->scratch[0] = 0U;
        storageStatus = updater->storage.write(
            SCENARIO_UPDATER_MARKER_ADDRESS, updater->scratch, 1U);
        if (scenarioUpdater_StorageSucceeded(updater, storageStatus)) {
            updater->status = SCENARIO_UPDATER_STATUS_WRITING;
        }
        break;

    case SCENARIO_UPDATER_STATUS_WRITING: {
        const uint8_t *writeData = &updater->source[updater->address];
        uint16_t index;

        length = scenarioUpdater_ChunkLength(updater->address);
        if (updater->address != 0U
            && memcmp(&updater->source[updater->address],
                      &updater->backup[updater->address], length) == 0) {
            updater->address += length;
            if (updater->address == SCENARIO_IMAGE_CAPACITY) {
                updater->address = 0U;
                updater->status = SCENARIO_UPDATER_STATUS_VERIFYING_STAGED;
            }
            break;
        }
        if (updater->address == 0U) {
            for (index = 0U; index < length; ++index) {
                updater->scratch[index] = updater->source[index];
            }
            updater->scratch[SCENARIO_UPDATER_MARKER_ADDRESS] = 0U;
            writeData = updater->scratch;
        }
        storageStatus = updater->storage.write(
            updater->address, writeData, length);
        if (!scenarioUpdater_StorageSucceeded(updater, storageStatus)) {
            break;
        }
        updater->address += length;
        if (updater->address == SCENARIO_IMAGE_CAPACITY) {
            updater->address = 0U;
            updater->status = SCENARIO_UPDATER_STATUS_VERIFYING_STAGED;
        }
        break;
    }

    case SCENARIO_UPDATER_STATUS_VERIFYING_STAGED:
        length = scenarioUpdater_ChunkLength(updater->address);
        storageStatus = updater->storage.read(
            updater->address, updater->scratch, length);
        if (!scenarioUpdater_StorageSucceeded(updater, storageStatus)
            || !scenarioUpdater_VerifyChunk(updater, length, false)) {
            break;
        }
        updater->address += length;
        if (updater->address == SCENARIO_IMAGE_CAPACITY) {
            updater->address = 0U;
            updater->status = SCENARIO_UPDATER_STATUS_COMMITTING;
        }
        break;

    case SCENARIO_UPDATER_STATUS_COMMITTING:
        storageStatus = updater->storage.write(
            SCENARIO_UPDATER_MARKER_ADDRESS,
            &updater->source[SCENARIO_UPDATER_MARKER_ADDRESS], 1U);
        if (scenarioUpdater_StorageSucceeded(updater, storageStatus)) {
            updater->status = SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED;
        }
        break;

    case SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED:
        length = scenarioUpdater_ChunkLength(updater->address);
        storageStatus = updater->storage.read(
            updater->address, updater->scratch, length);
        updater->storageStatus = storageStatus;
        if (storageStatus != STORAGE_STATUS_OK) {
            if (!scenarioUpdater_IsRetriable(storageStatus)) {
                updater->failedAttempts = 0U;
                updater->failureStatus = SCENARIO_UPDATER_STATUS_STORAGE_ERROR;
                updater->status = SCENARIO_UPDATER_STATUS_REINVALIDATING;
            } else {
                ++updater->failedAttempts;
                if (updater->failedAttempts >= updater->maxAttempts) {
                    updater->failedAttempts = 0U;
                    updater->failureStatus
                        = SCENARIO_UPDATER_STATUS_STORAGE_ERROR;
                    updater->status = SCENARIO_UPDATER_STATUS_REINVALIDATING;
                }
            }
            break;
        }
        updater->failedAttempts = 0U;
        if (!scenarioUpdater_VerifyChunk(updater, length, true)) {
            updater->failureStatus = SCENARIO_UPDATER_STATUS_VERIFY_ERROR;
            updater->status = SCENARIO_UPDATER_STATUS_REINVALIDATING;
            break;
        }
        updater->address += length;
        if (updater->address == SCENARIO_IMAGE_CAPACITY) {
            updater->status = SCENARIO_UPDATER_STATUS_COMPLETE;
        }
        break;

    case SCENARIO_UPDATER_STATUS_REINVALIDATING:
        updater->scratch[0] = 0U;
        storageStatus = updater->storage.write(
            SCENARIO_UPDATER_MARKER_ADDRESS, updater->scratch, 1U);
        if (scenarioUpdater_StorageSucceeded(updater, storageStatus)) {
            updater->status = updater->failureStatus;
        }
        break;

    default:
        break;
    }

    return updater->status;
}
