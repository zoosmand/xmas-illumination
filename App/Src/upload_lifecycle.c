/*
 * Cooperative playback ownership around backup-gated EEPROM updates.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "upload_lifecycle.h"
#include <stddef.h>

static bool uploadLifecycle_HasPlayerAndLoader(
    const UploadLifecycle_TypeDef *lifecycle)
{
    return lifecycle != NULL && lifecycle->loader != NULL
        && lifecycle->player != NULL;
}

static bool uploadLifecycle_IsConfigValid(
    const UploadLifecycle_TypeDef *lifecycle)
{
    return uploadLifecycle_HasPlayerAndLoader(lifecycle)
        && lifecycle->service.requiresMaintenance != NULL
        && lifecycle->service.setMaintenanceReady != NULL
        && lifecycle->service.cancelMaintenance != NULL
        && lifecycle->service.isTerminal != NULL;
}

static void uploadLifecycle_RestartLoader(
    UploadLifecycle_TypeDef *lifecycle)
{
    ScenarioLoader_Restart(lifecycle->loader);
    lifecycle->previousLoaderStatus = SCENARIO_LOADER_STATUS_UNINITIALIZED;
    lifecycle->sourceSelected = false;
    lifecycle->state = UPLOAD_LIFECYCLE_STATE_RELOADING;
}

static void uploadLifecycle_ProcessLoader(UploadLifecycle_TypeDef *lifecycle,
                                          uint32_t nowMs)
{
    ScenarioLoaderStatus_TypeDef loaderStatus
        = ScenarioLoader_Process(lifecycle->loader);

    if (loaderStatus != lifecycle->previousLoaderStatus) {
        lifecycle->previousLoaderStatus = loaderStatus;
        if (loaderStatus == SCENARIO_LOADER_STATUS_VALID) {
            const ScenarioImage_TypeDef *image
                = ScenarioLoader_GetImage(lifecycle->loader);

            if (image != NULL) {
                ScenarioPlayer_SetImage(lifecycle->player, image);
            } else {
                ScenarioPlayer_UseFallback(lifecycle->player);
            }
            lifecycle->sourceSelected = true;
            lifecycle->state = UPLOAD_LIFECYCLE_STATE_NORMAL;
        } else if (loaderStatus == SCENARIO_LOADER_STATUS_INVALID_IMAGE) {
            ScenarioPlayer_UseFallback(lifecycle->player);
            lifecycle->sourceSelected = true;
            lifecycle->state = UPLOAD_LIFECYCLE_STATE_NORMAL;
        } else if (loaderStatus == SCENARIO_LOADER_STATUS_STORAGE_ERROR) {
            lifecycle->storageErrorStartMs = nowMs;
            if (!lifecycle->sourceSelected
                || !lifecycle->player->usingFallback) {
                ScenarioPlayer_UseFallback(lifecycle->player);
                lifecycle->sourceSelected = true;
            }
            lifecycle->state = UPLOAD_LIFECYCLE_STATE_NORMAL;
        }
    }

    if (loaderStatus == SCENARIO_LOADER_STATUS_STORAGE_ERROR
        && (uint32_t)(nowMs - lifecycle->storageErrorStartMs)
           >= lifecycle->storageRetryMs) {
        ScenarioLoader_Restart(lifecycle->loader);
        lifecycle->storageErrorStartMs = nowMs;
    }
}

void UploadLifecycle_Init(UploadLifecycle_TypeDef *lifecycle,
                          ScenarioLoader_TypeDef *loader,
                          ScenarioPlayer_TypeDef *player,
                          const UploadLifecycleService_TypeDef *service,
                          uint32_t storageRetryMs)
{
    if (lifecycle == NULL) {
        return;
    }

    lifecycle->loader = loader;
    lifecycle->player = player;
    lifecycle->previousLoaderStatus = SCENARIO_LOADER_STATUS_UNINITIALIZED;
    lifecycle->maintenanceStartMs = 0U;
    lifecycle->storageErrorStartMs = 0U;
    lifecycle->storageRetryMs = storageRetryMs;
    lifecycle->sourceSelected = false;
    if (service != NULL) {
        lifecycle->service = *service;
    } else {
        lifecycle->service.requiresMaintenance = NULL;
        lifecycle->service.setMaintenanceReady = NULL;
        lifecycle->service.cancelMaintenance = NULL;
        lifecycle->service.isTerminal = NULL;
    }
    lifecycle->state = uploadLifecycle_IsConfigValid(lifecycle)
        ? UPLOAD_LIFECYCLE_STATE_NORMAL
        : UPLOAD_LIFECYCLE_STATE_UNINITIALIZED;
}

UploadLifecycleState_TypeDef UploadLifecycle_Process(
    UploadLifecycle_TypeDef *lifecycle, bool pressEvent, uint32_t nowMs)
{
    ScenarioPlayerState_TypeDef playerState;
    bool acceptPress;

    if (!uploadLifecycle_HasPlayerAndLoader(lifecycle)) {
        return UPLOAD_LIFECYCLE_STATE_UNINITIALIZED;
    }
    if (!uploadLifecycle_IsConfigValid(lifecycle)) {
        uploadLifecycle_ProcessLoader(lifecycle, nowMs);
        lifecycle->state = UPLOAD_LIFECYCLE_STATE_UNINITIALIZED;
        if (lifecycle->sourceSelected) {
            (void)ScenarioPlayer_Process(lifecycle->player, pressEvent, nowMs);
        }
        return lifecycle->state;
    }

    acceptPress = lifecycle->state == UPLOAD_LIFECYCLE_STATE_NORMAL;
    if (lifecycle->state == UPLOAD_LIFECYCLE_STATE_NORMAL
        && lifecycle->service.requiresMaintenance()) {
        acceptPress = false;
        ScenarioPlayer_StopAfterBlack(lifecycle->player);
        lifecycle->maintenanceStartMs = nowMs;
        lifecycle->state = UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER;
    } else if (lifecycle->state == UPLOAD_LIFECYCLE_STATE_UPDATING
               && lifecycle->service.isTerminal()) {
        uploadLifecycle_RestartLoader(lifecycle);
    }

    if (lifecycle->state == UPLOAD_LIFECYCLE_STATE_NORMAL
        || lifecycle->state == UPLOAD_LIFECYCLE_STATE_RELOADING) {
        uploadLifecycle_ProcessLoader(lifecycle, nowMs);
    }

    if (!lifecycle->sourceSelected
        && lifecycle->state != UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER
        && lifecycle->state != UPLOAD_LIFECYCLE_STATE_UPDATING) {
        return lifecycle->state;
    }

    playerState = ScenarioPlayer_Process(
        lifecycle->player,
        acceptPress && lifecycle->state == UPLOAD_LIFECYCLE_STATE_NORMAL
            ? pressEvent : false,
        nowMs);

    if (lifecycle->state == UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER) {
        if (playerState == SCENARIO_PLAYER_STATE_STOPPED
            && lifecycle->service.setMaintenanceReady()) {
            lifecycle->state = UPLOAD_LIFECYCLE_STATE_UPDATING;
        } else if ((playerState == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE
                    || playerState == SCENARIO_PLAYER_STATE_ERROR
                    || (uint32_t)(nowMs - lifecycle->maintenanceStartMs)
                       >= UPLOAD_LIFECYCLE_MAINTENANCE_TIMEOUT_MS)
                   && lifecycle->service.cancelMaintenance()) {
            uploadLifecycle_RestartLoader(lifecycle);
        }
    }

    return lifecycle->state;
}

bool UploadLifecycle_IsSourceSelected(
    const UploadLifecycle_TypeDef *lifecycle)
{
    return lifecycle != NULL && lifecycle->sourceSelected;
}
