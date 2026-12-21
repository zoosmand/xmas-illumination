/*
 * Xmas Illumination network time.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_W5500_NTP_H
#define XMAS_W5500_NTP_H

#include "w5500_dhcp.h"

/** @brief Abort any outstanding exchange on lease loss, retaining UTC. Task only. */
void W5500Ntp_Reset(void);

/** @brief At a frame boundary, return whether socket 2 needs service at this tick (ms). */
bool W5500Ntp_IsDue(uint32_t nowMs);

/** @brief Advance one nonblocking socket step using the application task SPI transport. */
void W5500Ntp_Process(uint32_t nowMs, W5500Exchange_TypeDef exchange);

#endif
