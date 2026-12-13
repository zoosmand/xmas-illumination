/*
 * Xmas Illumination firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_ILLUMINATION_MAIN_H
#define XMAS_ILLUMINATION_MAIN_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32f1xx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the minimal MCU platform used by the application.
 */
void Board_Init(void);

/**
 * @brief Read the kernel tick snapshot without a kernel call, even in DMA IRQ.
 * @return Milliseconds since scheduler start modulo 2^32, zero before startup.
 */
uint32_t System_GetTick(void);

#ifdef __cplusplus
}
#endif

#endif
