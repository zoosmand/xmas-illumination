/*
 * W25Q64 read-only host regressions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "board_config.h"
#include "nor_spi1.h"

#include <assert.h>

struct TestSpi testSpi;
struct TestGpio testGpio;
struct TestRcc testRcc;

#define SELECT (1U << 20)
#define RELEASE (1U << 4)

/** @brief Check register setup and advance to the first in-flight byte. */
static void test_Start(void)
{
    GPIOA->CRL = 0xABC12345U;
    SPI1->SR = 0U;
    SPI1->DR = 0U;
    NorSpi1_Init(0U);
    assert(GPIOA->CRL == 0x94912345U && GPIOA->BSRR == RELEASE);
    assert(SPI1->CR1 == 0x36CU);
    NorSpi1_Process(1U);
    assert(SPI1->DR == 0U && GPIOA->BSRR == RELEASE);
    SPI1->SR = SPI_SR_TXE;
    NorSpi1_Process(2U);
    assert(SPI1->DR == 0x05U && GPIOA->BSRR == SELECT);
    NorSpi1_Process(3U);
    assert(SPI1->DR == 0x05U && GPIOA->BSRR == SELECT);
}

/** @brief Exercise RXNE, TXE, BSY, peripheral errors and deadline cleanup. */
int main(void)
{
    test_Start();
    SPI1->SR = SPI_SR_RXNE;
    SPI1->DR = 0U;
    NorSpi1_Process(4U);
    assert(SPI1->DR == 0U && GPIOA->BSRR == SELECT);
    SPI1->SR = SPI_SR_TXE;
    NorSpi1_Process(5U);
    assert(SPI1->DR == 0xFFU && GPIOA->BSRR == SELECT);
    SPI1->SR |= SPI_SR_RXNE | SPI_SR_BSY;
    SPI1->DR = 0U;
    NorSpi1_Process(6U);
    assert(GPIOA->BSRR == SELECT);
    SPI1->SR = SPI_SR_TXE;
    NorSpi1_Process(7U);
    assert(GPIOA->BSRR == RELEASE);
    NorSpi1_Process(8U);
    assert(SPI1->DR == 0x9FU && GPIOA->BSRR == SELECT);
    NorSpi1_Process(499U);
    assert(GPIOA->BSRR == SELECT);
    NorSpi1_Process(500U);
    assert(GPIOA->BSRR == RELEASE && SPI1->CR1 == 0U);

    const uint32_t faults[] = {SPI_SR_MODF, SPI_SR_OVR, SPI_SR_CRCERR};
    for (unsigned int i = 0; i < 3U; ++i) {
        test_Start();
        SPI1->SR |= faults[i];
        NorSpi1_Process(4U);
        assert(GPIOA->BSRR == RELEASE && SPI1->CR1 == 0U);
        SPI1->SR = SPI_SR_TXE | SPI_SR_RXNE;
        NorSpi1_Process(5U);
        assert(SPI1->DR == 0x05U && GPIOA->BSRR == RELEASE);
    }
    return 0;
}
