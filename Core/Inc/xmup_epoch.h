/*
 * RET6 XMUP transport epoch, not an authentication secret.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_XMUP_EPOCH_H
#define XMAS_XMUP_EPOCH_H

#include <stdint.h>

/** @brief Start cycle timing once before enabling USART1, application task only. */
void XmupEpoch_Start(void);

/**
 * @brief Sample the first valid host request after discovery, task only.
 * @param nowMs Current 1 ms tick.
 * @retval Nonzero high-word epoch and zero low word, or zero to disable updates.
 */
uint64_t XmupEpoch_Seed(uint32_t nowMs);

#endif
