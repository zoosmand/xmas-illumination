/*
 * Read-only dual-slot scenario loader.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_LOADER_H
#define XMAS_NOR_LOADER_H

#include "scenario_slot.h"
#include "w25q64.h"

/**
 * @brief Start one boot scan. Task only, never while a player retains the cache.
 * @param nowMs Current millisecond tick.
 * @param pixelCount Required physical pixel count.
 */
void NorLoader_Init(uint32_t nowMs, uint8_t pixelCount);

/**
 * @brief Advance one nonblocking SPI step. Terminal results are latched.
 * @param nowMs Current millisecond tick, wrap permitted.
 * @param transfer Dedicated read-only adapter, resettable after terminal errors.
 * @retval true Once a validated image or fallback is selected.
 */
bool NorLoader_Process(uint32_t nowMs, W25Q64Transfer_TypeDef transfer);

/**
 * @brief Get the read-only, statically retained boot image.
 * @retval NULL during discovery or on fallback; otherwise valid until reinit.
 */
const ScenarioImage_TypeDef *NorLoader_GetImage(void);

/**
 * @brief Inspect the playback selection, not permission to erase.
 * @retval Fallback until successful. Ambiguity requires two valid images.
 */
ScenarioSlotChoice_TypeDef NorLoader_GetChoice(void);

#endif
