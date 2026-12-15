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

/* Inspect the grant immediately after abort, before automatic SPI reinit
 * independently clears it. Keep this visibility local to the policy test. */
#include "../Core/Src/nor_spi1.c"

struct TestSpi testSpi;
struct TestGpio testGpio;
struct TestRcc testRcc;
static ScenarioSlotChoice_TypeDef active;
static NorUploadPhase_TypeDef phase;

#ifdef NOR_REPAIR_PROFILE
#include "nor_repair.h"
static uint64_t session;
static uint32_t recheckedTarget;
static bool cleanup;

uint64_t NorUpload_RepairSession(void) { return session; }
uint32_t NorRepair_EraseTarget(void) { return recheckedTarget; }
bool NorRepair_IsCleaningUp(void) { return cleanup; }
#endif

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

#ifdef NOR_REPAIR_PROFILE
/** @brief Delay TXE and complete exactly one authorized WREN. */
static void test_WriteEnable(void)
{
    W25Q64Frame_TypeDef enable = {{6}, 1};
    SPI1->SR = 0;
    assert(NorSpi1_UpdateTransfer(&enable) == W25Q64_PENDING);
    SPI1->SR = SPI_SR_TXE;
    assert(NorSpi1_UpdateTransfer(&enable) == W25Q64_PENDING && SPI1->DR == 6);
    SPI1->SR |= SPI_SR_RXNE;
    assert(NorSpi1_UpdateTransfer(&enable) == W25Q64_DONE);
}

/** @brief Supply a complete SR1 response, including after a transport reset. */
static void test_Status(uint8_t sr1)
{
    SPI1->SR = SPI_SR_TXE | SPI_SR_RXNE;
    W25Q64Frame_TypeDef status = {{5, 0xFF}, 2};
    assert(NorSpi1_UpdateTransfer(&status) == W25Q64_PENDING);
    assert(NorSpi1_UpdateTransfer(&status) == W25Q64_PENDING);
    SPI1->DR = sr1;
    assert(NorSpi1_UpdateTransfer(&status) == W25Q64_DONE);
}

static void test_Enable(uint8_t sr1)
{
    test_WriteEnable();
    test_Status(sr1);
}

/** @brief Even a valid boot status read cannot borrow a live repair session. */
static void test_RejectBootRead(void)
{
    W25Q64Frame_TypeDef status = {{5, 0xFF}, 2};
    SPI1->SR = SPI_SR_TXE;
    SPI1->DR = 0x100;
    assert(NorSpi1_Transfer(&status) == W25Q64_IO_ERROR);
    assert(SPI1->DR == 0x100 && GPIOA->BSRR == (1U << 4));
}

/** @brief Revoke a read mid-frame without relying on mutation-specific guards. */
static void test_StopRead(NorUploadPhase_TypeDef blocked)
{
    W25Q64Frame_TypeDef status = {{5, 0xFF}, 2};
    SPI1->SR = SPI_SR_TXE;
    assert(NorSpi1_UpdateTransfer(&status) == W25Q64_PENDING);
    assert(SPI1->DR == 5 && GPIOA->BSRR == (1U << 20));
    phase = blocked;
    SPI1->SR |= SPI_SR_RXNE;
    assert(NorSpi1_UpdateTransfer(&status) == W25Q64_IO_ERROR);
    assert(SPI1->DR == 5 && GPIOA->BSRR == (1U << 4));
    phase = NOR_UPLOAD_UPDATING;
}

/** @brief A late WEL sample must not revive an aborted erase grant. */
static void test_AbortEnableCheck(void)
{
    W25Q64Frame_TypeDef status = {{5, 0xFF}, 2};
    W25Q64Frame_TypeDef erase = {{0x20, 0x7F, 0xF0, 0}, 4};
    ++session;
    test_WriteEnable();
    assert(armedTarget == SCENARIO_SLOT_B_BASE);
    assert(NorSpi1_UpdateTransfer(&status) == W25Q64_PENDING);
    assert(SPI1->DR == 5 && GPIOA->BSRR == (1U << 20));
    assert(NorSpi1_UpdateTransfer(NULL) == W25Q64_IO_ERROR);
    assert(armedTarget == 0U && GPIOA->BSRR == (1U << 4));
    test_Status(2);
    SPI1->DR = 0x100;
    assert(NorSpi1_UpdateTransfer(&erase) == W25Q64_IO_ERROR);
    assert(SPI1->DR == 0x100 && GPIOA->BSRR == (1U << 4));
}

/** @brief Start erase, then try changing the target, owner or command under CS. */
static void test_Interrupt(unsigned fault)
{
    W25Q64Frame_TypeDef erase = {{0x20, 0x7F, 0xF0, 0}, 4};
    ++session;
    active = SCENARIO_SLOT_A;
    recheckedTarget = SCENARIO_SLOT_B_BASE;
    test_Enable(2);
    SPI1->SR = SPI_SR_TXE;
    assert(NorSpi1_UpdateTransfer(&erase) == W25Q64_PENDING && SPI1->DR == 0x20);
    switch (fault) {
    case 0: erase.bytes[2] = 0xE0; break;
    case 1: active = SCENARIO_SLOT_B; break;
    case 2: recheckedTarget = 0; break;
    case 3: phase = NOR_UPLOAD_LOCKED; break;
    default: ++session; break;
    }
    SPI1->SR |= SPI_SR_RXNE;
    assert(NorSpi1_UpdateTransfer(&erase) == W25Q64_IO_ERROR);
    assert(GPIOA->BSRR == (1U << 4) && SPI1->DR == 0x20);
    phase = NOR_UPLOAD_UPDATING;
    active = SCENARIO_SLOT_A;
    recheckedTarget = SCENARIO_SLOT_B_BASE;
}

/** @brief Rechecking and a successful enable are both required; neither is replayable. */
static void test_RepairPolicy(void)
{
    session = 10;
    phase = NOR_UPLOAD_UPDATING;
    active = SCENARIO_SLOT_A;
    test_Frame(6, 0, 1, NULL, false);
    test_Frame(4, 0, 1, NULL, false);
    cleanup = true;
    test_Frame(4, 0, 1, NULL, true);
    cleanup = false;
    recheckedTarget = SCENARIO_SLOT_A_BASE;
    test_Frame(6, 0, 1, NULL, false);
    recheckedTarget = SCENARIO_SLOT_B_BASE;
    test_RejectBootRead();
    test_StopRead(NOR_UPLOAD_STOPPING_PLAYER);
    test_StopRead(NOR_UPLOAD_LOCKED);
    test_AbortEnableCheck();
    test_Frame(2, recheckedTarget, 28, "XNOR", false);
    test_Frame(2, recheckedTarget + 256, 36, NULL, false);
    test_Frame(2, recheckedTarget + 768, 8, "DONE", false);
    test_Frame(0x20, recheckedTarget, 4, NULL, false);
    for (unsigned fault = 0; fault < 5; ++fault) test_Interrupt(fault);
    W25Q64Frame_TypeDef erase = {{0x20, 0x7F, 0xF0, 0}, 4};
    const uint8_t invalid[] = {0, 3, 6};
    for (unsigned i = 0; i < sizeof(invalid); ++i) {
        ++session;
        test_Enable(invalid[i]);
        assert(NorSpi1_UpdateTransfer(&erase) == W25Q64_IO_ERROR);
    }
    ++session;
    test_Enable(2);
    SPI1->SR = SPI_SR_TXE;
    for (unsigned i = 0; i < 4; ++i) {
        assert(NorSpi1_UpdateTransfer(&erase) == W25Q64_PENDING);
        SPI1->SR |= SPI_SR_RXNE;
    }
    assert(NorSpi1_UpdateTransfer(&erase) == W25Q64_DONE);
    W25Q64Frame_TypeDef replay = {{0x20, 0x7F, 0xF0, 0}, 4};
    assert(NorSpi1_UpdateTransfer(&replay) == W25Q64_IO_ERROR);
    NorSpi1_Init();
    test_Frame(0x20, recheckedTarget, 4, NULL, false);
    test_Frame(6, 0, 1, NULL, false);
    ++session;
    test_Frame(6, 0, 1, NULL, true); /* Abort after sending WREN. */
    test_Frame(6, 0, 1, NULL, false);
    test_Frame(0x20, recheckedTarget, 4, NULL, false);
}
#endif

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
#ifdef NOR_REPAIR_PROFILE
    test_RepairPolicy();
#endif
    return 0;
}
