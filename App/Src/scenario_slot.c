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

bool ScenarioSlot_ReadGeneration(const uint8_t *header, const uint8_t *commit,
                                 uint32_t *generation)
{
    static const uint8_t prefix[] = {'X', 'N', 'O', 'R', 1U, 0U, 0U, 2U};
    if (header == NULL || generation == NULL || commit == NULL
        || memcmp(commit, SCENARIO_SLOT_COMMIT_MAGIC, SCENARIO_SLOT_COMMIT_SIZE) != 0
        || memcmp(header, prefix, sizeof(prefix)) != 0) {
        return false;
    }
    uint32_t serial = scenarioSlot_Read32(&header[8]);
    if (scenarioSlot_Read32(&header[12]) != ~serial
        || scenarioSlot_Read32(&header[20]) != ScenarioImage_CalculateCrc32(header, 20U)) {
        return false;
    }
    *generation = serial;
    return true;
}

ScenarioSlot_TypeDef ScenarioSlot_Validate(const uint8_t *header,
                                          const uint8_t *image,
                                          const uint8_t *commit,
                                          uint8_t pixelCount)
{
    ScenarioImage_TypeDef view;
    return ScenarioSlot_Open(&view, header, image, commit, pixelCount);
}

ScenarioSlot_TypeDef ScenarioSlot_Open(ScenarioImage_TypeDef *view,
                                      const uint8_t *header, const uint8_t *image,
                                      const uint8_t *commit, uint8_t pixelCount)
{
    const ScenarioSlot_TypeDef invalid = {false, 0U};
    uint32_t generation;

    if (view == NULL) {
        return invalid;
    }
    *view = (ScenarioImage_TypeDef){0};

    if (image == NULL || !ScenarioSlot_ReadGeneration(header, commit, &generation)
        || scenarioSlot_Read32(&header[16])
           != ScenarioImage_CalculateCrc32(image, SCENARIO_IMAGE_CAPACITY)
        || ScenarioImage_Validate(view, image, SCENARIO_IMAGE_CAPACITY, pixelCount)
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
    return ScenarioSlot_Order(a.generation, b.generation);
}

ScenarioSlotChoice_TypeDef ScenarioSlot_Order(uint32_t a, uint32_t b)
{
    uint32_t delta = b - a;
    if (delta == 0U || delta == 0x80000000U) {
        return SCENARIO_SLOT_AMBIGUOUS_A;
    }
    return delta < 0x80000000U ? SCENARIO_SLOT_B : SCENARIO_SLOT_A;
}
