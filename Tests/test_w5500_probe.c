/*
 * W5500 SPI2 link probe.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdio.h>
#include "../Core/Src/w5500_probe.c"

static uint32_t tick;

/** @brief Check reset assertion and settling across tick rollover. */
static void testReset(void)
{
    assert(GPIOC->BSRR == (1UL << 23U));
    assert(GPIOB->BSRR == (1UL << 12U));
    assert(SPI2->CR1 == 0x364U);
    W5500Probe_Process(tick + 2U);
    assert(w5500Probe.state == PROBE_RESET);
    tick += 3U;
    W5500Probe_Process(tick);
    assert(GPIOC->BSRR == (1UL << 7U));
    W5500Probe_Process(tick + 99U);
    assert(w5500Probe.state == PROBE_RECOVERY);
    tick += 100U;
    W5500Probe_Process(tick);
    assert(w5500Probe.state == PROBE_VERSION);
}

/** @brief Model four transfers, checking CS, frame bytes and per-tick pacing. */
static void testFrame(uint8_t address, uint8_t value)
{
    SPI2->SR = SPI_SR_TXE;
    for (unsigned i = 0U; i < 4U; ++i) {
        W5500Probe_Process(++tick);
        assert(GPIOB->BSRR == (1UL << 28U));
        assert(SPI2->DR == (i == 1U ? address : 0U));
        SPI2->DR = i == 3U ? value : 0xAAU;
        SPI2->SR = SPI_SR_TXE | SPI_SR_RXNE;
        W5500Probe_Process(tick);
        assert(sent == i + 1U && pending);
    }
    W5500Probe_Process(++tick);
    assert(GPIOB->BSRR == (1UL << 12U));
}

/** @brief Check failure isolation, quiet backoff and automatic reset. */
static void testRetry(ProbeFault_TypeDef fault, uint32_t delayMs)
{
    assert(!w5500Probe.valid && w5500Probe.lastFault == fault);
    assert(SPI2->CR1 == 0U && GPIOB->BSRR == (1UL << 12U));
    W5500Probe_Process(tick + delayMs - 1U);
    assert(w5500Probe.state == PROBE_BACKOFF);
    tick += delayMs;
    W5500Probe_Process(tick);
    testReset();
}

/** @brief Check successful polling, removal, stalls and fault recovery. */
int main(void)
{
    tick = UINT32_MAX - 1U;
    GPIOB->CRH = 0xABCDU;
    GPIOC->CRL = 0x123456U;
    W5500Probe_Init(tick);
    assert(GPIOB->CRH == 0x9492ABCDU && GPIOC->CRL == 0x24123456U);
    assert(RCC->APB1ENR == (1U << 14U) && RCC->APB2ENR == 24U);
    testReset();
    testFrame(0x39U, 4U);
    testFrame(0x2EU, 0xB8U);
    assert(!w5500Probe.valid);
    testFrame(0x39U, 4U);
    assert(w5500Probe.valid && !(w5500Probe.phy & 1U));
    W5500Probe_Process(tick + 999U);
    assert(w5500Probe.state == PROBE_IDLE);
    tick += 1000U;
    W5500Probe_Process(tick);
    testFrame(0x2EU, 0xB9U);
    testFrame(0x39U, 4U);
    assert(w5500Probe.valid && (w5500Probe.phy & 1U));
    tick += 1000U;
    W5500Probe_Process(tick);
    testFrame(0x2EU, 0xFFU);
    testFrame(0x39U, 0xFFU);
    testRetry(PROBE_WRONG_ID, 1000U);
    testFrame(0x39U, 0U);
    testRetry(PROBE_WRONG_ID, 2000U);

    const uint32_t stalls[] = {0U, SPI_SR_TXE, SPI_SR_TXE | SPI_SR_BSY};
    for (unsigned i = 0U; i < 3U; ++i) {
        SPI2->SR = i == 0U ? 0U : SPI_SR_TXE;
        W5500Probe_Process(++tick);
        SPI2->SR = stalls[i];
        if (i == 2U) {
            /* The last byte has arrived, but the shifter remains busy. */
            SPI2->SR = SPI_SR_TXE | SPI_SR_RXNE;
            for (unsigned j = 1U; j <= 3U; ++j) {
                W5500Probe_Process(tick + j);
            }
            SPI2->SR |= SPI_SR_BSY;
        }
        W5500Probe_Process(tick + 18U);
        if (i == 2U) {
            assert(sent == 4U && !pending && GPIOB->BSRR == (1UL << 28U));
        }
        assert(w5500Probe.state == PROBE_VERSION);
        tick += 19U;
        W5500Probe_Process(tick);
        testRetry(PROBE_TIMEOUT, 4000U << i);
    }
    assert(w5500Probe.timeouts == 3U);
    const uint32_t errors[] = {SPI_SR_MODF, SPI_SR_OVR, SPI_SR_CRCERR};
    for (unsigned i = 0U; i < 3U; ++i) {
        SPI2->SR = errors[i];
        W5500Probe_Process(++tick);
        testRetry(PROBE_SPI_ERROR, i == 0U ? 32000U : 60000U);
    }
    testFrame(0x39U, 4U);
    testFrame(0x2EU, 1U);
    testFrame(0x39U, 4U);
    assert(w5500Probe.valid && w5500Probe.sampleMs == tick && retryMs == 0U);
    puts("W5500 probe passed");
    return 0;
}
