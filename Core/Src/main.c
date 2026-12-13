/*
 * STM32F103RET6 platform bring-up.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "main.h"
#include "board_config.h"
#include "scheduler.h"
#include "system_clock.h"
#include "watchdog.h"

/* Configure one general-purpose 2 MHz push-pull output after latch preload. */
static void board_EnableOutput(GPIO_TypeDef *port, uint32_t pin)
{
    volatile uint32_t *config = pin < 8U ? &port->CRL : &port->CRH;
    uint32_t shift = (pin % 8U) * 4U;

    *config = (*config & ~(0xFUL << shift)) | (0x2UL << shift);
}

void Board_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN;
    (void)RCC->APB2ENR;
    BOARD_NOR_CS_GPIO->BSRR = 1UL << BOARD_NOR_CS_PIN;
    BOARD_WS2812_GPIO->BRR = 1UL << BOARD_WS2812_PIN;
    BOARD_HEARTBEAT_GPIO->BSRR = 1UL << BOARD_HEARTBEAT_PIN;
    board_EnableOutput(BOARD_NOR_CS_GPIO, BOARD_NOR_CS_PIN);
    board_EnableOutput(BOARD_WS2812_GPIO, BOARD_WS2812_PIN);
    board_EnableOutput(BOARD_HEARTBEAT_GPIO, BOARD_HEARTBEAT_PIN);

    NVIC_SetPriorityGrouping(BOARD_IRQ_GROUP);
    bool pllActive = SystemClock_Init();

    /* Never start millisecond deadlines on an unconfirmed clock source. */
    if (pllActive ? !SystemClock_IsPllActive()
                  : ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI
                     || SystemCoreClock != 8000000U)) {
        NVIC_SystemReset();
    }
}

int main(void)
{
    Board_Init();
    /* Cover task creation and scheduler startup as well as normal operation. */
    Watchdog_Init();
    Scheduler_Start();
}
