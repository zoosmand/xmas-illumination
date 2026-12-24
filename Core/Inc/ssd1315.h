/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SSD1315_H
#define XMAS_SSD1315_H

#include <stdint.h>

/**
 * @brief Schedule display startup in the application task. Does not wait.
 * @param nowMs (uint32_t) Current millisecond tick.
 */
void SSD1315_Init(uint32_t nowMs);

/**
 * @brief Advance display by one nonblocking step. Application task only.
 * @param nowMs (uint32_t) Current millisecond tick, may wrap.
 */
void SSD1315_Process(uint32_t nowMs);

#endif
