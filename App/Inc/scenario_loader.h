/*
 * Cooperative scenario image cache loader.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_LOADER_H
#define XMAS_SCENARIO_LOADER_H

#include <stdint.h>
#include "scenario_image.h"
#include "storage.h"

#define SCENARIO_LOADER_CHUNK_SIZE 16U

/**
  * @brief Cooperative loader state.
  */
typedef enum
{
    SCENARIO_LOADER_STATUS_UNINITIALIZED = 0,
    SCENARIO_LOADER_STATUS_LOADING_HEADER,
    SCENARIO_LOADER_STATUS_LOADING_BODY,
    SCENARIO_LOADER_STATUS_VALID,
    SCENARIO_LOADER_STATUS_INVALID_IMAGE,
    SCENARIO_LOADER_STATUS_STORAGE_ERROR,
    SCENARIO_LOADER_STATUS_CONFIG_ERROR
} ScenarioLoaderStatus_TypeDef;

/**
  * @brief State for one caller-owned cache and storage source.
  * @param storage (Storage_InterfaceTypeDef) Copied bounded storage interface.
  * @param cache (uint8_t*) Caller-owned 512-byte image cache.
  * @param image (ScenarioImage_TypeDef) Validated immutable cache view.
  * @param imageStatus (ScenarioImageStatus_TypeDef) Last validation result.
  * @param storageStatus (StorageStatus_TypeDef) Last storage callback result.
  * @param nextAddress (uint16_t) First byte not yet loaded.
  * @param targetLength (uint16_t) Header size, then declared image length.
  * @param cacheLength (uint16_t) Accessible caller cache length.
  * @param requiredPixelCount (uint8_t) Exact configured strip pixel count.
  * @param failedAttempts (uint8_t) Consecutive failures for the current chunk.
  * @param maxReadAttempts (uint8_t) Maximum attempts before terminal failure.
  * @param status (ScenarioLoaderStatus_TypeDef) Current loader state.
  */
typedef struct
{
    Storage_InterfaceTypeDef storage;
    uint8_t *cache;
    ScenarioImage_TypeDef image;
    ScenarioImageStatus_TypeDef imageStatus;
    StorageStatus_TypeDef storageStatus;
    uint16_t nextAddress;
    uint16_t targetLength;
    uint16_t cacheLength;
    uint8_t requiredPixelCount;
    uint8_t failedAttempts;
    uint8_t maxReadAttempts;
    ScenarioLoaderStatus_TypeDef status;
} ScenarioLoader_TypeDef;

/**
  * @brief Initialize and start loading a scenario image from address zero.
  *
  * This function performs no storage access. The storage interface is copied;
  * the cache remains caller-owned and must remain valid for the loader lifetime.
  *
  * @param loader (ScenarioLoader_TypeDef*) Loader state; must not be NULL.
  * @param storage (const Storage_InterfaceTypeDef*) Readable 512-byte storage.
  * @param cache (uint8_t*) Cache with at least 512 accessible bytes.
  * @param cacheLength (uint16_t) Accessible cache size.
  * @param requiredPixelCount (uint8_t) Exact configured strip pixel count.
  * @param maxReadAttempts (uint8_t) Attempts allowed for one failing chunk.
  */
void ScenarioLoader_Init(ScenarioLoader_TypeDef *loader,
                         const Storage_InterfaceTypeDef *storage,
                         uint8_t *cache, uint16_t cacheLength,
                         uint8_t requiredPixelCount,
                         uint8_t maxReadAttempts);

/**
  * @brief Restart loading with the existing configuration.
  *
  * Restart invalidates every image view previously returned by
  * ScenarioLoader_GetImage(). Execution from the cache must stop first.
  *
  * @param loader (ScenarioLoader_TypeDef*) Initialized loader state.
  */
void ScenarioLoader_Restart(ScenarioLoader_TypeDef *loader);

/**
  * @brief Perform at most one read of at most 16 bytes and advance validation.
  * @param loader (ScenarioLoader_TypeDef*) Initialized loader state.
  * @retval (ScenarioLoaderStatus_TypeDef) State after this service call.
  */
ScenarioLoaderStatus_TypeDef ScenarioLoader_Process(
    ScenarioLoader_TypeDef *loader);

/**
  * @brief Return the validated image after successful loading.
  *
  * The view remains valid only until ScenarioLoader_Restart() is called.
  *
  * @param loader (const ScenarioLoader_TypeDef*) Loader state.
  * @retval (const ScenarioImage_TypeDef*) Image view, or NULL unless VALID.
  */
const ScenarioImage_TypeDef *ScenarioLoader_GetImage(
    const ScenarioLoader_TypeDef *loader);

#endif
