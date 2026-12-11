/*
 * Cooperative playback ownership around backup-gated EEPROM updates.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_LIFECYCLE_H
#define XMAS_UPLOAD_LIFECYCLE_H

#include <stdbool.h>
#include <stdint.h>
#include "scenario_loader.h"
#include "scenario_player.h"

#define UPLOAD_LIFECYCLE_MAINTENANCE_TIMEOUT_MS 5000U

/** @brief Narrow service operations required by the portable coordinator. */
typedef struct
{
    bool (*requiresMaintenance)(void);
    bool (*setMaintenanceReady)(void);
    bool (*cancelMaintenance)(void);
    bool (*isTerminal)(void);
} UploadLifecycleService_TypeDef;

/**
 * @brief Cooperative update/playback ownership state.
 * UNINITIALIZED still permits bounded loader/player service, but never update
 * maintenance, when required service callbacks are absent.
 */
typedef enum
{
    UPLOAD_LIFECYCLE_STATE_UNINITIALIZED = 0,
    UPLOAD_LIFECYCLE_STATE_NORMAL,
    UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER,
    UPLOAD_LIFECYCLE_STATE_UPDATING,
    UPLOAD_LIFECYCLE_STATE_RELOADING
} UploadLifecycleState_TypeDef;

/** @brief Fixed-allocation lifecycle context. */
typedef struct
{
    ScenarioLoader_TypeDef *loader;
    ScenarioPlayer_TypeDef *player;
    UploadLifecycleService_TypeDef service;
    ScenarioLoaderStatus_TypeDef previousLoaderStatus;
    uint32_t maintenanceStartMs;
    uint32_t storageErrorStartMs;
    uint32_t storageRetryMs;
    bool sourceSelected;
    UploadLifecycleState_TypeDef state;
} UploadLifecycle_TypeDef;

/**
 * @brief Initialize lifecycle ownership around existing player and loader.
 * @param lifecycle (UploadLifecycle_TypeDef*) Caller-owned state.
 * @param loader (ScenarioLoader_TypeDef*) Initialized loader retained by caller.
 * @param player (ScenarioPlayer_TypeDef*) Initialized player retained by caller.
 * @param service (const UploadLifecycleService_TypeDef*) Callbacks copied;
 *        incomplete tables select read/playback-only degraded operation.
 * @param storageRetryMs (uint32_t) Delay before retrying terminal read errors.
 */
void UploadLifecycle_Init(UploadLifecycle_TypeDef *lifecycle,
                          ScenarioLoader_TypeDef *loader,
                          ScenarioPlayer_TypeDef *player,
                          const UploadLifecycleService_TypeDef *service,
                          uint32_t storageRetryMs);

/**
 * @brief Advance at most one loader step and one player/ownership step.
 * @param lifecycle (UploadLifecycle_TypeDef*) Initialized state.
 * @param pressEvent (bool) One-shot button event; ignored outside NORMAL.
 * @param nowMs (uint32_t) Monotonic wrapping millisecond tick.
 * @retval (UploadLifecycleState_TypeDef) State after bounded processing.
 */
UploadLifecycleState_TypeDef UploadLifecycle_Process(
    UploadLifecycle_TypeDef *lifecycle, bool pressEvent, uint32_t nowMs);

/** @brief Return whether a validated EEPROM or fallback source is selected. */
bool UploadLifecycle_IsSourceSelected(
    const UploadLifecycle_TypeDef *lifecycle);

#endif
