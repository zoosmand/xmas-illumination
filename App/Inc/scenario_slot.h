/*
 * Portable read-only scenario NOR slot validation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_SLOT_H
#define XMAS_SCENARIO_SLOT_H

#include <stdbool.h>
#include <stdint.h>

#define SCENARIO_SLOT_HEADER_SIZE   24U
#define SCENARIO_SLOT_IMAGE_OFFSET  0x100U
#define SCENARIO_SLOT_COMMIT_OFFSET 0x300U
#define SCENARIO_SLOT_COMMIT_SIZE   4U

/**
 * @brief Validation result only; not a persistent representation or cache.
 * @param valid True only after validating the container and inner image.
 * @param generation Serial number, meaningful only if valid.
 */
typedef struct
{
    bool valid;
    uint32_t generation;
} ScenarioSlot_TypeDef;

typedef enum
{
    SCENARIO_SLOT_FALLBACK,
    SCENARIO_SLOT_A,
    SCENARIO_SLOT_B,
    SCENARIO_SLOT_AMBIGUOUS_A
} ScenarioSlotChoice_TypeDef;

/**
 * @brief Validate one complete set of immutable samples without retaining pointers.
 * @param header 24 bytes from offset zero.
 * @param image 512 bytes from offset 0x100, including padding.
 * @param commit Four bytes from offset 0x300.
 * @param pixelCount Required physical pixel count.
 * @retval Invalid for missing samples (NULL) or any failed check.
 */
ScenarioSlot_TypeDef ScenarioSlot_Validate(const uint8_t *header,
                                          const uint8_t *image,
                                          const uint8_t *commit,
                                          uint8_t pixelCount);

/**
 * @brief Select the newest fully validated slot with modulo-2^32 ordering.
 * @param a Validation result for A.
 * @param b Validation result for B.
 * @retval Equal or half-range generations select A for playback only;
 *         do not infer erase permission from any playback choice.
 */
ScenarioSlotChoice_TypeDef ScenarioSlot_Select(ScenarioSlot_TypeDef a,
                                              ScenarioSlot_TypeDef b);

#endif
