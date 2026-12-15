/*
 * Cooperative validation and VM handoff for a cached v2 show.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_IMAGE_H
#define XMAS_SHOW_IMAGE_H

#include "scenario_vm.h"
#include <stddef.h>

#define SHOW_IMAGE_CAPACITY       4096U
#define SHOW_IMAGE_CACHE_COUNT    2U
#define SHOW_IMAGE_TIMEOUT_MS     4000U
#define SHOW_IMAGE_BYTES_PER_PASS 32U

typedef enum {
    SHOW_IMAGE_INVALID = 0,
    SHOW_IMAGE_PENDING,
    SHOW_IMAGE_READY
} ShowImageResult_TypeDef;

/**
 * @brief Bind one of two fixed cache positions; single application owner only.
 * @param cache Index 0 or 1. Release the previous binding before reuse.
 * @param bytes Dedicated immutable storage until release. Never overlap caches.
 * @param size Exact file extent, not the packed length from the header.
 * @param nowMs Current monotonic millisecond tick, wrap permitted.
 * @retval Nonzero local ticket, or zero on invalid/busy input or exhaustion.
 *         The ticket is not a storage grant or an XMUP token.
 */
uint32_t ShowImage_Begin(uint8_t cache, const uint8_t *bytes, size_t size, uint32_t nowMs);

/**
 * @brief Advance one phase once per application pass. Never spin until ready.
 * @param ticket Current binding returned by ShowImage_Begin.
 * @param nowMs Current millisecond tick. Deadline covers validation, not playback.
 * @retval Pending, ready for VM start, or invalid (including expiry/stale ticket).
 */
ShowImageResult_TypeDef ShowImage_Process(uint32_t ticket, uint32_t nowMs);

/**
 * @brief Start or restart one validated entry without a synchronous bytecode walk.
 * @param ticket Ready cache binding. The owner must have established bank trust.
 * @param index Zero-based directory entry.
 * @param vm Stopped, initialized 20-pixel VM after the owner's black transition.
 *            Retain the VM until stopped and the binding released or switched.
 * @retval true on start; rejection leaves VM and framebuffers unchanged.
 */
bool ShowImage_StartVm(uint32_t ticket, uint8_t index, ScenarioVm_TypeDef *vm);

/**
 * @brief Cancel validation or retire a cache before changing its owner or bytes.
 * @param ticket Current binding, including a failed or expired validation.
 * @retval false for stale tickets or a VM that has not stopped using the cache.
 */
bool ShowImage_Release(uint32_t ticket);

#endif
