/*
 * W25Q64 read-only host regressions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "board_config.h"
#include "nor_spi1.h"

#include <assert.h>
#include <stddef.h>

struct TestSpi testSpi;
struct TestGpio testGpio;
struct TestRcc testRcc;

#define SELECT (1U << 20)
#define RELEASE (1U << 4)

/** @brief Drive the real identification probe against the fake registers. */
static void test_Process(uint32_t nowMs)
{
    (void)W25Q64_ProcessProbe(nowMs, NorSpi1_Transfer);
}

/** @brief Check register setup and advance to the first in-flight byte. */
static void test_Start(void)
{
    GPIOA->CRL = 0xABC12345U;
    SPI1->SR = 0U;
    SPI1->DR = 0U;
    NorSpi1_Init();
    W25Q64_InitProbe(0U);
    assert(GPIOA->CRL == 0x94912345U && GPIOA->BSRR == RELEASE);
    assert(SPI1->CR1 == 0x36CU);
    test_Process(1U);
    assert(SPI1->DR == 0U && GPIOA->BSRR == RELEASE);
    SPI1->SR = SPI_SR_TXE;
    test_Process(2U);
    assert(SPI1->DR == 0x05U && GPIOA->BSRR == SELECT);
    test_Process(3U);
    assert(SPI1->DR == 0x05U && GPIOA->BSRR == SELECT);
}

/** @brief Stalled RX cannot renew the same tick's budget, even after reset. */
static void test_Budget(void)
{
    W25Q64Frame_TypeDef frame = {{0x05U, 0xFFU}, 2U};
    NorSpi1_Init();
    SPI1->SR = 0U;
    assert(NorSpi1_Transfer(&frame) == W25Q64_PENDING);
    assert(!NorSpi1_RequestPass(UINT32_MAX));
    SPI1->SR = SPI_SR_TXE;
    for (unsigned int i = 0; i < 16U; ++i) {
        assert(NorSpi1_Transfer(&frame) == W25Q64_PENDING);
        assert(NorSpi1_RequestPass(UINT32_MAX));
        assert(SPI1->DR == 0x05U && GPIOA->BSRR == SELECT);
    }
    assert(!NorSpi1_RequestPass(UINT32_MAX));
    assert(NorSpi1_Transfer(NULL) == W25Q64_IO_ERROR);
    assert(!NorSpi1_RequestPass(UINT32_MAX) && GPIOA->BSRR == RELEASE);
    assert(NorSpi1_Transfer(&frame) == W25Q64_PENDING);
    assert(!NorSpi1_RequestPass(UINT32_MAX));
    assert(NorSpi1_RequestPass(0U));
    assert(NorSpi1_Transfer(NULL) == W25Q64_IO_ERROR);
    assert(!NorSpi1_RequestPass(0U));
}

/**
 * @brief Model one 32-byte READ at PCLK2 / 64. One byte takes 512 cycles.
 * @param cyclesPerMs Core and PCLK2 cycles per millisecond.
 * @param passCycles Assumed interval between cooperative passes, not measured.
 * @param burst Use the production wakeup policy instead of tick-only service.
 * @retval Number of tick intervals including the final completion pass.
 */
static uint32_t test_Read(uint32_t cyclesPerMs, uint32_t passCycles, bool burst)
{
    W25Q64Frame_TypeDef frame;
    assert(W25Q64_PrepareRead(&frame, 0x7FE100U, 32U));
    const uint8_t command[] = {0x03U, 0x7FU, 0xE1U, 0x00U};
    uint32_t cycles = 0U;
    uint32_t ready = 0U;
    unsigned int sent = 0U;
    NorSpi1_Init();
    for (;;) {
        uint32_t ms = cycles / cyclesPerMs;
        assert(ms < 40U);
        SPI1->SR = SPI_SR_TXE;
        SPI1->DR = 0x100U; /* Sentinel for an unexpected write before RXNE. */
        if (sent != 0U && cycles >= ready) {
            SPI1->DR = 0x80U + sent;
            SPI1->SR |= SPI_SR_RXNE;
        }
        W25Q64Result_TypeDef result = NorSpi1_Transfer(&frame);
        if (result == W25Q64_DONE) {
            assert(sent == 36U && cycles >= ready && GPIOA->BSRR == RELEASE);
            assert(!NorSpi1_RequestPass(ms));
            for (unsigned int i = 0U; i < sent; ++i) {
                assert(frame.bytes[i] == 0x81U + i);
            }
            return ms + 1U;
        }
        assert(result == W25Q64_PENDING && GPIOA->BSRR == SELECT);
        if (cycles >= ready) {
            assert(sent < 36U);
            assert(SPI1->DR == (sent < sizeof(command) ? command[sent] : 0xFFU));
            ++sent;
            ready = cycles + 512U;
        } else {
            assert(SPI1->DR == 0x100U);
        }
        cycles = burst && NorSpi1_RequestPass(ms)
                 ? cycles + passCycles : (ms + 1U) * cyclesPerMs;
    }
}

/** @brief Exercise RXNE, TXE, BSY, peripheral errors and deadline cleanup. */
int main(void)
{
    test_Budget();
    const uint32_t clocks[] = {72000U, 8000U};
    for (unsigned int i = 0; i < 2U; ++i) {
        assert(test_Read(clocks[i], 128U, false) == 37U);
        assert(test_Read(clocks[i], 128U, true) == 8U);
        assert(test_Read(clocks[i], 512U, true) == 3U);
    }
    test_Start();
    SPI1->SR = SPI_SR_RXNE;
    SPI1->DR = 0U;
    test_Process(4U);
    assert(SPI1->DR == 0U && GPIOA->BSRR == SELECT);
    SPI1->SR = SPI_SR_TXE;
    test_Process(5U);
    assert(SPI1->DR == 0xFFU && GPIOA->BSRR == SELECT);
    SPI1->SR |= SPI_SR_RXNE | SPI_SR_BSY;
    SPI1->DR = 0U;
    test_Process(6U);
    assert(!NorSpi1_RequestPass(6U));
    assert(GPIOA->BSRR == SELECT);
    SPI1->SR = SPI_SR_TXE;
    test_Process(7U);
    assert(GPIOA->BSRR == RELEASE);
    test_Process(8U);
    assert(SPI1->DR == 0x9FU && GPIOA->BSRR == SELECT);
    test_Process(499U);
    assert(GPIOA->BSRR == SELECT);
    test_Process(500U);
    assert(GPIOA->BSRR == RELEASE && SPI1->CR1 == 0U);

    const uint32_t faults[] = {SPI_SR_MODF, SPI_SR_OVR, SPI_SR_CRCERR};
    for (unsigned int i = 0; i < 3U; ++i) {
        test_Start();
        SPI1->SR |= faults[i];
        test_Process(4U);
        assert(GPIOA->BSRR == RELEASE && SPI1->CR1 == 0U);
        SPI1->SR = SPI_SR_TXE | SPI_SR_RXNE;
        test_Process(5U);
        assert(SPI1->DR == 0x05U && GPIOA->BSRR == RELEASE);
    }
    W25Q64Frame_TypeDef frame = {{0}, 5U};
    SPI1->SR = SPI_SR_TXE;
    for (unsigned int opcode = 0; opcode <= 255U; ++opcode) {
        if (opcode != 0x03U) {
            frame.bytes[0] = (uint8_t)opcode;
            assert(NorSpi1_Transfer(&frame) == W25Q64_IO_ERROR);
            assert(GPIOA->BSRR == RELEASE);
        }
    }
    frame.bytes[0] = 0x03U;
    assert(NorSpi1_Transfer(&frame) == W25Q64_PENDING);
    assert(SPI1->CR1 == 0x36CU && SPI1->DR == 3U && GPIOA->BSRR == SELECT);
    assert(NorSpi1_Transfer(NULL) == W25Q64_IO_ERROR);
    assert(GPIOA->BSRR == RELEASE);
    return 0;
}
