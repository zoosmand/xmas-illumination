/*
 * WS2812 adapter for the portable scenario VM.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_WS2812_H
#define XMAS_SCENARIO_WS2812_H

#include "scenario_vm.h"
#include "scenario_image.h"
#if defined(NOR_UPDATE_PROFILE) || defined(NOR_LIBRARY_PROFILE)
#include "scenario_player.h"

/** @brief Transfer exclusive player service to the selected profile after discovery, task only. */
ScenarioPlayer_TypeDef *ScenarioWs2812_GetPlayer(void);
#endif

/** Return the static VM transport backed by the production WS2812 driver. */
const ScenarioFrameTransport_TypeDef *ScenarioWs2812_GetTransport(void);

/** @brief Initialize the strip and stop through black while storage is scanned. */
void ScenarioWs2812_InitPlayback(void);

/**
 * @brief Start the selected source through black once discovery finishes.
 * @param image Validated immutable view retained for playback, NULL for fallback.
 */
void ScenarioWs2812_SelectSource(const ScenarioImage_TypeDef *image);

/**
 * @brief Service the strip and one bounded playback step in application task context.
 * @param nowMs (uint32_t) Current monotonic millisecond tick.
 */
void ScenarioWs2812_ProcessPlayback(uint32_t nowMs);

/**
 * @brief Deliver one button-equivalent event from the application task.
 * @param nowMs (uint32_t) Current monotonic millisecond tick.
 * @retval true A transition was requested, not necessarily completed.
 * @retval false Output unavailable, recovering or already transitioning.
 */
bool ScenarioWs2812_RequestNext(uint32_t nowMs);

#endif
