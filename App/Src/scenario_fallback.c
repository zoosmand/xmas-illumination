/*
 * Flash-resident fallback scenario.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_fallback.h"
#include "scenario_image.h"

static const uint8_t scenarioFallback_Bytecode[] = {
    SCENARIO_OPCODE_LOOP, 0U,
    SCENARIO_OPCODE_FILL, 32U, 0U, 0U,
    SCENARIO_OPCODE_SHOW,
    SCENARIO_OPCODE_WAIT, 0xF4U, 0x01U,
    SCENARIO_OPCODE_CLEAR,
    SCENARIO_OPCODE_SHOW,
    SCENARIO_OPCODE_WAIT, 0xF4U, 0x01U,
    SCENARIO_OPCODE_END_LOOP,
    SCENARIO_OPCODE_END
};

const uint8_t *ScenarioFallback_GetBytecode(void)
{
    return scenarioFallback_Bytecode;
}

uint16_t ScenarioFallback_GetLength(void)
{
    return (uint16_t)sizeof(scenarioFallback_Bytecode);
}
