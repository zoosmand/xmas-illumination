/*
 * Cooperative scenario selection and black-frame transitions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_player.h"
#include <stddef.h>

static void scenarioPlayer_RequestTransition(ScenarioPlayer_TypeDef *player)
{
    ScenarioVm_Stop(player->vm);
    player->state = SCENARIO_PLAYER_STATE_WAITING_TRANSPORT;
}

void ScenarioPlayer_Init(ScenarioPlayer_TypeDef *player,
                         ScenarioVm_TypeDef *vm,
                         const ScenarioFrameTransport_TypeDef *transport,
                         uint16_t pixelCount,
                         const uint8_t *fallbackBytecode,
                         uint16_t fallbackLength)
{
    if (player == NULL) {
        return;
    }

    player->vm = vm;
    player->image = NULL;
    player->fallbackBytecode = fallbackBytecode;
    player->fallbackLength = fallbackLength;
    player->blackHoldStartMs = 0U;
    player->scenarioIndex = 0U;
    player->usingFallback = true;
    player->fallbackPaused = false;
    player->startAfterBlack = true;

    if (transport != NULL) {
        player->transport = *transport;
    } else {
        player->transport.context = NULL;
        player->transport.startFrame = NULL;
        player->transport.isBusy = NULL;
    }

    if (vm == NULL || transport == NULL || transport->startFrame == NULL
        || transport->isBusy == NULL || pixelCount == 0U
        || pixelCount > FRAMEBUFFER_MAX_PIXELS || fallbackBytecode == NULL
        || fallbackLength == 0U) {
        player->state = SCENARIO_PLAYER_STATE_UNINITIALIZED;
        return;
    }

    RgbFramebuffer_Init(&player->blackFramebuffer, pixelCount);
    player->state = SCENARIO_PLAYER_STATE_STOPPED;
}

void ScenarioPlayer_SetImage(ScenarioPlayer_TypeDef *player,
                             const ScenarioImage_TypeDef *image)
{
    if (player == NULL || player->state == SCENARIO_PLAYER_STATE_UNINITIALIZED
        || image == NULL || image->scenarioCount == 0U) {
        return;
    }

    player->image = image;
    player->scenarioIndex = 0U;
    player->usingFallback = false;
    player->fallbackPaused = false;
    player->startAfterBlack = true;
    scenarioPlayer_RequestTransition(player);
}

void ScenarioPlayer_UseFallback(ScenarioPlayer_TypeDef *player)
{
    if (player == NULL || player->state == SCENARIO_PLAYER_STATE_UNINITIALIZED) {
        return;
    }

    player->image = NULL;
    player->scenarioIndex = 0U;
    player->usingFallback = true;
    player->fallbackPaused = false;
    player->startAfterBlack = true;
    scenarioPlayer_RequestTransition(player);
}

void ScenarioPlayer_Restart(ScenarioPlayer_TypeDef *player)
{
    if (player != NULL && player->state != SCENARIO_PLAYER_STATE_UNINITIALIZED) {
        scenarioPlayer_RequestTransition(player);
    }
}

void ScenarioPlayer_StopAfterBlack(ScenarioPlayer_TypeDef *player)
{
    if (player == NULL || player->state == SCENARIO_PLAYER_STATE_UNINITIALIZED) {
        return;
    }

    player->startAfterBlack = false;
    scenarioPlayer_RequestTransition(player);
}

ScenarioPlayerState_TypeDef ScenarioPlayer_Process(
    ScenarioPlayer_TypeDef *player, bool pressEvent, uint32_t nowMs)
{
    if (player == NULL) {
        return SCENARIO_PLAYER_STATE_ERROR;
    }
    if (player->state == SCENARIO_PLAYER_STATE_UNINITIALIZED
        || player->state == SCENARIO_PLAYER_STATE_ERROR
        || player->state == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE) {
        return player->state;
    }

    if (pressEvent) {
        if (player->image != NULL) {
            player->scenarioIndex++;
            if (player->scenarioIndex >= player->image->scenarioCount) {
                player->scenarioIndex = 0U;
            }
            player->startAfterBlack = true;
        } else {
            player->fallbackPaused = !player->fallbackPaused;
            player->startAfterBlack = !player->fallbackPaused;
        }
        scenarioPlayer_RequestTransition(player);
    }

    switch (player->state) {
    case SCENARIO_PLAYER_STATE_WAITING_TRANSPORT:
        if (!player->transport.isBusy(player->transport.context)) {
            player->state = SCENARIO_PLAYER_STATE_STARTING_BLACK;
        }
        break;

    case SCENARIO_PLAYER_STATE_STARTING_BLACK:
        {
            ScenarioFrameResult_TypeDef result = player->transport.startFrame(
                player->transport.context, &player->blackFramebuffer);

            if (result == SCENARIO_FRAME_RESULT_OK) {
                player->state = SCENARIO_PLAYER_STATE_WAITING_BLACK;
            } else if (result == SCENARIO_FRAME_RESULT_CLOCK_ERROR) {
                player->state = SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE;
            } else if (result != SCENARIO_FRAME_RESULT_BUSY
                       && result != SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY) {
                player->state = SCENARIO_PLAYER_STATE_ERROR;
            }
        }
        break;

    case SCENARIO_PLAYER_STATE_WAITING_BLACK:
        if (!player->transport.isBusy(player->transport.context)) {
            player->blackHoldStartMs = nowMs;
            player->state = SCENARIO_PLAYER_STATE_HOLDING_BLACK;
        }
        break;

    case SCENARIO_PLAYER_STATE_HOLDING_BLACK:
        if ((uint32_t)(nowMs - player->blackHoldStartMs)
            >= SCENARIO_PLAYER_BLACK_HOLD_MS) {
            player->state = player->startAfterBlack
                            ? SCENARIO_PLAYER_STATE_STARTING_SCENARIO
                            : SCENARIO_PLAYER_STATE_STOPPED;
        }
        break;

    case SCENARIO_PLAYER_STATE_STARTING_SCENARIO:
        {
            const uint8_t *bytecode = player->fallbackBytecode;
            uint16_t bytecodeLength = player->fallbackLength;

            if (player->image != NULL
                && !ScenarioImage_GetScenario(player->image,
                                              player->scenarioIndex,
                                              &bytecode, &bytecodeLength)) {
                player->state = SCENARIO_PLAYER_STATE_ERROR;
                break;
            }

            if (ScenarioVm_Start(player->vm, bytecode, bytecodeLength)) {
                player->state = SCENARIO_PLAYER_STATE_RUNNING;
            } else if (player->vm->state == SCENARIO_VM_STATE_ERROR) {
                player->state = SCENARIO_PLAYER_STATE_ERROR;
            }
        }
        break;

    case SCENARIO_PLAYER_STATE_RUNNING:
        {
            ScenarioVmState_TypeDef vmState
                = ScenarioVm_Process(player->vm, nowMs);

            if (vmState == SCENARIO_VM_STATE_STOPPED) {
                player->state = SCENARIO_PLAYER_STATE_STOPPED;
            } else if (vmState == SCENARIO_VM_STATE_OUTPUT_UNAVAILABLE) {
                player->state = SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE;
            } else if (vmState == SCENARIO_VM_STATE_ERROR) {
                if (!player->usingFallback) {
                    ScenarioPlayer_UseFallback(player);
                } else {
                    player->state = SCENARIO_PLAYER_STATE_ERROR;
                }
            }
        }
        break;

    case SCENARIO_PLAYER_STATE_STOPPED:
    default:
        break;
    }

    return player->state;
}
