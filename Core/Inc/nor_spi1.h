/*
 * W25Q64 read-only SPI1 transport for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NOR_SPI1_H
#define NOR_SPI1_H

#include <stdint.h>

/**
 * @brief Configure SPI1 and start the read-only probe once, application task only.
 * @param nowMs Current millisecond tick.
 */
void NorSpi1_Init(uint32_t nowMs);

/**
 * @brief Service at most one received and one transmitted byte without waiting.
 * @param nowMs Current millisecond tick. Call from application task only.
 */
void NorSpi1_Process(uint32_t nowMs);

#endif
