/*
 * WS2812 adapter for the portable scenario VM.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_WS2812_H
#define XMAS_SCENARIO_WS2812_H

#include "scenario_vm.h"

/** Return the static VM transport backed by the production WS2812 driver. */
const ScenarioFrameTransport_TypeDef *ScenarioWs2812_GetTransport(void);

/** @brief Initialize the strip and request the built-in scenario once at task startup. */
void ScenarioWs2812_InitPlayback(void);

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
