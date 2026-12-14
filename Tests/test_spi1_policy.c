/*
 * Exercise the physical adapter's independent NOR command boundary.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <string.h>
#include "board_config.h"
#include "nor_loader.h"
#include "nor_spi1.h"
#include "nor_upload.h"

struct TestSpi testSpi;
struct TestGpio testGpio;
struct TestRcc testRcc;
static ScenarioSlotChoice_TypeDef active;
static NorUploadPhase_TypeDef phase;

ScenarioSlotChoice_TypeDef NorLoader_GetChoice(void) { return active; }
const ScenarioImage_TypeDef *NorLoader_GetImage(void) { return NULL; }
NorUploadPhase_TypeDef NorUpload_GetPhase(void) { return phase; }

/** @brief Invalid frames must not assert CS or send even the opcode. */
static void test_Frame(uint8_t op, uint32_t address, uint8_t length, const char *magic, bool permit)
{
    W25Q64Frame_TypeDef frame = {{op, (uint8_t)(address >> 16), (uint8_t)(address >> 8),
                                 (uint8_t)address}, length};
    if (magic) memcpy(frame.bytes + 4, magic, 4);
    SPI1->DR = 0x100;
    SPI1->SR = SPI_SR_TXE;
    if (op != 3 && op != 5 && op != 0x9F) {
        assert(NorSpi1_Transfer(&frame) == W25Q64_IO_ERROR);
        assert(SPI1->DR == 0x100 && GPIOA->BSRR == (1U << 4));
    }
    W25Q64Result_TypeDef result = NorSpi1_UpdateTransfer(&frame);
    if (permit) {
        assert(result == W25Q64_PENDING && SPI1->DR == op && GPIOA->BSRR == (1U << 20));
        assert(NorSpi1_UpdateTransfer(NULL) == W25Q64_IO_ERROR);
    } else {
        assert(result == W25Q64_IO_ERROR && SPI1->DR == 0x100);
    }
    assert(GPIOA->BSRR == (1U << 4));
}

int main(void)
{
    const uint32_t a = SCENARIO_SLOT_A_BASE, b = SCENARIO_SLOT_B_BASE;
    NorSpi1_Init();
    active = SCENARIO_SLOT_A;
    for (unsigned i = NOR_UPLOAD_NORMAL; i <= NOR_UPLOAD_LOCKED; ++i) {
        phase = (NorUploadPhase_TypeDef)i;
        bool updating = phase == NOR_UPLOAD_UPDATING;
        test_Frame(6, 0, 1, NULL, updating);
        test_Frame(4, 0, 1, NULL, updating);
        test_Frame(0x20, b, 4, NULL, updating);
        test_Frame(2, b + 256, 36, NULL, updating);
        test_Frame(0x35, 0, 2, NULL, phase != NOR_UPLOAD_LOCKED && phase != NOR_UPLOAD_STOPPING_PLAYER);
    }
    phase = NOR_UPLOAD_UPDATING;
    for (unsigned op = 0; op <= 255; ++op) {
        if (op == 2 || op == 3 || op == 4 || op == 5 || op == 6 || op == 0x35
            || op == 0x9F || op == 0x20) continue;
        for (unsigned length = 1; length <= 36; ++length) {
            test_Frame((uint8_t)op, b, (uint8_t)length, NULL, false);
        }
    }
    test_Frame(0x20, b + 1, 4, NULL, false);
    test_Frame(0x20, a, 4, NULL, false);
    test_Frame(0x20, a - 4096, 4, NULL, false);
    test_Frame(0x20, b, 5, NULL, false);
    test_Frame(6, 0, 2, NULL, false);
    test_Frame(3, 0x7FFFFF, 5, NULL, true);
    test_Frame(3, 0x7FFFFF, 6, NULL, false);
    test_Frame(3, a - 1, 5, NULL, false);
    test_Frame(2, b, 28, "XNOR", true);
    test_Frame(2, b, 28, "XBAD", false);
    test_Frame(2, b + 768, 8, "DONE", true);
    test_Frame(2, b + 768, 8, "FAIL", false);
    test_Frame(2, b + 768, 9, "DONE", false);
    for (unsigned pos = 0; pos < 4096; ++pos) {
        test_Frame(2, a + pos, 36, NULL, false);
        test_Frame(2, b + pos, 36, NULL, pos >= 256 && pos < 768 && pos % 32 == 0);
    }
    /* RX overwrites the opcode: do not switch frame or transport mid-CS. */
    W25Q64Frame_TypeDef frame = {{0x20, 0x7F, 0xF0, 0}, 4};
    W25Q64Frame_TypeDef other = frame;
    assert(NorSpi1_UpdateTransfer(&frame) == W25Q64_PENDING);
    assert(NorSpi1_UpdateTransfer(&other) == W25Q64_IO_ERROR);
    assert(NorSpi1_UpdateTransfer(&frame) == W25Q64_PENDING);
    assert(NorSpi1_Transfer(&frame) == W25Q64_IO_ERROR);
    assert(NorSpi1_UpdateTransfer(&frame) == W25Q64_PENDING);
    frame.length = 5;
    assert(NorSpi1_UpdateTransfer(&frame) == W25Q64_IO_ERROR);
    active = SCENARIO_SLOT_B;
    test_Frame(0x20, a, 4, NULL, true);
    test_Frame(0x20, b, 4, NULL, false);
    active = SCENARIO_SLOT_AMBIGUOUS_A;
    test_Frame(6, 0, 1, NULL, false);
    test_Frame(2, b, 28, "XNOR", false);
    active = SCENARIO_SLOT_FALLBACK;
    test_Frame(0x20, a, 4, NULL, false);
    test_Frame(2, b, 28, "XNOR", false);
#ifdef NOR_FIRST_INSTALL
    test_Frame(2, a, 28, "XNOR", true);
#else
    test_Frame(6, 0, 1, NULL, false);
    test_Frame(2, a, 28, "XNOR", false);
#endif
    return 0;
}
