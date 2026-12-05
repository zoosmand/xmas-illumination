/*
 * Cooperative heartbeat service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "heartbeat.h"
#include "board_config.h"

static bool heartbeat_IsBefore(uint32_t elapsedMs, uint32_t limitMs)
{
    return elapsedMs < limitMs;
}

void Heartbeat_Init(Heartbeat_TypeDef *heartbeat, uint32_t nowMs)
{
    heartbeat->cycleStartMs = nowMs;
    heartbeat->initialized = true;
    heartbeat->outputOn = false;
}

bool Heartbeat_Process(Heartbeat_TypeDef *heartbeat, uint32_t nowMs)
{
    uint32_t elapsedMs;
    uint32_t secondFlashStartMs = BOARD_HEARTBEAT_FLASH_MS + BOARD_HEARTBEAT_GAP_MS;

    if (!heartbeat->initialized) {
        Heartbeat_Init(heartbeat, nowMs);
    }

    elapsedMs = nowMs - heartbeat->cycleStartMs;
    if (elapsedMs >= BOARD_HEARTBEAT_PERIOD_MS) {
        heartbeat->cycleStartMs = nowMs;
        elapsedMs = 0U;
    }

    heartbeat->outputOn = heartbeat_IsBefore(elapsedMs, BOARD_HEARTBEAT_FLASH_MS)
        || (elapsedMs >= secondFlashStartMs
            && heartbeat_IsBefore(elapsedMs,
                                  secondFlashStartMs + BOARD_HEARTBEAT_FLASH_MS));
    return heartbeat->outputOn;
}
