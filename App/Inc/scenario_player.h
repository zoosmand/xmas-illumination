/*
 * Cooperative scenario selection and black-frame transitions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_PLAYER_H
#define XMAS_SCENARIO_PLAYER_H

#include <stdbool.h>
#include <stdint.h>
#include "scenario_image.h"
#include "scenario_vm.h"

#define SCENARIO_PLAYER_BLACK_HOLD_MS 100U

/** @brief Cooperative scenario-selection state. */
typedef enum
{
    SCENARIO_PLAYER_STATE_UNINITIALIZED = 0,
    SCENARIO_PLAYER_STATE_WAITING_TRANSPORT,
    SCENARIO_PLAYER_STATE_STARTING_BLACK,
    SCENARIO_PLAYER_STATE_WAITING_BLACK,
    SCENARIO_PLAYER_STATE_HOLDING_BLACK,
    SCENARIO_PLAYER_STATE_STARTING_SCENARIO,
    SCENARIO_PLAYER_STATE_RUNNING,
    SCENARIO_PLAYER_STATE_STOPPED,
    SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE,
    SCENARIO_PLAYER_STATE_ERROR
} ScenarioPlayerState_TypeDef;

/**
  * @brief Fixed-allocation player and transition context.
  *
  * The image view, VM, fallback bytes, and transport callbacks remain valid for
  * the player lifetime. blackFramebuffer is independently retained while the
  * transport is busy, so it never aliases the VM transmit framebuffer.
  */
typedef struct
{
    ScenarioVm_TypeDef *vm;
    ScenarioFrameTransport_TypeDef transport;
    RgbFramebuffer_TypeDef blackFramebuffer;
    const ScenarioImage_TypeDef *image;
    const uint8_t *fallbackBytecode;
    uint16_t fallbackLength;
    uint32_t blackHoldStartMs;
    uint8_t scenarioIndex;
    bool usingFallback;
    bool fallbackPaused;
    bool startAfterBlack;
    ScenarioPlayerState_TypeDef state;
} ScenarioPlayer_TypeDef;

/**
  * @brief Initialize scenario selection without starting output.
  * @param player (ScenarioPlayer_TypeDef*) Caller-owned state.
  * @param vm (ScenarioVm_TypeDef*) Initialized VM retained by player.
  * @param transport (const ScenarioFrameTransport_TypeDef*) Callbacks copied.
  * @param pixelCount (uint16_t) Physical strip count, 1 through 32.
  * @param fallbackBytecode (const uint8_t*) Immutable v1 fallback bytes.
  * @param fallbackLength (uint16_t) Fallback length including final END.
  */
void ScenarioPlayer_Init(ScenarioPlayer_TypeDef *player,
                         ScenarioVm_TypeDef *vm,
                         const ScenarioFrameTransport_TypeDef *transport,
                         uint16_t pixelCount,
                         const uint8_t *fallbackBytecode,
                         uint16_t fallbackLength);

/**
  * @brief Select scenario zero from a validated immutable image.
  * @param player (ScenarioPlayer_TypeDef*) Initialized player.
  * @param image (const ScenarioImage_TypeDef*) View retained until replaced.
  */
void ScenarioPlayer_SetImage(ScenarioPlayer_TypeDef *player,
                             const ScenarioImage_TypeDef *image);

/**
  * @brief Select the flash fallback and request a black-frame transition.
  * @param player (ScenarioPlayer_TypeDef*) Initialized player.
  */
void ScenarioPlayer_UseFallback(ScenarioPlayer_TypeDef *player);

/**
 * @brief Restart the current source and index through black after an output fault.
 * @param player Initialized player; preserves stop intent.
 */
void ScenarioPlayer_Restart(ScenarioPlayer_TypeDef *player);

/**
 * @brief Stop execution through a completed 100 ms black transition.
 *
 * The selected image/fallback metadata is retained, but the VM remains stopped
 * after black until SetImage() or UseFallback() requests a new start.
 * @param player (ScenarioPlayer_TypeDef*) Initialized player.
 */
void ScenarioPlayer_StopAfterBlack(ScenarioPlayer_TypeDef *player);

/**
  * @brief Advance one bounded transition or VM service step.
  *
  * For EEPROM images, a press selects the next scenario. For the fallback, a
  * press toggles between blinking and fully off. Every start is preceded by a
  * completed black frame and 100 ms black hold.
  *
  * @param player (ScenarioPlayer_TypeDef*) Initialized player; task context.
  * @param pressEvent (bool) One-shot debounced press event.
  * @param nowMs (uint32_t) Current monotonic millisecond tick.
  * @retval (ScenarioPlayerState_TypeDef) State after bounded processing.
  */
ScenarioPlayerState_TypeDef ScenarioPlayer_Process(
    ScenarioPlayer_TypeDef *player, bool pressEvent, uint32_t nowMs);

#endif
