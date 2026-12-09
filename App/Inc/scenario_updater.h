/*
 * Cooperative marker-last scenario image updater.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_UPDATER_H
#define XMAS_SCENARIO_UPDATER_H

#include <stdbool.h>
#include <stdint.h>
#include "scenario_image.h"
#include "storage.h"

#define SCENARIO_UPDATER_CHUNK_SIZE 16U
#define SCENARIO_UPDATER_VERIFY_SEGMENT_SIZE 8U
#define SCENARIO_UPDATER_NARROW_READ_SIZE 9U
#define SCENARIO_UPDATER_MARKER_ADDRESS 11U

/** @brief Cooperative update phase or terminal result. */
typedef enum
{
    SCENARIO_UPDATER_STATUS_UNINITIALIZED = 0,
    SCENARIO_UPDATER_STATUS_BACKING_UP,
    SCENARIO_UPDATER_STATUS_VERIFYING_BACKUP,
    SCENARIO_UPDATER_STATUS_BACKUP_READY,
    SCENARIO_UPDATER_STATUS_INVALIDATING,
    SCENARIO_UPDATER_STATUS_WRITING,
    SCENARIO_UPDATER_STATUS_VERIFYING_STAGED,
    SCENARIO_UPDATER_STATUS_COMMITTING,
    SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED,
    SCENARIO_UPDATER_STATUS_REINVALIDATING,
    SCENARIO_UPDATER_STATUS_COMPLETE,
    SCENARIO_UPDATER_STATUS_INVALID_IMAGE,
    SCENARIO_UPDATER_STATUS_STORAGE_ERROR,
    SCENARIO_UPDATER_STATUS_VERIFY_ERROR,
    SCENARIO_UPDATER_STATUS_CONFIG_ERROR
} ScenarioUpdaterStatus_TypeDef;

/**
 * @brief Fixed-allocation state for one complete EEPROM update.
 * @param storage (Storage_InterfaceTypeDef) Copied readable/writable interface.
 * @param source (const uint8_t*) Immutable 512-byte compiler image.
 * @param backup (uint8_t*) Caller-owned 512-byte pre-write backup.
 * @param address (uint16_t) Next backup, data, or verification chunk address.
 * @param failedAttempts (uint8_t) Failures for the current storage operation.
 * @param verificationFailures (uint8_t) Consecutive backup candidate mismatches.
 * @param verificationWide (bool) Next verification uses aligned 16-byte shape.
 * @param maxAttempts (uint8_t) Maximum retry count for one operation or chunk.
 * @param requiredPixelCount (uint8_t) Exact target pixel count used to validate.
 * @param imageStatus (ScenarioImageStatus_TypeDef) Source validation result.
 * @param storageStatus (StorageStatus_TypeDef) Last storage callback result.
 * @param status (ScenarioUpdaterStatus_TypeDef) Current phase or terminal state.
 * @param failureStatus (ScenarioUpdaterStatus_TypeDef) Result after reinvalidation.
 * @param scratch (uint8_t[16]) Staged marker-zero page or verification bytes.
 */
typedef struct
{
    Storage_InterfaceTypeDef storage;
    const uint8_t *source;
    uint8_t *backup;
    uint16_t address;
    uint8_t failedAttempts;
    uint8_t verificationFailures;
    bool verificationWide;
    uint8_t maxAttempts;
    uint8_t requiredPixelCount;
    ScenarioImageStatus_TypeDef imageStatus;
    StorageStatus_TypeDef storageStatus;
    ScenarioUpdaterStatus_TypeDef status;
    ScenarioUpdaterStatus_TypeDef failureStatus;
    uint8_t scratch[SCENARIO_UPDATER_CHUNK_SIZE];
} ScenarioUpdater_TypeDef;

/**
 * @brief Validate and initialize a cooperative marker-last update.
 *
 * Initialization performs no storage access. The caller must keep source and
 * backup valid and must continue processing after marker invalidation until a
 * terminal state is reached; abandoning the operation leaves EEPROM invalid.
 *
 * @param updater (ScenarioUpdater_TypeDef*) Caller-owned update state.
 * @param storage (const Storage_InterfaceTypeDef*) 512-byte read/write storage.
 * @param source (const uint8_t*) Immutable complete 512-byte source image.
 * @param sourceLength (uint16_t) Must equal 512.
 * @param backup (uint8_t*) Caller-owned destination for the pre-write image.
 * @param backupLength (uint16_t) Must be at least 512.
 * @param requiredPixelCount (uint8_t) Exact configured strip pixel count.
 * @param maxAttempts (uint8_t) Attempts per failing storage operation, at least 1.
 */
void ScenarioUpdater_Init(ScenarioUpdater_TypeDef *updater,
                          const Storage_InterfaceTypeDef *storage,
                          const uint8_t *source, uint16_t sourceLength,
                          uint8_t *backup, uint16_t backupLength,
                          uint8_t requiredPixelCount, uint8_t maxAttempts);

/**
 * @brief Continue from BACKUP_READY after the backup is safely exported.
 * @param updater (ScenarioUpdater_TypeDef*) Initialized updater.
 * @retval (bool) true only when the update advanced to marker invalidation.
 */
bool ScenarioUpdater_Continue(ScenarioUpdater_TypeDef *updater);

/**
 * @brief Perform at most one storage read or write and advance the update.
 * @param updater (ScenarioUpdater_TypeDef*) Initialized updater; task context.
 * @retval (ScenarioUpdaterStatus_TypeDef) State after bounded processing.
 */
ScenarioUpdaterStatus_TypeDef ScenarioUpdater_Process(
    ScenarioUpdater_TypeDef *updater);

#endif
