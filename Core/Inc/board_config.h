/*
 * STM32F103RET6 board configuration for Xmas Illumination.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_BOARD_CONFIG_H
#define XMAS_BOARD_CONFIG_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32f1xx.h"

/* CMSIS takes unshifted priorities. Smaller values preempt larger ones. */
#define BOARD_IRQ_GROUP                     3U
#define BOARD_IRQ_PRIORITY_DMA1_CH2         2U
#define BOARD_IRQ_SYSCALL_CEILING           5U
#define BOARD_IRQ_PRIORITY_USART1           6U
#define BOARD_IRQ_PRIORITY_LOWEST           15U

#if __NVIC_PRIO_BITS != 4U || BOARD_IRQ_GROUP != 3U
#error "RET6 requires four preemption bits and no subpriority bits"
#endif
#if BOARD_IRQ_PRIORITY_DMA1_CH2 >= BOARD_IRQ_SYSCALL_CEILING \
    || BOARD_IRQ_PRIORITY_USART1 < BOARD_IRQ_SYSCALL_CEILING \
    || BOARD_IRQ_PRIORITY_USART1 > BOARD_IRQ_PRIORITY_LOWEST
#error "Invalid DMA or USART priority relative to the syscall ceiling"
#endif

#define BOARD_HEARTBEAT_GPIO                GPIOB
#define BOARD_HEARTBEAT_PIN                 11U
#define BOARD_HEARTBEAT_ACTIVE_LOW          true
#define BOARD_NOR_CS_GPIO                   GPIOA
#define BOARD_NOR_CS_PIN                    4U

/* SSD1315, I2C1 default mapping: PB6 SCL, PB7 SDA. */
#define BOARD_SSD1315_ADDRESS               0x3CU

/* SPI2 PB13 SCK, PB14 MISO, PB15 MOSI. Active-low control signals. */
#define BOARD_W5500_CS_PIN                  12U /* PB12 */
#define BOARD_W5500_RESET_PIN               7U  /* PC7 */
#define BOARD_W5500_INTERRUPT_PIN           6U  /* PC6 */

/* Confirmed direct connection from PA8/TIM1_CH1 to the external strip DIN. */
#define BOARD_WS2812_GPIO                   GPIOA
#define BOARD_WS2812_PIN                    8U
#ifdef MIST_SRAM
#define BOARD_WS2812_PIXEL_COUNT            256U
#elif defined(BOARD_WS2812_PIXELS)
/* Physical chain length selected by the build (WS2812_PIXELS). */
#define BOARD_WS2812_PIXEL_COUNT            BOARD_WS2812_PIXELS
#else
#define BOARD_WS2812_PIXEL_COUNT            20U
#endif
/* Scenario images address exactly 20 pixels, independent of the chain length. */
#define BOARD_SCENARIO_PIXEL_COUNT          20U
#if BOARD_WS2812_PIXEL_COUNT < BOARD_SCENARIO_PIXEL_COUNT
#error "The chain must cover every scenario pixel"
#endif

/* Default USART1 control transport, 3.3 V logic. */
#define BOARD_UPLOAD_USART                  USART1
#define BOARD_UPLOAD_USART_CLOCK            RCC_APB2ENR_USART1EN
#define BOARD_UPLOAD_USART_GPIO             GPIOA
#define BOARD_UPLOAD_USART_GPIO_CLOCK       RCC_APB2ENR_IOPAEN
#define BOARD_UPLOAD_USART_TX_PIN            9U
#define BOARD_UPLOAD_USART_RX_PIN           10U
#define BOARD_UPLOAD_USART_BAUD             115200U

#define BOARD_SCENARIO_LOAD_MAX_ATTEMPTS    3U
#define BOARD_SCENARIO_STORAGE_RETRY_MS     5000U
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
