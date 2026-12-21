/*
 * Temporary strip diagnostics.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_STRIP_TEST_H
#define XMAS_STRIP_TEST_H

#include "framebuffer.h"

#define STRIP_TEST_PIXELS 20U

/** @brief Release test ownership without modifying DMA buffers or saved playback (task only). */
void StripTest_Reset(void);

/** @brief Report whether diagnostics own the scenario transport (application task only). */
bool StripTest_IsActive(void);

/**
 * @brief Start a three-second test from the application task when inactive.
 * @param name Borrowed non-null program name.
 * @param pixels Prefix length, 1..STRIP_TEST_PIXELS.
 * @param nowMs Current millisecond tick.
 * @retval true if accepted.
 */
bool StripTest_Start(const char *name, uint16_t pixels, uint32_t nowMs);

/** @brief Copy the last accepted scenario frame before the VM can edit it again. */
void StripTest_Remember(const RgbFramebuffer_TypeDef *frame);

/**
 * @brief Advance the deadline every application pass, even during DMA recovery.
 * @param nowMs Current millisecond tick.
 * @param outputIdle True only when the transport can accept a frame.
 *        Expiry releases ownership even if restoration is not possible.
 * @retval Static frame to transmit immediately, or NULL if unchanged.
 */
const RgbFramebuffer_TypeDef *StripTest_Process(uint32_t nowMs, bool outputIdle);

#endif
