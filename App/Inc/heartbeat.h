/*
 * Cooperative heartbeat service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_HEARTBEAT_H
#define XMAS_HEARTBEAT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    uint32_t cycleStartMs;
    bool initialized;
    bool outputOn;
} Heartbeat_TypeDef;

/**
 * @brief Initialize heartbeat state without changing hardware.
 * @param heartbeat (Heartbeat_TypeDef*) Service state storage.
 * @param nowMs (uint32_t) Current monotonic millisecond tick.
 */
void Heartbeat_Init(Heartbeat_TypeDef *heartbeat, uint32_t nowMs);

/**
 * @brief Advance the heartbeat state using the current millisecond tick.
 * @param heartbeat (Heartbeat_TypeDef*) Service state storage.
 * @param nowMs (uint32_t) Current monotonic millisecond tick.
 * @return true while the heartbeat LED should be active.
 */
bool Heartbeat_Process(Heartbeat_TypeDef *heartbeat, uint32_t nowMs);

#endif
