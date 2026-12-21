/*
 * Xmas Illumination read-only HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_W5500_HTTP_H
#define XMAS_W5500_HTTP_H

#include "w5500_dhcp.h"

/** @brief Forget socket 1 on reset or loss of IPv4 readiness. Task only. */
void W5500Http_Reset(void);

/**
 * @brief Advance socket 1 by one nonblocking SPI step. Application task only.
 * @param nowMs (uint32_t) Millisecond tick, may wrap.
 * @param exchange (W5500Exchange_TypeDef) Non-null, retained by caller.
 * @param pending (bool) Continue the current indivisible SPI frame.
 */
void W5500Http_Process(uint32_t nowMs, W5500Exchange_TypeDef exchange, bool pending);

#endif
