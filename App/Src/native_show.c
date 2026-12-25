/*
 * Native full-strip shows overlaid on the boot scenario: Smooth Mist and Slow Rainbow.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "native_show.h"
#include <stddef.h>

static ScenarioFrameTransport_TypeDef io;
static const RgbColor_TypeDef *profile;
static uint16_t steps;
static uint16_t stepDurationMs;
static uint8_t gain;
/* Effect to start after the pending black frame, if any. */
static bool restart;
static NativeShowEffect_TypeDef next;
static bool ready;
static RgbFramebuffer_TypeDef frame;
/* Only one effect renders at a time, so they share the dither state. */
static union
{
    MistSmooth_TypeDef mist;
    RainbowSmooth_TypeDef rainbow;
} renderer;
static NativeShowStatus_TypeDef status;

bool NativeShow_Init(const ScenarioFrameTransport_TypeDef *transport, uint16_t pixelCount,
                     const RgbColor_TypeDef *levels, uint16_t stepCount, uint16_t stepMs)
{
    ready = false;
    status = (NativeShowStatus_TypeDef){0};
    if (transport == NULL || transport->startFrame == NULL || transport->isBusy == NULL
        || pixelCount == 0U || pixelCount > FRAMEBUFFER_MAX_PIXELS
        || !MistSmooth_Init(&renderer.mist, levels, stepCount, stepMs, 0U)) {
        return false;
    }
    io = *transport;
    profile = levels;
    steps = stepCount;
    stepDurationMs = stepMs;
    gain = 255U;
    restart = false;
    next = NATIVE_SHOW_MIST;
    RgbFramebuffer_Init(&frame, pixelCount);
    status.state = NATIVE_SHOW_STOPPING;
    ready = true;
    return true;
}

/** @brief Apply gain to whichever renderer is live. */
static void nativeShow_SetGain(void)
{
    if (status.effect == NATIVE_SHOW_RAINBOW) {
        RainbowSmooth_SetGain(&renderer.rainbow, gain);
    } else {
        MistSmooth_SetGain(&renderer.mist, gain);
    }
}

bool NativeShow_Start(NativeShowEffect_TypeDef effect, uint8_t brightness)
{
    if (!ready || (effect != NATIVE_SHOW_MIST && effect != NATIVE_SHOW_RAINBOW)) return false;
    gain = brightness;
    switch (status.state) {
    case NATIVE_SHOW_OFF:
        status.effect = effect;
        status.state = NATIVE_SHOW_STARTING;
        break;
    case NATIVE_SHOW_STARTING:
        /* Nothing rendered yet: initialize the requested effect directly. */
        status.effect = effect;
        break;
    case NATIVE_SHOW_RUNNING:
        if (effect == status.effect) {
            nativeShow_SetGain();
        } else {
            next = effect;
            restart = true;
            status.state = NATIVE_SHOW_STOPPING;
        }
        break;
    case NATIVE_SHOW_STOPPING:
    case NATIVE_SHOW_BLACK:
    default:
        next = effect;
        restart = true;
        break;
    }
    return true;
}

void NativeShow_Stop(void)
{
    restart = false;
    if (status.state == NATIVE_SHOW_STARTING) {
        /* Nothing was transmitted since the last black frame or VM handoff. */
        status.state = NATIVE_SHOW_OFF;
    } else if (status.state == NATIVE_SHOW_RUNNING) {
        status.state = NATIVE_SHOW_STOPPING;
    }
}

bool NativeShow_OwnsOutput(void)
{
    return ready && status.state != NATIVE_SHOW_OFF;
}

bool NativeShow_IsPlaying(void)
{
    return ready && !restart
        && (status.state == NATIVE_SHOW_STARTING || status.state == NATIVE_SHOW_RUNNING);
}

bool NativeShow_IsPlayingEffect(NativeShowEffect_TypeDef effect)
{
    return NativeShow_IsPlaying() && status.effect == effect;
}

const NativeShowStatus_TypeDef *NativeShow_GetStatus(void)
{
    return &status;
}

/** @brief Hand the retained framebuffer to the transport once. */
static bool nativeShow_Submit(void)
{
    ScenarioFrameResult_TypeDef result = io.startFrame(io.context, &frame);

    if (result == SCENARIO_FRAME_RESULT_OK) {
        ++status.frames;
        return true;
    }
    if (result == SCENARIO_FRAME_RESULT_BUSY
        || result == SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY) {
        ++status.retries;
    } else {
        /* Output is unavailable; let the scenario player report it. */
        status.state = NATIVE_SHOW_OFF;
        restart = false;
    }
    return false;
}

void NativeShow_Process(uint32_t nowMs, bool paused)
{
    /* Never touch the framebuffer while the DMA interrupt may encode it. */
    if (!ready || paused || status.state == NATIVE_SHOW_OFF || io.isBusy(io.context)) return;

    switch (status.state) {
    case NATIVE_SHOW_STARTING:
        /* The framebuffer is black here, so every channel fades in. */
        if (status.effect == NATIVE_SHOW_RAINBOW) {
            (void)RainbowSmooth_Init(&renderer.rainbow, NATIVE_SHOW_RAINBOW_PERIOD_PIXELS,
                                     NATIVE_SHOW_RAINBOW_CYCLE_MS, NATIVE_SHOW_RAINBOW_PEAK, nowMs);
        } else {
            (void)MistSmooth_Init(&renderer.mist, profile, steps, stepDurationMs, nowMs);
        }
        nativeShow_SetGain();
        status.state = NATIVE_SHOW_RUNNING;
        /* fall through */
    case NATIVE_SHOW_RUNNING:
        if (status.effect == NATIVE_SHOW_RAINBOW) {
            RainbowSmooth_Render(&renderer.rainbow, &frame, nowMs);
        } else {
            MistSmooth_Render(&renderer.mist, &frame, nowMs);
        }
        (void)nativeShow_Submit();
        break;
    case NATIVE_SHOW_STOPPING:
        RgbFramebuffer_Clear(&frame);
        if (nativeShow_Submit() && status.state == NATIVE_SHOW_STOPPING) {
            status.state = NATIVE_SHOW_BLACK;
        }
        break;
    case NATIVE_SHOW_BLACK:
        /* The idle transport has completed the black frame and its reset. */
        if (restart) {
            status.effect = next;
            status.state = NATIVE_SHOW_STARTING;
        } else {
            status.state = NATIVE_SHOW_OFF;
        }
        restart = false;
        break;
    case NATIVE_SHOW_OFF:
    default:
        break;
    }
}
