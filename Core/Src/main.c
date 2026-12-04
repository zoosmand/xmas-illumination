/*
 * Xmas Illumination firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "main.h"

volatile uint32_t systemTickMs;

int main(void)
{
    Board_Init();

    for (;;) {
        /* Application services will be added in later issue-specific work. */
        __WFI();
    }
}

void Board_Init(void)
{
    System_TickInit();
}

void System_TickInit(void)
{
    (void)SysTick_Config(SystemCoreClock / 1000U);
}

uint32_t System_GetTick(void)
{
    return systemTickMs;
}
