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

#endif
