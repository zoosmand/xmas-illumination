/*
 * Native full-strip shows overlaid on the boot scenario: Smooth Mist and Slow Rainbow.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NATIVE_SHOW_H
#define XMAS_NATIVE_SHOW_H

#include <stdbool.h>
#include <stdint.h>
#include "mist_smooth.h"
#include "rainbow_smooth.h"
#include "scenario_vm.h"

/** @brief Slow Rainbow: one wheel across 256 pixels, 60 s per cycle, peak 24 levels. */
#define NATIVE_SHOW_RAINBOW_PERIOD_PIXELS   256U
#define NATIVE_SHOW_RAINBOW_CYCLE_MS        60000U
#define NATIVE_SHOW_RAINBOW_PEAK            24U

/** @brief Built-in effects; none is stored in NOR. */
typedef enum
{
    NATIVE_SHOW_MIST = 0,
    NATIVE_SHOW_RAINBOW
} NativeShowEffect_TypeDef;

/**
  * @brief Output ownership. Every state except OFF owns the physical strip.
  *
  * STARTING renders phase zero on the first pass. STOPPING waits for the
  * in-flight frame, then BLACK transmits one full-strip black frame and waits
  * for its completion before releasing the strip or starting another effect.
  */
typedef enum
{
    NATIVE_SHOW_OFF = 0,
    NATIVE_SHOW_STARTING,
    NATIVE_SHOW_RUNNING,
    NATIVE_SHOW_STOPPING,
    NATIVE_SHOW_BLACK
} NativeShowState_TypeDef;

/** @brief Debugger-visible counters; frames includes black frames. */
typedef struct
{
    NativeShowState_TypeDef state;
    uint32_t frames;
    uint32_t retries;
    NativeShowEffect_TypeDef effect;
} NativeShowStatus_TypeDef;

/**
  * @brief Bind the full-strip transport and blank the strip, application task only.
  *
  * Starts in STOPPING, so the first passes clear every pixel, including those
  * beyond a shorter scenario that a reset left latched.
  *
  * @param transport (const ScenarioFrameTransport_TypeDef*) Raw strip driver, copied.
  * @param pixelCount (uint16_t) Physical strip length, 1..FRAMEBUFFER_MAX_PIXELS.
  * @param profile (const RgbColor_TypeDef*) Mist levels, retained for restarts.
  * @param stepCount (uint16_t) Mist profile length, 2..MIST_SMOOTH_MAX_STEPS.
  * @param stepMs (uint16_t) Time for the mist to move one pixel.
  * @retval (bool) false and OFF on an invalid argument.
  */
bool NativeShow_Init(const ScenarioFrameTransport_TypeDef *transport, uint16_t pixelCount,
                     const RgbColor_TypeDef *profile, uint16_t stepCount, uint16_t stepMs);

/**
  * @brief Request an effect or change brightness; never blocks.
  *
  * A stopped show starts at phase zero from black. The playing effect only
  * changes gain. Another effect, or a start during a stop, follows one full
  * black frame.
  *
  * @param effect (NativeShowEffect_TypeDef) Effect to show.
  * @param brightness (uint8_t) Target scale in 255ths before dithering.
  * @retval (bool) false if not initialized or the effect is unknown.
  */
bool NativeShow_Start(NativeShowEffect_TypeDef effect, uint8_t brightness);

/** @brief Request release of the strip through a full black frame. */
void NativeShow_Stop(void);

/** @brief Check whether a show, including its stop, owns the strip. */
bool NativeShow_OwnsOutput(void);

/** @brief Check whether a start or a running show is visible, not stopping. */
bool NativeShow_IsPlaying(void);

/** @brief Check whether effect is the one starting or running. */
bool NativeShow_IsPlayingEffect(NativeShowEffect_TypeDef effect);

/** @brief Borrow debugger-visible counters. */
const NativeShowStatus_TypeDef *NativeShow_GetStatus(void);

/**
  * @brief Submit at most one frame when the transport is idle, application task only.
  * @param nowMs (uint32_t) Current monotonic millisecond tick; wraps safely.
  * @param paused (bool) Another owner, such as the strip test, holds the transport.
  */
void NativeShow_Process(uint32_t nowMs, bool paused);

#endif
