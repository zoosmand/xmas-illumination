/*
 * RET6 XMUP transport epoch, not an authentication secret.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "xmup_epoch.h"
#include "board_config.h"

static uint32_t initialCycles;

void XmupEpoch_Start(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    initialCycles = DWT->CYCCNT;
}

/** @brief MurmurHash3 fmix32, per docs/upload-command.md. */
static uint32_t xmupEpoch_Mix(uint32_t value)
{
    value ^= value >> 16U;
    value *= 0x85EBCA6BU;
    value ^= value >> 13U;
    value *= 0xC2B2AE35U;
    return value ^ (value >> 16U);
}

uint64_t XmupEpoch_Seed(uint32_t nowMs)
{
    uint32_t cycles = DWT->CYCCNT;
    if (cycles == initialCycles || (DWT->CTRL & (DWT_CTRL_NOCYCCNT_Msk
        | DWT_CTRL_CYCCNTENA_Msk)) != DWT_CTRL_CYCCNTENA_Msk) {
        return 0U;
    }
    const volatile uint32_t *uid = (const volatile uint32_t *)UID_BASE;
    uint32_t tag = xmupEpoch_Mix(cycles) + nowMs;
    for (unsigned int i = 0U; i < 3U; ++i) {
        tag = xmupEpoch_Mix(tag + uid[i]);
    }
    return (uint64_t)tag << 32U;
}
