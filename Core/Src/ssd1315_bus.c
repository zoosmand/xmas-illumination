/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ssd1315_bus.h"
#include "board_config.h"

#define BUS_ERRORS (I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_AF | I2C_SR1_OVR | I2C_SR1_TIMEOUT)

static enum { BUS_OFF, BUS_IDLE, BUS_START, BUS_ADDRESS, BUS_DATA, BUS_STOP } phase;
static uint32_t startedMs;
/* Task-owned debugger diagnostics since boot; deadline misses are a subset. */
static volatile uint32_t ssd1315AbortCount;
static volatile uint32_t ssd1315TimeoutCount;

/** @brief Configure dedicated PB6/PB7, standard mode 100 kHz on APB1 at 36 MHz. */
static void ssd1315Bus_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    RCC->AHBENR |= RCC_AHBENR_DMA1EN;
    AFIO->MAPR &= ~AFIO_MAPR_I2C1_REMAP;
    GPIOB->CRL = (GPIOB->CRL & ~(GPIO_CRL_MODE6 | GPIO_CRL_CNF6 |
                                  GPIO_CRL_MODE7 | GPIO_CRL_CNF7))
                 | GPIO_CRL_MODE6_1 | GPIO_CRL_CNF6 | GPIO_CRL_MODE7_1 | GPIO_CRL_CNF7;
    RCC->APB1RSTR |= RCC_APB1RSTR_I2C1RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_I2C1RST;
    I2C1->CR2 = BOARD_APB1_CLOCK_HZ / 1000000U;
    I2C1->CCR = BOARD_APB1_CLOCK_HZ / 200000U;
    I2C1->TRISE = BOARD_APB1_CLOCK_HZ / 1000000U + 1U;
    I2C1->OAR1 = 1U << 14;
    I2C1->CR1 = I2C_CR1_PE;
    phase = BUS_IDLE;
}

/** @brief Release the DMA source and reset the dedicated peripheral after a fault. */
static void ssd1315Bus_Abort(void)
{
    DMA1_Channel6->CCR = 0U;
    DMA1->IFCR = DMA_IFCR_CGIF6;
    RCC->APB1RSTR |= RCC_APB1RSTR_I2C1RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_I2C1RST;
    phase = BUS_OFF;
    ++ssd1315AbortCount;
}

SSD1315BusResult_TypeDef SSD1315Bus_Write(const uint8_t *bytes, uint16_t length,
                                         uint32_t nowMs)
{
    if (phase == BUS_OFF) {
        if (SystemCoreClock != BOARD_SYSTEM_CLOCK_HZ) return SSD1315_BUS_ERROR;
        ssd1315Bus_Init();
    }
    uint32_t status = I2C1->SR1;
    const bool timedOut = phase != BUS_IDLE && nowMs - startedMs >= 40U;
    if ((status & BUS_ERRORS) || (DMA1->ISR & DMA_ISR_TEIF6) || timedOut) {
        if (timedOut) ++ssd1315TimeoutCount;
        ssd1315Bus_Abort();
        return SSD1315_BUS_ERROR;
    }
    switch (phase) {
    case BUS_IDLE:
        if (I2C1->SR2 & I2C_SR2_BUSY) {
            ssd1315Bus_Abort();
            return SSD1315_BUS_ERROR;
        }
        startedMs = nowMs;
        I2C1->CR1 |= I2C_CR1_START;
        phase = BUS_START;
        break;
    case BUS_START:
        if (status & I2C_SR1_SB) {
            I2C1->DR = BOARD_SSD1315_ADDRESS << 1;
            phase = BUS_ADDRESS;
        }
        break;
    case BUS_ADDRESS:
        if (status & I2C_SR1_ADDR) {
            /* Set up low-priority DMA before reading SR2 releases SCL. */
            DMA1_Channel6->CPAR = (uint32_t)(uintptr_t)&I2C1->DR;
            DMA1_Channel6->CMAR = (uint32_t)(uintptr_t)bytes;
            DMA1_Channel6->CNDTR = length;
            DMA1_Channel6->CCR = DMA_CCR_DIR | DMA_CCR_MINC | DMA_CCR_EN;
            I2C1->CR2 |= I2C_CR2_DMAEN;
            (void)I2C1->SR2;
            phase = BUS_DATA;
        }
        break;
    case BUS_DATA:
        /* DMA completion alone does not mean the last byte was ACKed. */
        if ((DMA1->ISR & DMA_ISR_TCIF6) && (status & I2C_SR1_BTF)) {
            I2C1->CR2 &= ~I2C_CR2_DMAEN;
            DMA1_Channel6->CCR = 0U;
            DMA1->IFCR = DMA_IFCR_CGIF6;
            I2C1->CR1 |= I2C_CR1_STOP;
            phase = BUS_STOP;
        }
        break;
    case BUS_STOP:
        if (!(I2C1->CR1 & I2C_CR1_STOP) && !(I2C1->SR2 & I2C_SR2_BUSY)) {
            phase = BUS_IDLE;
            return SSD1315_BUS_DONE;
        }
        break;
    default:
        break;
    }
    return SSD1315_BUS_PENDING;
}
