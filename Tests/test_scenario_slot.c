/*
 * Host NOR model and scenario slot recovery tests.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <string.h>
#include "scenario_image.h"
#include "scenario_slot.h"

#define SECTOR 4096U
#define PAGE 256U
#define IMAGE SCENARIO_SLOT_IMAGE_OFFSET
#define COMMIT SCENARIO_SLOT_COMMIT_OFFSET

static uint8_t nor[2U * SECTOR];
static uint8_t original[SECTOR];
static uint8_t replacement[SECTOR];
static unsigned int target;
static bool firstInstall;

/** @brief Serialize a four-byte field without using native layout. */
static void test_Write32(uint8_t *bytes, uint32_t value)
{
    for (unsigned int i = 0; i < 4U; ++i) {
        bytes[i] = (uint8_t)(value >> (8U * i));
    }
}

/** @brief Rebuild the outer checksums, including for intentionally bad VM input. */
static void test_Seal(uint8_t *slot)
{
    test_Write32(slot + 16, ScenarioImage_CalculateCrc32(slot + IMAGE, 512));
    test_Write32(slot + 20, ScenarioImage_CalculateCrc32(slot, 20));
}

/** @brief Build a full-length v1 scenario with one-byte instructions on both pages. */
static void test_Build(uint8_t *slot, uint32_t generation, uint8_t opcode)
{
    static const uint8_t imageHeader[] = {
        'X', 'M', 'A', 'S', 1, 1, 1, 20, 0, 2, 4, 0xA5, 0, 0, 0, 0, 20, 0, 236, 1
    };
    static uint8_t covered[508];
    uint8_t *image = slot + IMAGE;
    memset(slot, 0xFF, SECTOR);
    memcpy(slot, "XNOR\x01\x00\x00\x02", 8);
    test_Write32(slot + 8, generation);
    test_Write32(slot + 12, ~generation);
    memcpy(image, imageHeader, sizeof(imageHeader));
    memset(image + 20, opcode, 491);
    image[511] = SCENARIO_OPCODE_END;
    memcpy(covered, image, 12);
    memcpy(covered + 12, image + 16, 496);
    test_Write32(image + 12, ScenarioImage_CalculateCrc32(covered, sizeof(covered)));
    test_Seal(slot);
    memcpy(slot + COMMIT, "DONE", 4);
}

/** @brief Recover using only bytes currently in the simulated device. */
static ScenarioSlot_TypeDef test_Read(const uint8_t *slot)
{
    return ScenarioSlot_Validate(slot, slot + IMAGE, slot + COMMIT, 20);
}

/** @brief Simulate reboot at a cut point; compare every byte of the selected slot. */
static void test_Reboot(void)
{
    ScenarioSlotChoice_TypeDef choice = ScenarioSlot_Select(test_Read(nor), test_Read(nor + SECTOR));
    bool complete = memcmp(nor + target, replacement, SECTOR) == 0;
    unsigned int other = SECTOR - target;
    assert(memcmp(nor + other, original, SECTOR) == 0);
    if (!complete && firstInstall) {
        assert(choice == SCENARIO_SLOT_FALLBACK);
    } else {
        unsigned int expected = complete ? target : other;
        assert(choice == (expected == 0 ? SCENARIO_SLOT_A : SCENARIO_SLOT_B));
        assert(memcmp(nor + expected, complete ? replacement : original, SECTOR) == 0);
    }
}

/** @brief Erase only the inactive aligned sector; cut after every erased byte. */
static bool test_Erase(unsigned int base, bool reverse)
{
    if (base != target || base % SECTOR != 0 || base > sizeof(nor) - SECTOR) {
        return false;
    }
    for (unsigned int i = 0; i < SECTOR; ++i) {
        nor[base + (reverse ? SECTOR - i - 1U : i)] = 0xFF;
        test_Reboot();
    }
    return true;
}

/** @brief Reject illegal page operations; interrupt after each 1-to-0 bit change. */
static bool test_Program(unsigned int address, const uint8_t *data, unsigned int length)
{
    if (data == NULL || address >= sizeof(nor) || address / SECTOR != target / SECTOR
        || length == 0 || length > PAGE - address % PAGE) {
        return false;
    }
    for (unsigned int i = 0; i < length; ++i) {
        if ((nor[address + i] & data[i]) != data[i]) {
            return false;
        }
    }
    for (unsigned int i = 0; i < length; ++i) {
        for (unsigned int bit = 1U; bit <= 128U; bit <<= 1U) {
            if ((nor[address + i] & bit) && !(data[i] & bit)) {
                nor[address + i] &= (uint8_t)~bit;
                test_Reboot();
            }
        }
    }
    return true;
}

/** @brief Verify staging against the expected bytes before issuing the final program. */
static bool test_Commit(void)
{
    const uint8_t *slot = nor + target;
    if (memcmp(slot + COMMIT, "\xFF\xFF\xFF\xFF", 4) != 0
        || memcmp(slot, replacement, COMMIT) != 0
        || !ScenarioSlot_Validate(slot, slot + IMAGE, replacement + COMMIT, 20).valid) {
        return false;
    }
    return test_Program(target + COMMIT, replacement + COMMIT, SCENARIO_SLOT_COMMIT_SIZE);
}

/** @brief Model first installation or replacement with a stale committed destination. */
static void test_Update(unsigned int destination, bool initial, uint32_t generation)
{
    target = destination;
    firstInstall = initial;
    memset(nor, 0xFF, sizeof(nor));
    if (!initial) {
        test_Build(nor + SECTOR - target, generation, SCENARIO_OPCODE_CLEAR);
        test_Build(nor + target, generation - 1U, SCENARIO_OPCODE_CLEAR);
    }
    memcpy(original, nor + SECTOR - target, SECTOR);
    test_Build(replacement, initial ? 0U : generation + 1U, SCENARIO_OPCODE_SHOW);
    test_Reboot();
    assert(!test_Erase(target + 1U, false));
    assert(!test_Erase(SECTOR - target, false));
    assert(test_Erase(target, target != 0));
    for (unsigned int i = 0; i < SECTOR; ++i) {
        assert(nor[target + i] == 0xFF);
    }
    assert(!test_Program(target + 255, replacement, 2));
    assert(!test_Program(SECTOR - target, replacement, 1));
    assert(!test_Program(sizeof(nor), replacement, 1));
    assert(test_Program(target, replacement, SCENARIO_SLOT_HEADER_SIZE));
    assert(!test_Program(target, (const uint8_t *)"\xFF", 1));
    for (unsigned int pos = IMAGE; pos < COMMIT; pos += PAGE) {
        assert(test_Program(target + pos, replacement + pos, PAGE));
    }
    assert(memcmp(nor + target, replacement, COMMIT) == 0);
    assert(!test_Read(nor + target).valid);
    /* Inject a bad readback, then restore the simulated snapshot, not a NOR write. */
    nor[target + IMAGE + 300] ^= 1U;
    assert(!test_Commit());
    assert(memcmp(nor + target + COMMIT, "\xFF\xFF\xFF\xFF", 4) == 0);
    test_Reboot();
    nor[target + IMAGE + 300] ^= 1U;
    assert(test_Commit());
    assert(memcmp(nor + target, replacement, SECTOR) == 0);
    test_Reboot();
}

/** @brief Check an independently encoded short image and single-bit corruption. */
static void test_Vector(void)
{
    static const uint8_t header[] = {
        0x58,0x4E,0x4F,0x52,1,0,0,2,0x78,0x56,0x34,0x12,0x87,0xA9,0xCB,0xED,
        0x87,0x14,0x79,0xF4,0x05,0x0E,0xE1,0xDC
    };
    static const uint8_t image[] = {
        0x58,0x4D,0x41,0x53,1,1,1,20,21,0,4,0xA5,0x67,0x2B,0x25,0x0C,20,0,1,0,0
    };
    memset(nor, 0xFF, sizeof(nor));
    memcpy(nor, header, sizeof(header));
    memcpy(nor + IMAGE, image, sizeof(image));
    memcpy(nor + COMMIT, "DONE", 4);
    assert(test_Read(nor).valid && test_Read(nor).generation == 0x12345678U);
    assert(!ScenarioSlot_Validate(nor, nor + IMAGE, nor + COMMIT, 16).valid);
    assert(!ScenarioSlot_Validate(NULL, nor + IMAGE, nor + COMMIT, 20).valid);
    for (unsigned int i = 0; i < COMMIT + 4; ++i) {
        if (i >= sizeof(header) && i < IMAGE) {
            continue;
        }
        for (unsigned int bit = 1; bit <= 128; bit <<= 1U) {
            nor[i] ^= (uint8_t)bit;
            assert(!test_Read(nor).valid);
            nor[i] ^= (uint8_t)bit;
        }
    }
    for (unsigned int i = 0; i < 16; ++i) {
        nor[i] ^= 1U;
        test_Seal(nor);
        assert(!test_Read(nor).valid);
        nor[i] ^= 1U;
    }
}

/** @brief Verify ordering, bad newer candidates and all modeled power cuts. */
int main(void)
{
    test_Vector();
    test_Build(nor, 4, SCENARIO_OPCODE_CLEAR);
    test_Build(nor + SECTOR, 5, 0xFF);
    assert(!test_Read(nor + SECTOR).valid);
    assert(ScenarioSlot_Select(test_Read(nor), test_Read(nor + SECTOR)) == SCENARIO_SLOT_A);
    test_Build(nor + SECTOR, 5, SCENARIO_OPCODE_SHOW);
    nor[SECTOR + IMAGE + 12] ^= 1U;
    test_Seal(nor + SECTOR);
    assert(!test_Read(nor + SECTOR).valid);
    ScenarioSlot_TypeDef a = {true, 0};
    ScenarioSlot_TypeDef b = {true, 0x80000000U};
    assert(ScenarioSlot_Select(a, a) == SCENARIO_SLOT_AMBIGUOUS_A);
    assert(ScenarioSlot_Select(a, b) == SCENARIO_SLOT_AMBIGUOUS_A);
    assert(ScenarioSlot_Select(b, a) == SCENARIO_SLOT_AMBIGUOUS_A);
    test_Update(0, true, 0);
    test_Update(SECTOR, false, 42);
    test_Update(0, false, UINT32_MAX);
    return 0;
}
