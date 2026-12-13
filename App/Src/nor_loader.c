/*
 * Read-only dual-slot scenario loader.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_loader.h"

#include <string.h>

#define NOR_LOADER_FRAME_MS 100U
#define NOR_LOADER_BOOT_MS 4000U
#define NOR_LOADER_SLOT_A 0x7FE000UL
#define NOR_LOADER_SLOT_B 0x7FF000UL

_Static_assert(SCENARIO_IMAGE_CAPACITY % W25Q64_CHUNK_SIZE == 0U,
               "Boot reads require complete chunks");

typedef enum
{
    NOR_LOADER_PROBE,
    NOR_LOADER_COMMIT,
    NOR_LOADER_HEADER,
    NOR_LOADER_IMAGE,
    NOR_LOADER_FINISHED
} NorLoaderState_TypeDef;

/**
 * @brief Small metadata samples kept separately from the single image cache.
 * @param commit Four commit bytes.
 * @param header Serialized header.
 * @param generation Serial used only for ordering reads.
 * @param candidate True after metadata checks, cleared if payload or transport fails.
 * @param validated Result of complete validation, never a cache pointer.
 */
typedef struct
{
    uint8_t commit[SCENARIO_SLOT_COMMIT_SIZE];
    uint8_t header[SCENARIO_SLOT_HEADER_SIZE];
    uint32_t generation;
    bool candidate;
    ScenarioSlot_TypeDef validated;
} NorLoaderRecord_TypeDef;

static NorLoaderRecord_TypeDef records[2];
static uint8_t cache[SCENARIO_IMAGE_CAPACITY];
static ScenarioImage_TypeDef image;
static W25Q64Frame_TypeDef request;
static ScenarioSlotChoice_TypeDef choice;
static NorLoaderState_TypeDef state;
static uint32_t bootMs;
static uint32_t frameMs;
static uint16_t imageOffset;
static uint8_t pixels;
static uint8_t slotIndex;
static bool pending;
static bool retried;
static bool checkingBoth;

void NorLoader_Init(uint32_t nowMs, uint8_t pixelCount)
{
    memset(records, 0, sizeof(records));
    image = (ScenarioImage_TypeDef){0};
    choice = SCENARIO_SLOT_FALLBACK;
    pixels = pixelCount;
    bootMs = nowMs;
    slotIndex = 0U;
    pending = false;
    retried = false;
    checkingBoth = false;
    state = NOR_LOADER_PROBE;
    W25Q64_InitProbe(nowMs);
}

const ScenarioImage_TypeDef *NorLoader_GetImage(void)
{
    return choice == SCENARIO_SLOT_FALLBACK ? NULL : &image;
}

ScenarioSlotChoice_TypeDef NorLoader_GetChoice(void)
{
    return choice;
}

/** @brief Order eligible metadata. A failed candidate is removed before retry. */
static void norLoader_Choose(void)
{
    if (!records[0].candidate && !records[1].candidate) {
        state = NOR_LOADER_FINISHED;
        return;
    }
    checkingBoth = records[0].candidate && records[1].candidate;
    if (checkingBoth) {
        /* Validate the nonpreferred slot first so the usual winner stays cached. */
        ScenarioSlotChoice_TypeDef order = ScenarioSlot_Order(
            records[0].generation, records[1].generation);
        slotIndex = order == SCENARIO_SLOT_B ? 0U : 1U;
    } else {
        slotIndex = records[0].candidate ? 0U : 1U;
    }
    imageOffset = 0U;
    /* If the preferred slot failed, recheck the first slot's original identity. */
    state = records[slotIndex].validated.valid ? NOR_LOADER_COMMIT : NOR_LOADER_IMAGE;
}

/** @brief Complete a metadata scan or discard an unreadable candidate. */
static void norLoader_Advance(void)
{
    if (records[slotIndex].validated.valid) {
        /* Failed while reloading the last remaining candidate. */
        state = NOR_LOADER_FINISHED;
    } else if (state != NOR_LOADER_IMAGE && slotIndex == 0U) {
        slotIndex = 1U;
        state = NOR_LOADER_COMMIT;
    } else {
        norLoader_Choose();
    }
}

/**
 * @brief Transfer one bounded read, rebuilding the in-place frame after a fault.
 * @param nowMs Current millisecond tick.
 * @param transfer Task-owned transport.
 * @param address Absolute byte address.
 * @param length Response length (1..32).
 * @retval Pending, done, or error after one retry.
 */
static W25Q64Result_TypeDef norLoader_Read(uint32_t nowMs, W25Q64Transfer_TypeDef transfer,
                                          uint32_t address, uint8_t length)
{
    if (!pending) {
        if (!W25Q64_PrepareRead(&request, address, length)) {
            return W25Q64_IO_ERROR;
        }
        pending = true;
        frameMs = nowMs;
    }
    W25Q64Result_TypeDef result;
    if (nowMs - frameMs >= NOR_LOADER_FRAME_MS) {
        (void)transfer(NULL);
        result = W25Q64_TIMEOUT;
    } else {
        result = transfer(&request);
    }
    if (result != W25Q64_PENDING) {
        pending = false;
        if (result != W25Q64_DONE && !retried) {
            retried = true;
            return W25Q64_PENDING;
        }
        retried = false;
    }
    return result;
}

bool NorLoader_Process(uint32_t nowMs, W25Q64Transfer_TypeDef transfer)
{
    if (state == NOR_LOADER_FINISHED) {
        return true;
    }
    if (nowMs - bootMs >= NOR_LOADER_BOOT_MS) {
        (void)transfer(NULL);
        state = NOR_LOADER_FINISHED;
        return true;
    }
    if (state == NOR_LOADER_PROBE) {
        W25Q64Result_TypeDef result = W25Q64_ProcessProbe(nowMs, transfer);
        if (result == W25Q64_DONE) {
            retried = false;
            state = NOR_LOADER_COMMIT;
        } else if (result != W25Q64_PENDING) {
            if (retried || result == W25Q64_WRONG_ID) {
                state = NOR_LOADER_FINISHED;
                return true;
            }
            retried = true;
            W25Q64_InitProbe(nowMs);
        }
        return false;
    }

    NorLoaderRecord_TypeDef *record = &records[slotIndex];
    uint32_t address = slotIndex == 0U ? NOR_LOADER_SLOT_A : NOR_LOADER_SLOT_B;
    uint8_t length;
    if (state == NOR_LOADER_COMMIT) {
        address += SCENARIO_SLOT_COMMIT_OFFSET;
        length = SCENARIO_SLOT_COMMIT_SIZE;
    } else if (state == NOR_LOADER_HEADER) {
        length = SCENARIO_SLOT_HEADER_SIZE;
    } else {
        address += SCENARIO_SLOT_IMAGE_OFFSET + imageOffset;
        length = W25Q64_CHUNK_SIZE;
    }
    W25Q64Result_TypeDef result = norLoader_Read(nowMs, transfer, address, length);
    if (result == W25Q64_PENDING) {
        return false;
    }
    const uint8_t *data = &request.bytes[4];
    if (result != W25Q64_DONE) {
        record->candidate = false;
        norLoader_Advance();
    } else if (state == NOR_LOADER_COMMIT) {
        memcpy(record->commit, data, length);
        if (memcmp(record->commit, SCENARIO_SLOT_COMMIT_MAGIC, length) == 0) {
            state = NOR_LOADER_HEADER;
        } else {
            norLoader_Advance();
        }
    } else if (state == NOR_LOADER_HEADER) {
        if (record->validated.valid) {
            state = memcmp(record->header, data, length) == 0
                    ? NOR_LOADER_IMAGE : NOR_LOADER_FINISHED;
        } else {
            memcpy(record->header, data, length);
            record->candidate = ScenarioSlot_ReadGeneration(record->header, record->commit,
                                                            &record->generation);
            norLoader_Advance();
        }
    } else {
        memcpy(&cache[imageOffset], data, length);
        imageOffset += length;
        if (imageOffset == sizeof(cache)) {
            record->validated = ScenarioSlot_Open(&image, record->header, cache,
                                                   record->commit, pixels);
            if (!record->validated.valid) {
                record->candidate = false;
                norLoader_Advance();
            } else if (checkingBoth) {
                checkingBoth = false;
                slotIndex ^= 1U;
                imageOffset = 0U;
            } else {
                choice = ScenarioSlot_Select(records[0].validated, records[1].validated);
                state = NOR_LOADER_FINISHED;
            }
        }
    }
    return state == NOR_LOADER_FINISHED;
}
