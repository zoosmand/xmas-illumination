/*
 * Host tests for the cooperative scenario image loader.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "scenario_loader.h"

#define TARGET_PIXELS 16U
#define MAX_READ_LOG 64U

static const uint8_t documentedImage[] = {
    0x58U, 0x4DU, 0x41U, 0x53U, 0x01U, 0x01U, 0x02U, 0x10U,
    0x2AU, 0x00U, 0x04U, 0xA5U, 0xE0U, 0x83U, 0xADU, 0xADU,
    0x18U, 0x00U, 0x0CU, 0x00U, 0x24U, 0x00U, 0x06U, 0x00U,
    0x07U, 0x00U, 0x02U, 0xFFU, 0x00U, 0x00U, 0x04U, 0x05U,
    0xE8U, 0x03U, 0x08U, 0x00U, 0x02U, 0x00U, 0xFFU, 0x00U,
    0x04U, 0x00U
};

typedef struct
{
    const uint8_t *bytes;
    uint16_t length;
    uint16_t addresses[MAX_READ_LOG];
    uint16_t lengths[MAX_READ_LOG];
    uint16_t callCount;
    uint16_t failAddress;
    uint8_t failuresRemaining;
    StorageStatus_TypeDef failureStatus;
} FakeStorage_TypeDef;

static FakeStorage_TypeDef fakeStorage;

static void writeU16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void writeU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static void refreshCrc(uint8_t *image)
{
    uint8_t covered[SCENARIO_IMAGE_CAPACITY - 4U];
    uint16_t imageLength = (uint16_t)((uint16_t)image[8]
                           | ((uint16_t)image[9] << 8U));
    uint16_t secondLength = (uint16_t)(imageLength - SCENARIO_IMAGE_HEADER_SIZE);
    uint32_t crc;

    memcpy(covered, image, 12U);
    memcpy(&covered[12], &image[SCENARIO_IMAGE_HEADER_SIZE], secondLength);
    crc = ScenarioImage_CalculateCrc32(covered,
                                       (uint16_t)(12U + secondLength));
    writeU32(&image[12], crc);
}

static void buildMaximumImage(uint8_t *image)
{
    memset(image, SCENARIO_OPCODE_CLEAR, SCENARIO_IMAGE_CAPACITY);
    image[0] = 0x58U;
    image[1] = 0x4DU;
    image[2] = 0x41U;
    image[3] = 0x53U;
    image[4] = SCENARIO_IMAGE_STORAGE_VERSION;
    image[5] = SCENARIO_IMAGE_INSTRUCTION_VERSION;
    image[6] = 1U;
    image[7] = TARGET_PIXELS;
    writeU16(&image[8], SCENARIO_IMAGE_CAPACITY);
    image[10] = SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE;
    image[11] = SCENARIO_IMAGE_VALID_MARKER;
    writeU16(&image[16], 20U);
    writeU16(&image[18], 492U);
    image[SCENARIO_IMAGE_CAPACITY - 1U] = SCENARIO_OPCODE_END;
    refreshCrc(image);
}

static StorageStatus_TypeDef fakeRead(uint16_t address, uint8_t *data,
                                      uint16_t length)
{
    uint16_t callIndex = fakeStorage.callCount;

    assert(callIndex < MAX_READ_LOG);
    fakeStorage.addresses[callIndex] = address;
    fakeStorage.lengths[callIndex] = length;
    fakeStorage.callCount++;
    assert(length <= SCENARIO_LOADER_CHUNK_SIZE);

    if (address == fakeStorage.failAddress
        && fakeStorage.failuresRemaining != 0U) {
        fakeStorage.failuresRemaining--;
        return fakeStorage.failureStatus;
    }

    if ((uint32_t)address + length > fakeStorage.length) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }

    memcpy(data, &fakeStorage.bytes[address], length);
    return STORAGE_STATUS_OK;
}

static StorageStatus_TypeDef fakeWrite(uint16_t address, const uint8_t *data,
                                       uint16_t length)
{
    (void)address;
    (void)data;
    (void)length;
    assert(false);
    return STORAGE_STATUS_WRITE_PROTECTED;
}

static Storage_InterfaceTypeDef makeStorage(const uint8_t *bytes,
                                            uint16_t length)
{
    Storage_InterfaceTypeDef storage;

    memset(&fakeStorage, 0, sizeof(fakeStorage));
    fakeStorage.bytes = bytes;
    fakeStorage.length = length;
    fakeStorage.failAddress = UINT16_MAX;
    fakeStorage.failureStatus = STORAGE_STATUS_OK;
    storage.read = fakeRead;
    storage.write = fakeWrite;
    storage.capacity = SCENARIO_IMAGE_CAPACITY;
    return storage;
}

static ScenarioLoaderStatus_TypeDef runToTerminal(ScenarioLoader_TypeDef *loader,
                                                   uint16_t maxCalls)
{
    uint16_t callIndex;

    for (callIndex = 0U; callIndex < maxCalls; callIndex++) {
        ScenarioLoaderStatus_TypeDef status = ScenarioLoader_Process(loader);

        if (status != SCENARIO_LOADER_STATUS_LOADING_HEADER
            && status != SCENARIO_LOADER_STATUS_LOADING_BODY) {
            return status;
        }
    }

    assert(false);
    return SCENARIO_LOADER_STATUS_CONFIG_ERROR;
}

static void testSuccessfulChunkedLoad(void)
{
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    Storage_InterfaceTypeDef storage = makeStorage(
        documentedImage, sizeof(documentedImage));
    ScenarioLoader_TypeDef loader;
    const ScenarioImage_TypeDef *image;
    uint16_t readsBeforeTerminalCall;

    memset(cache, 0, sizeof(cache));
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 3U);
    assert(loader.status == SCENARIO_LOADER_STATUS_LOADING_HEADER);
    assert(ScenarioLoader_GetImage(&loader) == NULL);

    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_BODY);
    assert(fakeStorage.callCount == 1U);
    assert(fakeStorage.addresses[0] == 0U);
    assert(fakeStorage.lengths[0] == 16U);

    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_BODY);
    assert(fakeStorage.callCount == 2U);
    assert(fakeStorage.addresses[1] == 16U);
    assert(fakeStorage.lengths[1] == 16U);

    assert(ScenarioLoader_Process(&loader) == SCENARIO_LOADER_STATUS_VALID);
    assert(fakeStorage.callCount == 3U);
    assert(fakeStorage.addresses[2] == 32U);
    assert(fakeStorage.lengths[2] == 10U);
    assert(loader.nextAddress == sizeof(documentedImage));
    assert(memcmp(cache, documentedImage, sizeof(documentedImage)) == 0);

    image = ScenarioLoader_GetImage(&loader);
    assert(image != NULL);
    assert(image->bytes == cache);
    assert(image->imageLength == sizeof(documentedImage));
    assert(image->scenarioCount == 2U);

    readsBeforeTerminalCall = fakeStorage.callCount;
    assert(ScenarioLoader_Process(&loader) == SCENARIO_LOADER_STATUS_VALID);
    assert(fakeStorage.callCount == readsBeforeTerminalCall);
}

static void testMaximumImageReadsExactCapacity(void)
{
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    ScenarioLoader_TypeDef loader;
    Storage_InterfaceTypeDef storage;
    uint16_t callIndex;

    buildMaximumImage(source);
    storage = makeStorage(source, sizeof(source));
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 3U);

    assert(runToTerminal(&loader, 40U) == SCENARIO_LOADER_STATUS_VALID);
    assert(fakeStorage.callCount == 32U);
    assert(loader.nextAddress == SCENARIO_IMAGE_CAPACITY);
    assert(memcmp(cache, source, sizeof(source)) == 0);
    for (callIndex = 0U; callIndex < fakeStorage.callCount; callIndex++) {
        assert(fakeStorage.addresses[callIndex]
               == (uint16_t)(callIndex * SCENARIO_LOADER_CHUNK_SIZE));
        assert(fakeStorage.lengths[callIndex] == SCENARIO_LOADER_CHUNK_SIZE);
    }
}

static void testInvalidHeaderStopsAfterOneRead(void)
{
    uint8_t invalidImage[sizeof(documentedImage)];
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    ScenarioLoader_TypeDef loader;
    Storage_InterfaceTypeDef storage;

    memcpy(invalidImage, documentedImage, sizeof(invalidImage));
    invalidImage[0] = 0U;
    storage = makeStorage(invalidImage, sizeof(invalidImage));
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 3U);

    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_INVALID_IMAGE);
    assert(loader.imageStatus == SCENARIO_IMAGE_STATUS_INVALID_MAGIC);
    assert(fakeStorage.callCount == 1U);
    assert(loader.nextAddress == SCENARIO_IMAGE_HEADER_SIZE);
    assert(ScenarioLoader_GetImage(&loader) == NULL);
}

static void testInvalidBodyAfterExactLoad(void)
{
    uint8_t invalidImage[sizeof(documentedImage)];
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    ScenarioLoader_TypeDef loader;
    Storage_InterfaceTypeDef storage;

    memcpy(invalidImage, documentedImage, sizeof(invalidImage));
    invalidImage[12] ^= 1U;
    storage = makeStorage(invalidImage, sizeof(invalidImage));
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 3U);

    assert(runToTerminal(&loader, 4U)
           == SCENARIO_LOADER_STATUS_INVALID_IMAGE);
    assert(loader.imageStatus == SCENARIO_IMAGE_STATUS_CRC_MISMATCH);
    assert(fakeStorage.callCount == 3U);
    assert(loader.nextAddress == sizeof(documentedImage));
}

static void testTransientFailuresRetrySameChunk(void)
{
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    Storage_InterfaceTypeDef storage = makeStorage(
        documentedImage, sizeof(documentedImage));
    ScenarioLoader_TypeDef loader;

    fakeStorage.failAddress = 16U;
    fakeStorage.failuresRemaining = 2U;
    fakeStorage.failureStatus = STORAGE_STATUS_BUSY;
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 3U);

    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_BODY);
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_BODY);
    assert(loader.nextAddress == 16U);
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_BODY);
    assert(loader.nextAddress == 16U);
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_BODY);
    assert(loader.nextAddress == 32U);
    assert(fakeStorage.addresses[1] == 16U);
    assert(fakeStorage.addresses[2] == 16U);
    assert(fakeStorage.addresses[3] == 16U);
    assert(loader.failedAttempts == 0U);
    assert(runToTerminal(&loader, 2U) == SCENARIO_LOADER_STATUS_VALID);
}

static void testBoundedStorageFailureAndRestart(void)
{
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    Storage_InterfaceTypeDef storage = makeStorage(
        documentedImage, sizeof(documentedImage));
    ScenarioLoader_TypeDef loader;
    uint16_t readsAtFailure;

    fakeStorage.failAddress = 0U;
    fakeStorage.failuresRemaining = 3U;
    fakeStorage.failureStatus = STORAGE_STATUS_TIMEOUT;
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 2U);

    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_LOADING_HEADER);
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_STORAGE_ERROR);
    assert(loader.storageStatus == STORAGE_STATUS_TIMEOUT);
    assert(loader.nextAddress == 0U);
    readsAtFailure = fakeStorage.callCount;
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_STORAGE_ERROR);
    assert(fakeStorage.callCount == readsAtFailure);

    fakeStorage.failuresRemaining = 0U;
    ScenarioLoader_Restart(&loader);
    assert(loader.status == SCENARIO_LOADER_STATUS_LOADING_HEADER);
    assert(loader.nextAddress == 0U);
    assert(loader.image.bytes == NULL);
    assert(runToTerminal(&loader, 3U) == SCENARIO_LOADER_STATUS_VALID);
}

static void testNonRetriableFailureAndConfigErrors(void)
{
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    Storage_InterfaceTypeDef storage = makeStorage(
        documentedImage, sizeof(documentedImage));
    ScenarioLoader_TypeDef loader;

    fakeStorage.failAddress = 0U;
    fakeStorage.failuresRemaining = 1U;
    fakeStorage.failureStatus = STORAGE_STATUS_OUT_OF_RANGE;
    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 3U);
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_STORAGE_ERROR);
    assert(fakeStorage.callCount == 1U);

    ScenarioLoader_Init(&loader, NULL, cache, sizeof(cache), TARGET_PIXELS, 3U);
    assert(loader.status == SCENARIO_LOADER_STATUS_CONFIG_ERROR);
    assert(ScenarioLoader_Process(&loader)
           == SCENARIO_LOADER_STATUS_CONFIG_ERROR);

    storage = makeStorage(documentedImage, sizeof(documentedImage));
    ScenarioLoader_Init(&loader, &storage, cache,
                        SCENARIO_IMAGE_CAPACITY - 1U, TARGET_PIXELS, 3U);
    assert(loader.status == SCENARIO_LOADER_STATUS_CONFIG_ERROR);

    ScenarioLoader_Init(&loader, &storage, cache, sizeof(cache),
                        TARGET_PIXELS, 0U);
    assert(loader.status == SCENARIO_LOADER_STATUS_CONFIG_ERROR);
}

int main(void)
{
    testSuccessfulChunkedLoad();
    testMaximumImageReadsExactCapacity();
    testInvalidHeaderStopsAfterOneRead();
    testInvalidBodyAfterExactLoad();
    testTransientFailuresRetrySameChunk();
    testBoundedStorageFailureAndRestart();
    testNonRetriableFailureAndConfigErrors();
    return 0;
}
