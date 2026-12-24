/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
/* Task-driven register model; tests explicitly advance hardware flags. */
#ifndef TEST_I2C1_STM32F1XX_H
#define TEST_I2C1_STM32F1XX_H
#include <stdint.h>
#define __NVIC_PRIO_BITS 4U
static uint32_t SystemCoreClock = 72000000U;
static struct { uint32_t APB1ENR, APB2ENR, AHBENR, APB1RSTR; } clocks;
static struct { uint32_t MAPR; } remap;
static struct { uint32_t CRL; } port;
static struct { uint32_t SR1, SR2, CR1, CR2, CCR, TRISE, OAR1, DR; } bus;
static struct { uint32_t ISR, IFCR; } dma;
static struct { uint32_t CCR, CPAR, CMAR, CNDTR; } channel;

#define RCC (&clocks)
#define GPIOB (&port)
#define AFIO (&remap)
#define I2C1 (&bus)
#define DMA1 (&dma)
#define DMA1_Channel6 (&channel)
#define RCC_APB2ENR_IOPBEN (1U << 3)
#define RCC_APB2ENR_AFIOEN 1U
#define RCC_APB1ENR_I2C1EN (1U << 21)
#define RCC_APB1RSTR_I2C1RST (1U << 21)
#define RCC_AHBENR_DMA1EN 1U
#define AFIO_MAPR_I2C1_REMAP 2U
#define GPIO_CRL_MODE6 (3U << 24)
#define GPIO_CRL_CNF6 (3U << 26)
#define GPIO_CRL_MODE7 (3U << 28)
#define GPIO_CRL_CNF7 (3U << 30)
#define GPIO_CRL_MODE6_1 (2U << 24)
#define GPIO_CRL_MODE7_1 (2U << 28)
#define I2C_CR1_PE 1U
#define I2C_CR1_START (1U << 8)
#define I2C_CR1_STOP (1U << 9)
#define I2C_CR2_DMAEN (1U << 11)
#define I2C_SR1_SB 1U
#define I2C_SR1_ADDR 2U
#define I2C_SR1_BTF 4U
#define I2C_SR1_BERR (1U << 8)
#define I2C_SR1_ARLO (1U << 9)
#define I2C_SR1_AF (1U << 10)
#define I2C_SR1_OVR (1U << 11)
#define I2C_SR1_TIMEOUT (1U << 14)
#define I2C_SR2_BUSY 2U
#define DMA_CCR_EN 1U
#define DMA_CCR_DIR 16U
#define DMA_CCR_MINC 128U
#define DMA_ISR_TCIF6 (1U << 21)
#define DMA_ISR_TEIF6 (1U << 23)
#define DMA_IFCR_CGIF6 (1U << 20)
#endif
