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
#ifdef NATIVE_SHOW
#include "board_config.h"
#include "native_show.h"
#include "mist_profile.h"
#endif

/* The RET6 v1 and v2 image profiles address exactly 20 pixels. */
#define SCENARIO_WS2812_IMAGE_PIXELS 20U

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
#ifdef NATIVE_SHOW
    /* While a native show is visible the 20-pixel scenario underneath keeps
     * running unseen, so restarts and black holds still complete. A stopping show
     * withholds the strip until its full black frame has been sent. */
    if (NativeShow_IsPlaying()) return SCENARIO_FRAME_RESULT_OK;
    if (NativeShow_OwnsOutput()) return SCENARIO_FRAME_RESULT_BUSY;
#endif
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
#ifdef NATIVE_SHOW
    if (NativeShow_IsPlaying()) return false;
    if (NativeShow_OwnsOutput()) return true;
#endif
    return WS2812_IsBusy();
}

#ifdef NATIVE_SHOW
/** @brief Map the driver result for the full-strip overlay, bypassing scenario gating. */
static ScenarioFrameResult_TypeDef scenarioWs2812_StartStrip(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    (void)context;
    switch (WS2812_StartFrame(framebuffer)) {
    case WS2812_RESULT_OK: return SCENARIO_FRAME_RESULT_OK;
    case WS2812_RESULT_BUSY: return SCENARIO_FRAME_RESULT_BUSY;
    case WS2812_RESULT_TRANSFER_ERROR: return SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY;
    case WS2812_RESULT_CLOCK_ERROR: return SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    case WS2812_RESULT_NOT_INITIALIZED: return SCENARIO_FRAME_RESULT_NOT_INITIALIZED;
    default: return SCENARIO_FRAME_RESULT_INVALID_ARGUMENT;
    }
}

static bool scenarioWs2812_IsStripBusy(void *context)
{
    (void)context;
    return WS2812_IsBusy();
}
#endif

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
    /* Images address 20 pixels; a longer chain stays black beyond them. */
    uint16_t count = WS2812_GetPixelCount();
    if (count > SCENARIO_WS2812_IMAGE_PIXELS) count = SCENARIO_WS2812_IMAGE_PIXELS;

    (void)WS2812_Init();
#if FRAMEBUFFER_MAX_PIXELS > SCENARIO_WS2812_IMAGE_PIXELS && !defined(NATIVE_SHOW)
    /* Scenarios never address pixels beyond 20, but a reset leaves them
     * latched. Clear the whole chain once; the player's first black frame
     * waits for this transfer to finish. */
    static RgbFramebuffer_TypeDef chain;
    RgbFramebuffer_Init(&chain, WS2812_GetPixelCount());
    (void)WS2812_StartFrame(&chain);
#endif
#ifdef NATIVE_SHOW
    static const ScenarioFrameTransport_TypeDef strip = {
        .context = 0U, .startFrame = scenarioWs2812_StartStrip,
        .isBusy = scenarioWs2812_IsStripBusy
    };
    /* Starts by blanking the whole chain, before the player's 20-pixel black. */
    (void)NativeShow_Init(&strip, BOARD_WS2812_PIXEL_COUNT, mistProfile,
                        sizeof(mistProfile) / sizeof(mistProfile[0]), MIST_PROFILE_STEP_MS);
#endif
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
