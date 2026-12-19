/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_CONTROL_H
#define XMAS_SHOW_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#define SHOW_CONTROL_CAP         0x20U
#define SHOW_CONTROL_LIST        0x30U
#define SHOW_CONTROL_SELECT      0x31U
#define SHOW_CONTROL_STATUS      0x32U
#define SHOW_CONTROL_REPORT      0xB2U
#define SHOW_CONTROL_STATUS_SIZE 43U

/** @brief True after successful boot probe, map validation and player attachment. */
bool ShowControl_IsReady(void);

/** @brief Serialize current status in task context; borrowed until next call. */
const uint8_t *ShowControl_GetReport(void);

#endif
