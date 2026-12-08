/*
 * Flash-resident fallback scenario.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_FALLBACK_H
#define XMAS_SCENARIO_FALLBACK_H

#include <stdint.h>

/** Return structurally valid instruction-set v1 fallback bytes. */
const uint8_t *ScenarioFallback_GetBytecode(void);

/** Return fallback byte length including the final END. */
uint16_t ScenarioFallback_GetLength(void);

#endif
