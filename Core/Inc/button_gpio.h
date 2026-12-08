/*
 * STM32F1 user-button GPIO input.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_BUTTON_GPIO_H
#define XMAS_BUTTON_GPIO_H

#include <stdbool.h>

/**
  * @brief Configure the confirmed user-button GPIO and internal pull-up.
  */
void ButtonGpio_Init(void);

/**
  * @brief Read and normalize the current physical button level.
  * @retval (bool) true while the active-low user button is pressed.
  */
bool ButtonGpio_IsPressed(void);

#endif
