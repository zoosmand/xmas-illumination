/*
 * W25Q64 read-only SPI1 transport for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_spi1.h"

#include <stddef.h>

#include "board_config.h"
#include "w25q64.h"

#define NOR_CS_BIT (1UL << BOARD_NOR_CS_PIN)

#define NOR_SPI1_EXTRA_PASSES 16U

/* Per tick, not per frame: reinitializing after a fault must not refill it. */
static uint32_t budgetMs;
static uint8_t extraPasses;
static uint8_t offset;
static bool receiving;
static bool resetRequired;

/**
 * @brief Deselect before disabling SPI1. Reset the peripheral before reuse.
 * @retval W25Q64_IO_ERROR for the loader.
 */
static W25Q64Result_TypeDef norSpi1_Abort(void)
{
    BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
    SPI1->CR1 = 0U;
    resetRequired = true;
    return W25Q64_IO_ERROR;
}

bool NorSpi1_RequestPass(uint32_t nowMs)
{
    if (!receiving || resetRequired) {
        return false;
    }
    if (nowMs != budgetMs) {
        budgetMs = nowMs;
        extraPasses = 0U;
    }
    if (extraPasses >= NOR_SPI1_EXTRA_PASSES) {
        return false;
    }
    ++extraPasses;
    return true;
}

W25Q64Result_TypeDef NorSpi1_Transfer(W25Q64Frame_TypeDef *frame)
{
    if (frame == NULL) {
        return norSpi1_Abort();
    }
    if (resetRequired) {
        NorSpi1_Init();
    }
    /* RX overwrites the command byte, so check only before asserting CS. */
    if (!receiving && offset == 0U
        && (frame->length > sizeof(frame->bytes)
            || !((frame->bytes[0] == 0x05U && frame->length == 2U)
                 || (frame->bytes[0] == 0x9FU && frame->length == 4U)
                 || (frame->bytes[0] == 0x03U && frame->length >= 5U)))) {
        return norSpi1_Abort();
    }
    const uint32_t status = SPI1->SR;
    if ((status & (SPI_SR_MODF | SPI_SR_OVR | SPI_SR_CRCERR)) != 0U) {
        return norSpi1_Abort();
    }
    if (receiving) {
        if ((status & SPI_SR_RXNE) == 0U) {
            return W25Q64_PENDING;
        }
        frame->bytes[offset++] = (uint8_t)SPI1->DR;
        receiving = false;
    }
    if ((status & SPI_SR_TXE) == 0U) {
        return W25Q64_PENDING;
    }
    if (offset == frame->length) {
        if ((status & SPI_SR_BSY) != 0U) {
            return W25Q64_PENDING;
        }
        BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
        offset = 0U;
        return W25Q64_DONE;
    }
    if (offset == 0U) {
        BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT << 16U;
    }
    SPI1->DR = frame->bytes[offset];
    receiving = true;
    return W25Q64_PENDING;
}

void NorSpi1_Init(void)
{
    /* Board_Init has already driven PA4 HIGH. Do not disturb PA0..PA4. */
    BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
    RCC->APB2RSTR |= RCC_APB2RSTR_SPI1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_SPI1RST;
    /* PA5/PA7 alternate push-pull 10 MHz, PA6 floating input. */
    GPIOA->CRL = (GPIOA->CRL & 0x000FFFFFUL) | 0x94900000UL;
    /* Software NSS high, master, mode 0, MSB first, PCLK2 / 64. */
    SPI1->CR1 = SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_MSTR | SPI_CR1_BR_2 | SPI_CR1_BR_0;
    SPI1->CR1 |= SPI_CR1_SPE;
    offset = 0U;
    receiving = false;
    resetRequired = false;
}
