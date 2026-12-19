/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_XMUP_CONTROL_H
#define XMAS_XMUP_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#if defined(NOR_UPDATE_PROFILE) || defined(NOR_LIBRARY_PROFILE)
/**
 * @brief Own discovery, playback and XMUP in one cooperative application pass.
 * @param nowMs Current millisecond tick, wrap permitted.
 * @param serialReady Result of the single startup XmupControl_Init call.
 * @retval true Run another pass without sleeping.
 */
bool XmupControl_ServiceBoard(uint32_t nowMs, bool serialReady);
#endif

/** @brief Initialize XMUP once, after playback, in the application task. */
bool XmupControl_Init(void);

/**
 * @brief Service at most one command and one bounded RX batch in task context.
 * @param nowMs (uint32_t) Millisecond timestamp, modulo 2^32.
 * @retval true More buffered work may be available; run another cooperative pass.
 * @retval false Wait for notification or the next tick.
 */
bool XmupControl_Process(uint32_t nowMs);

#endif
