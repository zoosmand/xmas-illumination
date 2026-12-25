/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_STRIP_CONTROL_H
#define XMAS_STRIP_CONTROL_H

#include "show_library.h"

/** @brief Native full-strip shows, outside the 1..8 NOR library. */
#define STRIP_CONTROL_MIST_SHOW 9U
#define STRIP_CONTROL_RAINBOW_SHOW 10U

/** @brief Bind the cooperative selection service once the library is attached.
 * @param select Queue one show and entry at the supplied millisecond tick.
 * @param upload Copy a borrowed, validated image and queue entry zero.
 */
void StripControl_Init(bool (*select)(uint8_t show, uint8_t entry, uint32_t nowMs),
                       bool (*upload)(const ScenarioImage_TypeDef *, uint32_t));

/** @brief Queue a validated image with default output settings, application task only.
 * @param image Borrowed until return.
 * @param nowMs Current millisecond tick.
 * @retval true if queued without waiting for playback.
 */
bool StripControl_Upload(const ScenarioImage_TypeDef *image, uint32_t nowMs);

/** @brief Request playback from the application task, without waiting for storage.
 * @param show Library 1..8, boot 0, or in NATIVE_SHOW builds 9 (Smooth Mist)
 *        or 10 (Slow Rainbow). A native show restarts boot entry zero, then
 *        overlays the whole strip. While one plays, the same show changes
 *        brightness only and the other swaps through a full black frame.
 * @param entry Scenario 0..15, zero for boot and native shows.
 * @param brightness Output multiplier 0..255.
 * @param pixels Visible prefix 1..20; ignored by the native show.
 * @param nowMs Current millisecond tick.
 * @retval true if queued.
 */
bool StripControl_Select(uint8_t show, uint8_t entry, uint8_t brightness,
                         uint8_t pixels, uint32_t nowMs);

/** @brief Observe SWITCHING before the player runs and every result afterward.
 * @param state Library state in the application task, before any new command.
 */
void StripControl_Process(ShowLibraryState_TypeDef state);

/** @brief Check whether an HTTP selection is awaiting completion. */
bool StripControl_IsPending(void);

/** @brief Prepare a playback frame only when the previous DMA read has ended.
 * @param frame Non-null immutable VM output.
 * @retval Borrowed frame valid until the next call.
 */
const RgbFramebuffer_TypeDef *StripControl_Render(const RgbFramebuffer_TypeDef *frame);

#endif
