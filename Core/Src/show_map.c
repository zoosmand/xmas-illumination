/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_map.h"
#include "scenario_slot.h"

/* #165: read-only approval for exactly 32 sectors. Limit is exclusive. */
#define SHOW_MAP_BASE  0x780000UL
#define SHOW_MAP_LIMIT 0x7A0000UL

_Static_assert(SHOW_MAP_BASE % SCENARIO_SLOT_SECTOR_SIZE == 0U
               && SHOW_BANK_SIZE == 2U * SCENARIO_SLOT_SECTOR_SIZE
               && SHOW_BANK_SIZE % SHOW_BANK_CHUNK == 0U, "invalid bank geometry");
_Static_assert(SHOW_MAP_LIMIT - SHOW_MAP_BASE == 2U * SHOW_BANK_SHOW_COUNT * SHOW_BANK_SIZE,
               "library must exactly fill the approved extent");
_Static_assert(SHOW_MAP_LIMIT <= SCENARIO_SLOT_A_BASE - SCENARIO_SLOT_SECTOR_SIZE,
               "library overlaps scratch or boot slots");

bool ShowMap_GetReadAddress(uint8_t show, ShowBankSide_TypeDef side,
                            uint16_t offset, uint32_t *address)
{
    if (!address || !show || show > SHOW_BANK_SHOW_COUNT
        || (side != SHOW_BANK_A && side != SHOW_BANK_B)
        || offset >= SHOW_BANK_SIZE || offset % SHOW_BANK_CHUNK != 0U) {
        return false;
    }
    uint32_t bank = (show - 1U) * 2U + (side == SHOW_BANK_B ? 1U : 0U);
    *address = SHOW_MAP_BASE + bank * SHOW_BANK_SIZE + offset;
    return true;
}
