/*
 * Xmas Illumination firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "main.h"
#include "board_config.h"
#include "heartbeat.h"
#include "system_clock.h"
#include "watchdog.h"
#include "ws2812.h"

volatile uint32_t systemTickMs;
static Heartbeat_TypeDef heartbeat;

int main(void)
{
    Board_Init();
    Heartbeat_Init(&heartbeat, System_GetTick());
    Watchdog_Init();

    for (;;) {
        bool heartbeatOn = Heartbeat_Process(&heartbeat, System_GetTick());
        uint32_t bit = 1UL << BOARD_HEARTBEAT_PIN;

        if (heartbeatOn != BOARD_HEARTBEAT_ACTIVE_LOW) {
            BOARD_HEARTBEAT_GPIO->BSRR = bit;
        } else {
            BOARD_HEARTBEAT_GPIO->BRR = bit;
        }

        WS2812_Process(System_GetTick());
        Watchdog_Refresh();
        __WFI();
    }
}

void Board_Init(void)
{
    (void)SystemClock_Init();

    RCC->APB2ENR |= BOARD_HEARTBEAT_GPIO_PORT_CLOCK;
    BOARD_HEARTBEAT_GPIO->CRH &= ~(0xFUL << ((BOARD_HEARTBEAT_PIN - 8U) * 4U));
    BOARD_HEARTBEAT_GPIO->CRH |= 0x2UL << ((BOARD_HEARTBEAT_PIN - 8U) * 4U);
    BOARD_HEARTBEAT_GPIO->BRR = 1UL << BOARD_HEARTBEAT_PIN;
    System_TickInit();
    (void)WS2812_Init();
}

void System_TickInit(void)
{
    (void)SysTick_Config(SystemCoreClock / 1000U);
}

uint32_t System_GetTick(void)
{
    return systemTickMs;
}
