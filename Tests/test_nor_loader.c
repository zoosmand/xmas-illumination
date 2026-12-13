/*
 * Host tests for bounded dual-slot discovery and immutable cache publication.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <string.h>
#include "nor_loader.h"

#define BASE 0x7FE000U
#define B 4096U
#define IMAGE 0x100U
#define COMMIT 0x300U

static uint8_t flash[8192];
static unsigned int calls;
static unsigned int reads;
static unsigned int aborts;
static unsigned int failures;
static uint32_t badAddress;
static uint32_t pendingAddress;
static uint32_t firstPayload;
static bool busy;
static bool wrongId;
static bool stall;
static bool corruptReread;
static bool changeGeneration;

/** @brief Serialize a 32-bit test field. */
static void test_Write32(uint8_t *bytes, uint32_t value)
{
    for (unsigned int i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (8U * i));
    }
}

/** @brief Build an END-only image; distinct padding detects mixed cache contents. */
static void test_Build(unsigned int base, uint32_t generation, uint8_t pixels)
{
    static const uint8_t prefix[] = {'X','M','A','S',1,1,1,20,21,0,4,0xA5,20,0,1,0,0};
    uint8_t covered[sizeof(prefix)];
    memcpy(covered, prefix, sizeof(covered));
    covered[7] = pixels;
    uint8_t *slot = &flash[base];
    uint8_t *image = slot + IMAGE;
    memset(image, base == B ? 0xBB : 0xAA, 512);
    memcpy(image, covered, 12);
    test_Write32(image + 12, ScenarioImage_CalculateCrc32(covered, sizeof(covered)));
    memcpy(image + 16, covered + 12, 5);
    memcpy(slot, "XNOR\x01\x00\x00\x02", 8);
    test_Write32(slot + 8, generation);
    test_Write32(slot + 12, ~generation);
    test_Write32(slot + 16, ScenarioImage_CalculateCrc32(image, 512));
    test_Write32(slot + 20, ScenarioImage_CalculateCrc32(slot, 20));
    memcpy(slot + COMMIT, "DONE", 4);
}

/** @brief Model in-place transfers: a pending transaction has already lost its opcode. */
static W25Q64Result_TypeDef test_Transfer(W25Q64Frame_TypeDef *frame)
{
    ++calls;
    if (frame == NULL) {
        ++aborts;
        pendingAddress = 0;
        return W25Q64_IO_ERROR;
    }
    if (pendingAddress == 0) {
        if (frame->bytes[0] == 5) {
            assert(frame->length == 2);
            frame->bytes[1] = busy;
            return W25Q64_DONE;
        }
        if (frame->bytes[0] == 0x9F) {
            assert(frame->length == 4);
            memcpy(frame->bytes + 1, "\xEF\x40\x17", 3);
            if (wrongId) {
                frame->bytes[3] = 0x18;
            }
            return W25Q64_DONE;
        }
        assert(frame->bytes[0] == 3);
        uint32_t address = ((uint32_t)frame->bytes[1] << 16U)
                           | ((uint32_t)frame->bytes[2] << 8U) | frame->bytes[3];
        assert(address >= BASE && address < BASE + sizeof(flash));
        unsigned int offset = address % B;
        assert((offset == 0 && frame->length == 28)
               || (offset == COMMIT && frame->length == 8)
               || (offset >= IMAGE && offset < COMMIT && offset % 32 == 0 && frame->length == 36));
        if (offset >= IMAGE && offset < COMMIT && !firstPayload) {
            firstPayload = address;
        }
        if (changeGeneration && address == BASE && reads > 4U) {
            test_Build(0, 3, 20);
            changeGeneration = false;
        }
        if (corruptReread && address == BASE + IMAGE && reads > 4U) {
            flash[IMAGE + 350] ^= 1U;
            corruptReread = false;
        }
        ++reads;
        memset(frame->bytes, 0xEE, 4);
        if (address == badAddress && failures != 0) {
            --failures;
            return W25Q64_IO_ERROR;
        }
        pendingAddress = address;
        return W25Q64_PENDING;
    }
    if (stall && pendingAddress == badAddress) {
        return W25Q64_PENDING;
    }
    assert(frame->bytes[0] == 0xEE);
    memcpy(frame->bytes + 4, flash + (pendingAddress - BASE), frame->length - 4U);
    pendingAddress = 0;
    return W25Q64_DONE;
}

/** @brief Check every intermediate pass, including tick wrap and post-publication calls. */
static void test_Scan(ScenarioSlotChoice_TypeDef expected)
{
    uint32_t start = UINT32_MAX - 20U;
    calls = reads = aborts = pendingAddress = firstPayload = 0;
    NorLoader_Init(start, 20);
    for (unsigned int i = 0; ; ++i) {
        assert(i <= 4000);
        assert(NorLoader_GetImage() == NULL);
        unsigned int before = calls;
        bool done = NorLoader_Process(start + i, test_Transfer);
        assert(calls <= before + 1U);
        if (done) {
            break;
        }
    }
    assert(NorLoader_GetChoice() == expected);
    const ScenarioImage_TypeDef *view = NorLoader_GetImage();
    unsigned int before = calls;
    assert(NorLoader_Process(start + 5000U, test_Transfer));
    assert(calls == before && NorLoader_GetImage() == view);
    if (expected == SCENARIO_SLOT_FALLBACK) {
        assert(view == NULL);
    } else {
        unsigned int base = expected == SCENARIO_SLOT_B ? B : 0;
        assert(view && view->pixelCount == 20 && view->scenarioCount == 1);
        assert(memcmp(view->bytes, flash + base + IMAGE, 512) == 0);
        flash[base + IMAGE] ^= 1U;
        assert(view->bytes[0] == 'X');
        flash[base + IMAGE] ^= 1U;
    }
}

/** @brief Exercise empty, damaged, incompatible, ambiguous and unreadable devices. */
int main(void)
{
    memset(flash, 0xFF, sizeof(flash));
    test_Scan(SCENARIO_SLOT_FALLBACK);
    assert(reads == 2);
    test_Build(B, 0, 20);
    test_Scan(SCENARIO_SLOT_B);
    test_Build(0, UINT32_MAX, 20);
    test_Scan(SCENARIO_SLOT_B);
    assert(firstPayload == BASE + IMAGE && reads == 36);
    flash[B + COMMIT + 3] = 0xFF;
    test_Scan(SCENARIO_SLOT_A);
    test_Build(B, 0, 16);
    test_Scan(SCENARIO_SLOT_A);
    assert(firstPayload == BASE + IMAGE && reads == 54);
    changeGeneration = true;
    test_Scan(SCENARIO_SLOT_FALLBACK);
    assert(!changeGeneration);
    test_Build(0, UINT32_MAX, 20);
    corruptReread = true;
    test_Scan(SCENARIO_SLOT_FALLBACK);
    assert(!corruptReread);
    test_Build(0, UINT32_MAX, 20);
    test_Build(B, 0, 20);
    flash[B + IMAGE + 511] ^= 1U;
    test_Scan(SCENARIO_SLOT_A);
    flash[IMAGE] ^= 1U;
    test_Scan(SCENARIO_SLOT_FALLBACK);
    test_Build(0, 7, 20);
    test_Build(B, 7, 20);
    flash[B + IMAGE + 511] ^= 1U;
    test_Scan(SCENARIO_SLOT_A);
    flash[B + IMAGE + 511] ^= 1U;
    test_Scan(SCENARIO_SLOT_AMBIGUOUS_A);
    test_Build(B, 0x80000007U, 20);
    test_Scan(SCENARIO_SLOT_AMBIGUOUS_A);
    flash[IMAGE] ^= 1U;
    test_Scan(SCENARIO_SLOT_B);
    test_Build(0, 0x80000008U, 20);
    badAddress = BASE + IMAGE + 480;
    failures = 1;
    test_Scan(SCENARIO_SLOT_A);
    assert(failures == 0 && reads == 37);
    failures = 2;
    test_Scan(SCENARIO_SLOT_B);
    assert(failures == 0);
    stall = true;
    test_Scan(SCENARIO_SLOT_B);
    assert(aborts == 2);
    stall = false;
    badAddress = BASE;
    failures = 2;
    test_Scan(SCENARIO_SLOT_B);
    wrongId = true;
    test_Scan(SCENARIO_SLOT_FALLBACK);
    assert(!reads);
    wrongId = false;
    busy = true;
    test_Scan(SCENARIO_SLOT_FALLBACK);
    assert(!reads && aborts == 2);
    busy = false;
    NorLoader_Init(0, 20);
    assert(!NorLoader_Process(0, test_Transfer));
    assert(!NorLoader_Process(1, test_Transfer));
    assert(!NorLoader_Process(2, test_Transfer));
    assert(NorLoader_Process(4000, test_Transfer));
    assert(!pendingAddress && !NorLoader_GetImage());
    return 0;
}
