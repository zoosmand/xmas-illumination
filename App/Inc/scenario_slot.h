/*
 * Portable read-only scenario NOR slot validation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_SLOT_H
#define XMAS_SCENARIO_SLOT_H

#include "scenario_image.h"
#include <stdbool.h>
#include <stdint.h>

#define SCENARIO_SLOT_A_BASE        0x7FE000UL
#define SCENARIO_SLOT_B_BASE        0x7FF000UL
#define SCENARIO_SLOT_SECTOR_SIZE   4096U
#define SCENARIO_SLOT_HEADER_SIZE   24U
#define SCENARIO_SLOT_IMAGE_OFFSET  0x100U
#define SCENARIO_SLOT_COMMIT_OFFSET 0x300U
#define SCENARIO_SLOT_COMMIT_SIZE   4U
#define SCENARIO_SLOT_COMMIT_MAGIC  "DONE"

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
 * @brief Check metadata for read ordering only. Never authorizes playback.
 * @param header 24 bytes from offset zero.
 * @param commit Four bytes from offset 0x300.
 * @param generation Output serial number on success.
 * @retval false For any NULL argument, uncommitted record or invalid header.
 */
bool ScenarioSlot_ReadGeneration(const uint8_t *header, const uint8_t *commit,
                                 uint32_t *generation);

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
 * @brief Validate one candidate and publish its view only on success.
 * @param view Output view, cleared on failure. Retains the immutable image.
 * @param header 24 bytes at offset zero.
 * @param image 512 bytes at offset 0x100.
 * @param commit Four bytes at offset 0x300.
 * @param pixelCount Required physical pixel count.
 * @retval Invalid for missing samples or any failed check.
 */
ScenarioSlot_TypeDef ScenarioSlot_Open(ScenarioImage_TypeDef *view,
                                      const uint8_t *header, const uint8_t *image,
                                      const uint8_t *commit, uint8_t pixelCount);

/**
 * @brief Compare two serials for read ordering, independent of image validity.
 * @param a Generation in A.
 * @param b Generation in B.
 * @retval Preferred slot, including deterministic A on ambiguity.
 */
ScenarioSlotChoice_TypeDef ScenarioSlot_Order(uint32_t a, uint32_t b);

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
