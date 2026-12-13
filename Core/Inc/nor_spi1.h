/*
 * W25Q64 read-only SPI1 transport for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_SPI1_H
#define XMAS_NOR_SPI1_H

#include "w25q64.h"

/** @brief Configure dedicated SPI1 for read-only boot discovery, task only. */
void NorSpi1_Init(void);

/**
 * @brief Service one received and one transmitted byte without waiting.
 * @param frame Same in-place read frame until done, or NULL to abort.
 * @retval Pending, done, or I/O error with CS released.
 */
W25Q64Result_TypeDef NorSpi1_Transfer(W25Q64Frame_TypeDef *frame);

#endif
