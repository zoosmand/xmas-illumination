/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_XMUP_CONTROL_H
#define XMAS_XMUP_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Initialize control-only XMUP once, after playback, in the application task. */
bool XmupControl_Init(void);

/**
 * @brief Service at most one command and one bounded RX batch in task context.
 * @param nowMs (uint32_t) Millisecond timestamp, modulo 2^32.
 * @retval true More buffered work may be available; run another cooperative pass.
 * @retval false Wait for notification or the next tick.
 */
bool XmupControl_Process(uint32_t nowMs);

#endif
