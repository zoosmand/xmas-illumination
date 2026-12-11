/*
 * WS2812 adapter for the portable scenario VM.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_ws2812.h"
#include "ws2812.h"

static ScenarioFrameResult_TypeDef scenarioWs2812_StartFrame(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    (void)context;

    switch (WS2812_StartFrame(framebuffer)) {
    case WS2812_RESULT_OK:
        return SCENARIO_FRAME_RESULT_OK;
    case WS2812_RESULT_BUSY:
        return SCENARIO_FRAME_RESULT_BUSY;
    case WS2812_RESULT_TRANSFER_ERROR:
        return SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY;
    case WS2812_RESULT_CLOCK_ERROR:
        return SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    case WS2812_RESULT_NOT_INITIALIZED:
        return SCENARIO_FRAME_RESULT_NOT_INITIALIZED;
    case WS2812_RESULT_INVALID_ARGUMENT:
    default:
        return SCENARIO_FRAME_RESULT_INVALID_ARGUMENT;
    }
}

static bool scenarioWs2812_IsBusy(void *context)
{
    (void)context;
    return WS2812_IsBusy();
}

const ScenarioFrameTransport_TypeDef *ScenarioWs2812_GetTransport(void)
{
    static const ScenarioFrameTransport_TypeDef transport = {
        .context = 0U,
        .startFrame = scenarioWs2812_StartFrame,
        .isBusy = scenarioWs2812_IsBusy
    };

    return &transport;
}
