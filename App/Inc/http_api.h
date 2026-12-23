/*
 * Xmas Illumination HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_HTTP_API_H
#define XMAS_HTTP_API_H

#include <stdbool.h>
#include <stdint.h>

#include "scenario_image.h"

#define HTTP_API_HEADER_LIMIT 768U
#define HTTP_API_LIMIT (HTTP_API_HEADER_LIMIT + SCENARIO_IMAGE_CAPACITY)

/**
 * @brief Replace one complete request with its response, without I/O.
 *        Application task only; an accepted POST schedules strip output or playback.
 * @param buffer (char*) Caller-owned HTTP_API_LIMIT + 1 bytes, non-null.
 * @param size (uint16_t) Accumulated bytes, at most HTTP_API_LIMIT.
 * @param nowMs (uint32_t) Millisecond uptime modulo 2^32.
 * @param outputReady (bool) WS2812 driver available.
 * @retval (uint16_t) Wire bytes, or zero for incomplete input (prefix preserved).
 */
uint16_t HttpApi_Process(char *buffer, uint16_t size, uint32_t nowMs, bool outputReady);

#endif
