/*
 * STM32F1 user-button GPIO input.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "button_gpio.h"
#include "board_config.h"
#include "stm32f1xx.h"

_Static_assert(BOARD_BUTTON_PIN < 8U, "Button GPIO must use GPIO CRL");
_Static_assert(BOARD_BUTTON_USE_INTERNAL_PULL_UP,
               "Confirmed button circuit requires the internal pull-up");

void ButtonGpio_Init(void)
{
    uint32_t shift = BOARD_BUTTON_PIN * 4U;
    uint32_t configuration;

    RCC->APB2ENR |= BOARD_BUTTON_GPIO_PORT_CLOCK;
    (void)RCC->APB2ENR;

    configuration = BOARD_BUTTON_GPIO->CRL;
    configuration &= ~(0xFUL << shift);
    configuration |= 0x8UL << shift;
    BOARD_BUTTON_GPIO->BSRR = 1UL << BOARD_BUTTON_PIN;
    BOARD_BUTTON_GPIO->CRL = configuration;
}

bool ButtonGpio_IsPressed(void)
{
    bool levelHigh = (BOARD_BUTTON_GPIO->IDR & (1UL << BOARD_BUTTON_PIN)) != 0U;

    return BOARD_BUTTON_ACTIVE_LOW ? !levelHigh : levelHigh;
}
