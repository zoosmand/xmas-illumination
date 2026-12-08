/*
 * Xmas Illumination firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include "main.h"
#include "board_config.h"
#include "button.h"
#include "button_gpio.h"
#include "eeprom.h"
#include "eeprom_i2c1.h"
#include "heartbeat.h"
#include "i2c1.h"
#include "scenario_loader.h"
#include "system_clock.h"
#include "watchdog.h"
#include "ws2812.h"

volatile uint32_t systemTickMs;
static Button_TypeDef button;
static Heartbeat_TypeDef heartbeat;
static ScenarioLoader_TypeDef scenarioLoader;
static Storage_InterfaceTypeDef scenarioStorage;
static uint8_t scenarioImageCache[SCENARIO_IMAGE_CAPACITY];

int main(void)
{
    uint32_t nowMs;

    Board_Init();
    nowMs = System_GetTick();
    Button_Init(&button, ButtonGpio_IsPressed(), nowMs,
                BOARD_BUTTON_DEBOUNCE_MS);
    Heartbeat_Init(&heartbeat, nowMs);
    Eeprom_Init(&scenarioStorage, EepromI2C1_GetTransport(), NULL);
    ScenarioLoader_Init(&scenarioLoader, &scenarioStorage, scenarioImageCache,
                        sizeof(scenarioImageCache), BOARD_WS2812_PIXEL_COUNT,
                        BOARD_SCENARIO_LOAD_MAX_ATTEMPTS);
    Watchdog_Init();

    for (;;) {
        bool heartbeatOn;
        uint32_t bit = 1UL << BOARD_HEARTBEAT_PIN;

        nowMs = System_GetTick();
        heartbeatOn = Heartbeat_Process(&heartbeat, nowMs);
        (void)Button_Process(&button, ButtonGpio_IsPressed(), nowMs);

        if (heartbeatOn != BOARD_HEARTBEAT_ACTIVE_LOW) {
            BOARD_HEARTBEAT_GPIO->BSRR = bit;
        } else {
            BOARD_HEARTBEAT_GPIO->BRR = bit;
        }

        WS2812_Process(nowMs);
        (void)ScenarioLoader_Process(&scenarioLoader);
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
    ButtonGpio_Init();
    I2C1_Init(NULL);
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
