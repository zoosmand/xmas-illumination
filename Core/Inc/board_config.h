/*
 * Provisional board configuration for Xmas Illumination.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_BOARD_CONFIG_H
#define XMAS_BOARD_CONFIG_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32f1xx.h"

/* Board assignments; comments identify any remaining provisional details. */
#define BOARD_HEARTBEAT_GPIO                 GPIOC
#define BOARD_HEARTBEAT_GPIO_PORT_CLOCK      RCC_APB2ENR_IOPCEN
#define BOARD_HEARTBEAT_PIN                  13U
#define BOARD_HEARTBEAT_ACTIVE_LOW           true

/* Confirmed onboard EEPROM bus. External pull-ups to 3.3 V are required. */
#define BOARD_I2C1_SCL_GPIO                 GPIOB
#define BOARD_I2C1_SCL_PIN                  6U
#define BOARD_I2C1_SDA_GPIO                 GPIOB
#define BOARD_I2C1_SDA_PIN                  7U

/* Confirmed direct connection from PA8/TIM1_CH1 to the external strip DIN. */
#define BOARD_WS2812_GPIO                   GPIOA
#define BOARD_WS2812_PIN                    8U
#define BOARD_WS2812_PIXEL_COUNT            16U

/* Confirmed onboard S2 user button, switching PA0 directly to ground. */
#define BOARD_BUTTON_GPIO                   GPIOA
#define BOARD_BUTTON_GPIO_PORT_CLOCK        RCC_APB2ENR_IOPAEN
#define BOARD_BUTTON_PIN                    0U
#define BOARD_BUTTON_ACTIVE_LOW             true
#define BOARD_BUTTON_USE_INTERNAL_PULL_UP   true
#define BOARD_BUTTON_DEBOUNCE_MS            20U

/* Confirmed exposed USART1 upload transport pins; transport is not enabled. */
#define BOARD_UPLOAD_USART                  USART1
#define BOARD_UPLOAD_USART_CLOCK            RCC_APB2ENR_USART1EN
#define BOARD_UPLOAD_USART_GPIO             GPIOA
#define BOARD_UPLOAD_USART_GPIO_CLOCK       RCC_APB2ENR_IOPAEN
#define BOARD_UPLOAD_USART_TX_PIN            9U
#define BOARD_UPLOAD_USART_RX_PIN           10U
#define BOARD_UPLOAD_USART_BAUD             115200U

#define BOARD_SCENARIO_LOAD_MAX_ATTEMPTS    3U
#define BOARD_SCENARIO_STORAGE_RETRY_MS     5000U
#define BOARD_EEPROM_DEVICE_ADDRESS         0x50U
#define BOARD_EEPROM_WRITE_POLL_ATTEMPTS    100U

#define BOARD_HEARTBEAT_FLASH_MS            50U
#define BOARD_HEARTBEAT_PERIOD_MS           1400U
#define BOARD_HEARTBEAT_GAP_MS              100U

/* Confirmed 8 MHz HSE crystal; target SYSCLK is HSE multiplied by nine. */
#define BOARD_HSE_CLOCK_HZ                  8000000U
#define BOARD_SYSTEM_CLOCK_HZ               72000000U
#define BOARD_AHB_CLOCK_HZ                  72000000U
#define BOARD_APB1_CLOCK_HZ                 36000000U
#define BOARD_APB2_CLOCK_HZ                 72000000U
#define BOARD_APB1_TIMER_CLOCK_HZ           72000000U
#define BOARD_APB2_TIMER_CLOCK_HZ           72000000U
#define BOARD_CLOCK_STARTUP_TIMEOUT_ITERATIONS 1000000U

/* Approximately 2 seconds at the nominal, uncalibrated 40 kHz LSI clock. */
#define BOARD_WATCHDOG_PRESCALER             4U
#define BOARD_WATCHDOG_RELOAD                1249U
#define BOARD_WATCHDOG_UPDATE_TIMEOUT_ITERATIONS 100000U

#endif
