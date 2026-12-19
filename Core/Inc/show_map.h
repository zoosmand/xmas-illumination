/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_MAP_H
#define XMAS_SHOW_MAP_H

#include "show_bank.h"

/** @brief Resolve one aligned, read-only library chunk. Never accepts a physical base.
 * @param show Logical ID 1 through 8.
 * @param side Expected A or B within the show.
 * @param offset Bank-relative byte offset, multiple of SHOW_BANK_CHUNK.
 * @param address Non-null output for the first byte; unchanged on failure.
 * @retval true The entire chunk is within the approved bank.
 */
bool ShowMap_GetReadAddress(uint8_t show, ShowBankSide_TypeDef side,
                            uint16_t offset, uint32_t *address);

#endif
