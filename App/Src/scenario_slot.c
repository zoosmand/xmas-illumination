/*
 * Portable read-only scenario NOR slot validation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_slot.h"

#include <string.h>
#include "scenario_image.h"

_Static_assert(SCENARIO_IMAGE_CAPACITY == 512U, "NOR v1 requires 512-byte images");

/**
 * @brief Decode an unaligned little-endian field.
 * @param bytes Four accessible bytes.
 * @retval Unsigned field value.
 */
static uint32_t scenarioSlot_Read32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U)
           | ((uint32_t)bytes[2] << 16U) | ((uint32_t)bytes[3] << 24U);
}

ScenarioSlot_TypeDef ScenarioSlot_Validate(const uint8_t *header,
                                          const uint8_t *image,
                                          const uint8_t *commit,
                                          uint8_t pixelCount)
{
    static const uint8_t prefix[] = {'X', 'N', 'O', 'R', 1U, 0U, 0U, 2U};
    const ScenarioSlot_TypeDef invalid = {false, 0U};
    ScenarioImage_TypeDef view;

    if (header == NULL || image == NULL || commit == NULL
        || memcmp(commit, "DONE", SCENARIO_SLOT_COMMIT_SIZE) != 0
        || memcmp(header, prefix, sizeof(prefix)) != 0) {
        return invalid;
    }
    uint32_t generation = scenarioSlot_Read32(&header[8]);
    if (scenarioSlot_Read32(&header[12]) != ~generation
        || scenarioSlot_Read32(&header[20]) != ScenarioImage_CalculateCrc32(header, 20U)
        || scenarioSlot_Read32(&header[16])
           != ScenarioImage_CalculateCrc32(image, SCENARIO_IMAGE_CAPACITY)
        || ScenarioImage_Validate(&view, image, SCENARIO_IMAGE_CAPACITY, pixelCount)
           != SCENARIO_IMAGE_STATUS_OK) {
        return invalid;
    }
    return (ScenarioSlot_TypeDef){true, generation};
}

ScenarioSlotChoice_TypeDef ScenarioSlot_Select(ScenarioSlot_TypeDef a,
                                              ScenarioSlot_TypeDef b)
{
    if (!a.valid) {
        return b.valid ? SCENARIO_SLOT_B : SCENARIO_SLOT_FALLBACK;
    }
    if (!b.valid) {
        return SCENARIO_SLOT_A;
    }
    uint32_t delta = b.generation - a.generation;
    if (delta == 0U || delta == 0x80000000U) {
        return SCENARIO_SLOT_AMBIGUOUS_A;
    }
    return delta < 0x80000000U ? SCENARIO_SLOT_B : SCENARIO_SLOT_A;
}
