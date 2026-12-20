/*
 * W5500 SPI2 link probe.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef TEST_SPI2_STM32F1XX_H
#define TEST_SPI2_STM32F1XX_H

#include <stdint.h>

#define __NVIC_PRIO_BITS 4U
#define UID_BASE ((const uint32_t[]){1U, 2U, 3U})
static struct { uint32_t CR1, SR, DR; } testSpi;
static struct { uint32_t CRL, CRH, BSRR; } testB, testC;
static struct { uint32_t APB2ENR, APB1ENR, APB1RSTR; } testRcc;
#define GPIOB (&testB)
#define GPIOC (&testC)
#define RCC (&testRcc)
#define SPI2 (&testSpi)
#define RCC_APB2ENR_IOPBEN (1U << 3)
#define RCC_APB2ENR_IOPCEN (1U << 4)
#define RCC_APB1ENR_SPI2EN (1U << 14)
#define RCC_APB1RSTR_SPI2RST (1U << 14)
#define SPI_SR_RXNE 1U
#define SPI_SR_TXE 2U
#define SPI_SR_CRCERR 16U
#define SPI_SR_MODF 32U
#define SPI_SR_OVR 64U
#define SPI_SR_BSY 128U
#define SPI_CR1_MSTR 4U
#define SPI_CR1_BR_2 32U
#define SPI_CR1_SPE 64U
#define SPI_CR1_SSI 256U
#define SPI_CR1_SSM 512U
#endif
