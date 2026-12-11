/*
 * STM32F1 independent watchdog driver.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "watchdog.h"
#include "board_config.h"
#include "stm32f1xx.h"

#define WATCHDOG_KEY_ENABLE_WRITE_ACCESS 0x5555U
#define WATCHDOG_KEY_RELOAD              0xAAAAU
#define WATCHDOG_KEY_START               0xCCCCU

_Static_assert(BOARD_WATCHDOG_PRESCALER <= IWDG_PR_PR,
               "IWDG prescaler must fit the PR register");
_Static_assert(BOARD_WATCHDOG_RELOAD <= IWDG_RLR_RL,
               "IWDG reload must fit the RLR register");

void Watchdog_Init(void)
{
    uint32_t remaining = BOARD_WATCHDOG_UPDATE_TIMEOUT_ITERATIONS;

    IWDG->KR = WATCHDOG_KEY_START;
    IWDG->KR = WATCHDOG_KEY_ENABLE_WRITE_ACCESS;
    IWDG->PR = BOARD_WATCHDOG_PRESCALER;
    IWDG->RLR = BOARD_WATCHDOG_RELOAD;

    while ((IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0U
           && remaining != 0U) {
        --remaining;
    }

    IWDG->KR = WATCHDOG_KEY_RELOAD;
}

void Watchdog_Refresh(void)
{
    IWDG->KR = WATCHDOG_KEY_RELOAD;
}
