/*
 * WS2812 adapter for the portable scenario VM.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_ws2812.h"
#include <stddef.h>
#include "ws2812.h"
#include "scenario_fallback.h"
#include "scenario_player.h"
#ifdef W5500_HTTP
#include "strip_test.h"
#include "strip_control.h"
#endif

static RgbFramebuffer_TypeDef framebuffer;
static ScenarioVm_TypeDef vm;
static ScenarioPlayer_TypeDef player;
static uint32_t observedErrors;

static ScenarioFrameResult_TypeDef scenarioWs2812_StartFrame(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    (void)context;

#ifdef W5500_HTTP
    if (StripTest_IsActive()) return SCENARIO_FRAME_RESULT_BUSY;
    if (WS2812_GetStatus() == WS2812_STATUS_IDLE) {
        framebuffer = StripControl_Render(framebuffer);
    }
#endif
    switch (WS2812_StartFrame(framebuffer)) {
    case WS2812_RESULT_OK:
#ifdef W5500_HTTP
        StripTest_Remember(framebuffer);
#endif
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
#ifdef W5500_HTTP
    if (StripTest_IsActive()) return true;
#endif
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

void ScenarioWs2812_InitPlayback(void)
{
    const ScenarioFrameTransport_TypeDef *transport = ScenarioWs2812_GetTransport();
    uint16_t count = WS2812_GetPixelCount();

    (void)WS2812_Init();
    observedErrors = WS2812_GetTransferErrorCount();
    RgbFramebuffer_Init(&framebuffer, count);
    ScenarioVm_Init(&vm, &framebuffer, transport);
    ScenarioPlayer_Init(&player, &vm, transport, count,
                        ScenarioFallback_GetBytecode(), ScenarioFallback_GetLength());
    ScenarioPlayer_StopAfterBlack(&player);
}

#if defined(NOR_UPDATE_PROFILE) || defined(NOR_LIBRARY_PROFILE)
ScenarioPlayer_TypeDef *ScenarioWs2812_GetPlayer(void)
{
    return &player;
}
#endif

void ScenarioWs2812_SelectSource(const ScenarioImage_TypeDef *image)
{
    if (image != NULL) {
        ScenarioPlayer_SetImage(&player, image);
    } else {
        ScenarioPlayer_UseFallback(&player);
    }
}

void ScenarioWs2812_ProcessPlayback(uint32_t nowMs)
{
    WS2812_Process(nowMs);
    uint32_t errors = WS2812_GetTransferErrorCount();

    /* A failed black frame must not count as a completed transition. */
    if (errors != observedErrors) {
        observedErrors = errors;
        ScenarioPlayer_Restart(&player);
    }
    (void)ScenarioPlayer_Process(&player, false, nowMs);
}

bool ScenarioWs2812_RequestNext(uint32_t nowMs)
{
    if (observedErrors != WS2812_GetTransferErrorCount()
        || (player.state != SCENARIO_PLAYER_STATE_RUNNING
            && !(player.state == SCENARIO_PLAYER_STATE_STOPPED
                 && (player.fallbackPaused || player.image != NULL)))) {
        return false;
    }
    (void)ScenarioPlayer_Process(&player, true, nowMs);
    return true;
}
