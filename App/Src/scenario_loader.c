/*
 * Cooperative scenario image cache loader.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_loader.h"
#include <stddef.h>

static bool ScenarioLoader_IsConfigValid(const ScenarioLoader_TypeDef *loader)
{
    return loader != NULL
           && loader->storage.read != NULL
           && loader->storage.capacity >= SCENARIO_IMAGE_CAPACITY
           && loader->cache != NULL
           && loader->cacheLength >= SCENARIO_IMAGE_CAPACITY
           && loader->requiredPixelCount != 0U
           && loader->requiredPixelCount <= SCENARIO_IMAGE_MAX_PIXELS
           && loader->maxReadAttempts != 0U;
}

static bool ScenarioLoader_IsRetriable(StorageStatus_TypeDef status)
{
    return status == STORAGE_STATUS_BUSY
           || status == STORAGE_STATUS_TIMEOUT
           || status == STORAGE_STATUS_IO_ERROR;
}

static void ScenarioLoader_ClearImage(ScenarioLoader_TypeDef *loader)
{
    loader->image.bytes = NULL;
    loader->image.imageLength = 0U;
    loader->image.scenarioCount = 0U;
    loader->image.pixelCount = 0U;
}

void ScenarioLoader_Init(ScenarioLoader_TypeDef *loader,
                         const Storage_InterfaceTypeDef *storage,
                         uint8_t *cache, uint16_t cacheLength,
                         uint8_t requiredPixelCount,
                         uint8_t maxReadAttempts)
{
    if (loader == NULL) {
        return;
    }

    if (storage != NULL) {
        loader->storage = *storage;
    } else {
        loader->storage.read = NULL;
        loader->storage.write = NULL;
        loader->storage.capacity = 0U;
    }
    loader->cache = cache;
    loader->cacheLength = cacheLength;
    loader->requiredPixelCount = requiredPixelCount;
    loader->maxReadAttempts = maxReadAttempts;
    ScenarioLoader_Restart(loader);
}

void ScenarioLoader_Restart(ScenarioLoader_TypeDef *loader)
{
    if (loader == NULL) {
        return;
    }

    ScenarioLoader_ClearImage(loader);
    loader->imageStatus = SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;
    loader->storageStatus = STORAGE_STATUS_OK;
    loader->nextAddress = 0U;
    loader->targetLength = SCENARIO_IMAGE_HEADER_SIZE;
    loader->failedAttempts = 0U;
    loader->status = ScenarioLoader_IsConfigValid(loader)
                     ? SCENARIO_LOADER_STATUS_LOADING_HEADER
                     : SCENARIO_LOADER_STATUS_CONFIG_ERROR;
}

ScenarioLoaderStatus_TypeDef ScenarioLoader_Process(
    ScenarioLoader_TypeDef *loader)
{
    uint16_t remaining;
    uint16_t chunkLength;
    StorageStatus_TypeDef readStatus;

    if (loader == NULL) {
        return SCENARIO_LOADER_STATUS_CONFIG_ERROR;
    }

    if (loader->status != SCENARIO_LOADER_STATUS_LOADING_HEADER
        && loader->status != SCENARIO_LOADER_STATUS_LOADING_BODY) {
        return loader->status;
    }

    remaining = (uint16_t)(loader->targetLength - loader->nextAddress);
    chunkLength = remaining > SCENARIO_LOADER_CHUNK_SIZE
                  ? SCENARIO_LOADER_CHUNK_SIZE : remaining;
    readStatus = loader->storage.read(loader->nextAddress,
                                     &loader->cache[loader->nextAddress],
                                     chunkLength);
    loader->storageStatus = readStatus;

    if (readStatus != STORAGE_STATUS_OK) {
        if (ScenarioLoader_IsRetriable(readStatus)) {
            loader->failedAttempts++;
            if (loader->failedAttempts < loader->maxReadAttempts) {
                return loader->status;
            }
        }
        loader->status = SCENARIO_LOADER_STATUS_STORAGE_ERROR;
        return loader->status;
    }

    loader->failedAttempts = 0U;
    loader->nextAddress = (uint16_t)(loader->nextAddress + chunkLength);

    if (loader->status == SCENARIO_LOADER_STATUS_LOADING_HEADER) {
        uint16_t imageLength;

        loader->imageStatus = ScenarioImage_ValidateHeader(
            loader->cache, SCENARIO_IMAGE_HEADER_SIZE,
            loader->requiredPixelCount, &imageLength);
        if (loader->imageStatus != SCENARIO_IMAGE_STATUS_OK) {
            loader->status = SCENARIO_LOADER_STATUS_INVALID_IMAGE;
            return loader->status;
        }

        loader->targetLength = imageLength;
        loader->status = SCENARIO_LOADER_STATUS_LOADING_BODY;
        return loader->status;
    }

    if (loader->nextAddress == loader->targetLength) {
        loader->imageStatus = ScenarioImage_Validate(
            &loader->image, loader->cache, loader->targetLength,
            loader->requiredPixelCount);
        loader->status = loader->imageStatus == SCENARIO_IMAGE_STATUS_OK
                         ? SCENARIO_LOADER_STATUS_VALID
                         : SCENARIO_LOADER_STATUS_INVALID_IMAGE;
    }

    return loader->status;
}

const ScenarioImage_TypeDef *ScenarioLoader_GetImage(
    const ScenarioLoader_TypeDef *loader)
{
    if (loader == NULL || loader->status != SCENARIO_LOADER_STATUS_VALID) {
        return NULL;
    }

    return &loader->image;
}
