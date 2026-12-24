/*
 * Xmas Illumination DHCPv4.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_W5500_DHCP_H
#define XMAS_W5500_DHCP_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Advance one SPI frame; false while pending or after bus abort.
 * @param address (uint16_t) W5500 offset.
 * @param control (uint8_t) Block and direction in VDM control byte.
 * @param bytes (uint8_t*) Stable task-owned data through completion or reset.
 * @param size (uint16_t) Nonzero transfer length, bytes.
 * @retval (bool) True only after CS release.
 */
typedef bool (*W5500Exchange_TypeDef)(uint16_t address, uint8_t control,
                                     uint8_t *bytes, uint16_t size);

/**
 * @brief Start socket 0 on confirmed link up. Task-only, no waiting.
 * @param uid (const uint32_t*) Three readable STM32 UID words, not retained.
 * @param nowMs (uint32_t) Millisecond tick.
 */
void W5500Dhcp_Start(const uint32_t *uid, uint32_t nowMs);

/** @brief Invalidate the task-owned lease on hardware reset. Does not wait. */
void W5500Dhcp_Stop(void);

/**
 * @brief Inspect the task-owned lease without I/O.
 * @retval (bool) IPv4 configuration and DHCP socket verified.
 */
bool W5500Dhcp_IsReady(void);

/** @brief Borrow four IPv4 bytes until the next DHCP step, or NULL if not ready. Task only. */
const uint8_t *W5500Dhcp_GetAddress(void);

/** @brief Borrow four resolver bytes until next DHCP step. Task only, when ready. */
const uint8_t *W5500Dhcp_GetDns(void);

/**
 * @brief Check elapsed time even during SPI activity. Task only, no waiting.
 * @param nowMs (uint32_t) Millisecond tick, may wrap.
 * @retval (bool) True if hardware must reset to discard stale configuration.
 */
bool W5500Dhcp_ResetRequired(uint32_t nowMs);

/**
 * @brief Advance socket 0 by at most one exchange step in the application task.
 * @param nowMs (uint32_t) Millisecond tick.
 * @param exchange (W5500Exchange_TypeDef) Non-null nonblocking transport.
 */
void W5500Dhcp_Process(uint32_t nowMs, W5500Exchange_TypeDef exchange);

#endif
