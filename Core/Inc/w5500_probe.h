/*
 * W5500 SPI2 link probe.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_W5500_PROBE_H
#define XMAS_W5500_PROBE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize SPI2 pins and assert reset without waiting. Application task only.
 * @param nowMs (uint32_t) Current millisecond tick.
 */
void W5500Probe_Init(uint32_t nowMs);

/**
 * @brief Advance one task-owned SPI step. Never waits. DHCP permits eight
 *        additional steps per tick; the standalone probe permits none.
 * @param nowMs (uint32_t) Current millisecond tick, may wrap.
 * @retval (bool) Request another application pass while a socket frame is active.
 */
bool W5500Probe_Process(uint32_t nowMs);

/** @brief Read cached PHYCFGR bits 2:0 (duplex, speed, link), zero if invalid. Task only. */
uint8_t W5500Probe_GetLink(void);

#endif
