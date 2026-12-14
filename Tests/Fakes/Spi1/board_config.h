/*
 * W25Q64 read-only host regressions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef TEST_SPI1_BOARD_CONFIG_H
#define TEST_SPI1_BOARD_CONFIG_H

#include <stdint.h>

extern struct TestSpi { uint32_t CR1, SR, DR; } testSpi;
extern struct TestGpio { uint32_t CRL, BSRR; } testGpio;
extern struct TestRcc { uint32_t APB2ENR, APB2RSTR; } testRcc;

extern struct TestDwt { uint32_t CTRL, CYCCNT; } testDwt;
extern struct TestDebug { uint32_t DEMCR; } testDebug;
extern uint32_t testUid[3];
#define DWT (&testDwt)
#define CoreDebug (&testDebug)
#define UID_BASE testUid
#define CoreDebug_DEMCR_TRCENA_Msk (1U << 24)
#define DWT_CTRL_CYCCNTENA_Msk 1U
#define DWT_CTRL_NOCYCCNT_Msk (1U << 25)

#define GPIOA (&testGpio)
#define BOARD_NOR_CS_GPIO GPIOA
#define BOARD_NOR_CS_PIN 4U
#define RCC (&testRcc)
#define SPI1 (&testSpi)
#define RCC_APB2ENR_SPI1EN (1U << 12)
#define RCC_APB2RSTR_SPI1RST (1U << 12)
#define SPI_SR_RXNE 1U
#define SPI_SR_TXE 2U
#define SPI_SR_CRCERR 16U
#define SPI_SR_MODF 32U
#define SPI_SR_OVR 64U
#define SPI_SR_BSY 128U
#define SPI_CR1_MSTR 4U
#define SPI_CR1_BR_0 8U
#define SPI_CR1_BR_2 32U
#define SPI_CR1_SPE 64U
#define SPI_CR1_SSI 256U
#define SPI_CR1_SSM 512U
#endif
