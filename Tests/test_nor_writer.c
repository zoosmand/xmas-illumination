/*
 * Host-only W25Q64 command model and fault injection for the inactive-slot writer.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_writer.h"
#include "scenario_slot.h"

#include <assert.h>
#include <string.h>

#define SLOT_A 0x7FE000U
#define SLOT_B 0x7FF000U
#define SECTOR 4096U

static uint8_t flash[2U * SECTOR];
static uint8_t payload[SECTOR];
static uint32_t target;
static uint32_t tick;
static uint32_t busyPolls;
static unsigned int calls;
static unsigned int aborts;
static unsigned int enables;
static unsigned int disables;
static unsigned int mutations;
static unsigned int reads;
static uint8_t sr1;
static uint8_t sr2;
static uint8_t stallOpcode;
static uint8_t lostReply;
static unsigned int completed;
static unsigned int dropAt;
static bool wrongId;
static bool ignoreEnable;
static bool ignoreDisable;
static bool partial;
static bool stuck;
static bool holdWel;
static bool inFlight;
static W25Q64Frame_TypeDef saved;

/** @brief Start with a canary in the active sector and an erased destination. */
static void test_Reset(uint32_t destination)
{
    target = destination;
    memset(flash, 0xA6, sizeof(flash));
    memset(flash + (target - SLOT_A), 0xFF, SECTOR);
    sr1 = stallOpcode = lostReply = 0;
    sr2 = 0x02; /* QE set as observed on the fitted FV. */
    calls = aborts = enables = disables = mutations = reads = busyPolls = 0;
    completed = dropAt = 0;
    wrongId = ignoreEnable = ignoreDisable = partial = stuck = holdWel = false;
    assert(!inFlight);
}

/** @brief Emulate one CS-delimited command; only the declared opcodes are legal. */
static void test_Execute(W25Q64Frame_TypeDef *frame)
{
    const uint8_t *tx = saved.bytes;
    uint8_t opcode = tx[0];
    uint8_t size = saved.length;
    assert(size > 0 && size <= sizeof(saved.bytes));
    assert(!busyPolls || opcode == 0x05);
    memset(frame->bytes, 0, sizeof(frame->bytes));
    switch (opcode) {
    case 0x05:
        assert(size == 2);
        frame->bytes[1] = sr1;
        if (busyPolls) {
            --busyPolls;
            frame->bytes[1] |= 1U;
        }
        break;
    case 0x35:
        assert(size == 2);
        frame->bytes[1] = sr2;
        break;
    case 0x9F:
        assert(size == 4);
        memcpy(frame->bytes + 1, "\xEF\x40\x17", 3);
        if (wrongId) {
            frame->bytes[3] = 0x18;
        }
        break;
    case 0x06:
        assert(size == 1 && !(sr1 & 0x1E) && !(sr2 & 0xC0));
        ++enables;
        if (!ignoreEnable) {
            sr1 |= 2U;
        }
        break;
    case 0x04:
        assert(size == 1 && (sr1 & 2) && !(sr2 & 0x80));
        ++disables;
        if (!ignoreDisable) {
            sr1 &= 0xFD;
        }
        break;
    case 0x03:
    case 0x02:
    case 0x20: {
        uint32_t address = ((uint32_t)tx[1] << 16U) | ((uint32_t)tx[2] << 8U) | tx[3];
        assert(size >= 4 && address >= target && address < target + SECTOR);
        uint32_t count = size - 4U;
        assert(address + count <= target + SECTOR);
        uint8_t *cell = flash + (address - SLOT_A);
        if (opcode == 0x03) {
            assert(count && !(sr1 & 2));
            ++reads;
            memcpy(frame->bytes + 4, cell, count);
            break;
        }
        assert((sr1 & 0x1E) == 2 && !(sr2 & 0xC0));
        ++mutations;
        assert(mutations == enables);
        if (opcode == 0x20) {
            assert(size == 4 && address == target && address % SECTOR == 0);
            memset(cell, 0xFF, partial ? SECTOR - 1U : SECTOR);
        } else {
            assert(count && address % 256U + count <= 256U);
            for (uint32_t i = 0; i < count; ++i) {
                assert(cell[i] == 0xFF);
                if (!partial || i != count - 1U) {
                    cell[i] &= tx[4U + i];
                }
            }
        }
        if (!holdWel) {
            sr1 &= 0xFD;
        }
        busyPolls = stuck ? UINT32_MAX : 1U;
        break;
    }
    default:
        assert(false); /* In particular: no chip erase or status/protection writes. */
    }
}

/** @brief Enforce asynchronous in-place transfers, including lost completion. */
static W25Q64Result_TypeDef test_Transfer(W25Q64Frame_TypeDef *frame)
{
    ++calls;
    if (!frame) {
        assert(inFlight);
        inFlight = false;
        ++aborts;
        return W25Q64_IO_ERROR;
    }
    if (!inFlight) {
        saved = *frame;
        inFlight = true;
        frame->bytes[0] = 0xEE;
        return W25Q64_PENDING;
    }
    assert(frame->bytes[0] == 0xEE && saved.length == frame->length);
    if (saved.bytes[0] == stallOpcode) {
        return W25Q64_PENDING;
    }
    inFlight = false;
    test_Execute(frame);
    ++completed;
    return saved.bytes[0] == lostReply || completed == dropAt ? W25Q64_IO_ERROR : W25Q64_DONE;
}

/** @brief Check service budget and that all terminal results stop bus activity. */
static void test_Run(NorWriterResult_TypeDef expected, uint32_t budget)
{
    NorWriterResult_TypeDef status;
    do {
        assert(budget-- > 0U);
        unsigned int before = calls;
        status = NorWriter_Process(tick++);
        assert(calls <= before + 1U);
    } while (status == NOR_WRITER_PENDING);
    assert(status == expected && !inFlight);
    unsigned int before = calls;
    assert(NorWriter_Process(tick++) == expected && calls == before);
    const uint8_t *active = flash + (target == SLOT_A ? SECTOR : 0U);
    for (unsigned int i = 0; i < SECTOR; ++i) {
        assert(active[i] == 0xA6);
    }
}

/** @brief Recovery must not replay even an operation with a missing response. */
static void test_Recover(void)
{
    unsigned int previous = mutations;
    assert(!NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, test_Transfer, tick));
    assert(NorWriter_StartRecovery(tick));
    assert(!NorWriter_StartRecovery(tick));
    test_Run(NOR_WRITER_RESCAN_REQUIRED, 30);
    assert(mutations == previous && !(sr1 & 2));
}

/** @brief Reject invalid ownership, overflow, cross-sector and misaligned requests. */
static void test_Bounds(void)
{
    test_Reset(SLOT_B);
    assert(NorWriter_Process(0) == NOR_WRITER_IDLE);
    assert(!NorWriter_StartRecovery(0));
    assert(!NorWriter_StartErase(NOR_WRITER_NO_GRANT, SLOT_A, test_Transfer, 0));
    for (unsigned int i = 0; i <= SCENARIO_SLOT_AMBIGUOUS_A; ++i) {
        assert(!NorWriter_StartProgram((NorWriterGrant_TypeDef)i, SLOT_A, payload, 1, test_Transfer, 0));
        assert(!NorWriter_StartProgram((NorWriterGrant_TypeDef)i, SLOT_B, payload, 1, test_Transfer, 0));
    }
    assert(!NorWriter_StartErase(NOR_WRITER_PROVISION_EMPTY_A, SLOT_A, test_Transfer, 0));
    assert(!NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_A, test_Transfer, 0));
    assert(!NorWriter_StartErase(NOR_WRITER_REPLACE_A_KEEP_B, SLOT_B, test_Transfer, 0));
    assert(!NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B + 1, test_Transfer, 0));
    assert(!NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, NULL, 0));
    assert(!NorWriter_StartProgram(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, NULL, 4, test_Transfer, 0));
    assert(!NorWriter_StartProgram(NOR_WRITER_REPLACE_A_KEEP_B, SLOT_B - 1, payload, 2, test_Transfer, 0));
    assert(!NorWriter_StartProgram(NOR_WRITER_PROVISION_EMPTY_A, SLOT_B, payload, 1, test_Transfer, 0));
    const uint32_t bad[][2] = {{0, 1}, {SLOT_A, 1}, {SLOT_B, 0}, {SLOT_B, UINT32_MAX},
                               {UINT32_MAX, 2}, {0x7FFFFF, 2}, {0x800000, 1}};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(!NorWriter_StartProgram(NOR_WRITER_REPLACE_B_KEEP_A, bad[i][0], payload,
                                       bad[i][1], test_Transfer, tick));
    }
    assert(!calls);
}

/** @brief Check full erase verification and unaligned multi-page programming. */
static void test_Success(void)
{
    test_Reset(SLOT_B);
    memset(flash + SECTOR, 0, SECTOR);
    tick = UINT32_MAX - 10U;
    assert(NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, test_Transfer, tick));
    assert(!NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 300);
    assert(mutations == 1 && reads == 128);
    assert(NorWriter_StartProgram(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B + 250, payload,
                                  300, test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 300);
    assert(mutations == 12 && reads == 150);
    assert(memcmp(flash + SECTOR + 250, payload, 300) == 0);
    assert(flash[SECTOR + 249] == 0xFF && flash[SECTOR + 550] == 0xFF);
    assert(NorWriter_StartProgram(NOR_WRITER_REPLACE_B_KEEP_A, 0x7FFFFF, payload, 1,
                                  test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 50);
    assert(flash[sizeof(flash) - 1] == payload[0]);
    test_Reset(SLOT_A);
    assert(NorWriter_StartProgram(NOR_WRITER_PROVISION_EMPTY_A, SLOT_A, payload, 24,
                                  test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 50);
    assert(NorWriter_StartErase(NOR_WRITER_REPLACE_A_KEEP_B, SLOT_A, test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 300);
    assert(NorWriter_StartProgram(NOR_WRITER_REPLACE_A_KEEP_B, SLOT_A, payload, SECTOR,
                                  test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 3000);
    assert(memcmp(flash, payload, SECTOR) == 0);
}

/** @brief Verify eight disjoint partial programs and preserve adjacent pages. */
static void test_FvPage(void)
{
    test_Reset(SLOT_B);
    flash[SECTOR + 255] = 0xA5;
    flash[SECTOR + 512] = 0x5A;
    assert(NorWriter_StartProgram(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B + 256, payload,
                                  256, test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFIED, 300);
    assert(mutations == 8 && enables == 8 && reads == 16);
    assert(memcmp(flash + SECTOR + 256, payload, 256) == 0);
    assert(flash[SECTOR + 255] == 0xA5 && flash[SECTOR + 512] == 0x5A);
    assert(sr2 == 0x02);
}

/** @brief Submit the standard fault case against B. */
static void test_Program(void)
{
    assert(NorWriter_StartProgram(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, payload, 64,
                                  test_Transfer, tick));
}

/** @brief Check refusal before enabling writes, including a late nonblank byte. */
static void test_Preflight(void)
{
    test_Reset(SLOT_B);
    for (unsigned int bp = 1U; bp <= 7U; ++bp) {
        sr1 = (uint8_t)(bp << 2U);
        test_Program();
        test_Run(NOR_WRITER_PROTECTED, 20);
        sr1 = 0;
        test_Recover();
    }
    sr2 = 0x42;
    test_Program();
    test_Run(NOR_WRITER_PROTECTED, 20);
    sr2 = 0x80;
    assert(NorWriter_StartRecovery(tick));
    test_Run(NOR_WRITER_SUSPENDED, 20);
    sr2 = 2;
    test_Recover();
    sr2 = 0x82;
    assert(NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, test_Transfer, tick));
    test_Run(NOR_WRITER_SUSPENDED, 20);
    sr2 = 2;
    test_Recover();
    wrongId = true;
    test_Program();
    test_Run(NOR_WRITER_WRONG_ID, 20);
    wrongId = false;
    test_Recover();
    flash[SECTOR + 63] = 0;
    test_Program();
    test_Run(NOR_WRITER_NOT_ERASED, 20);
    assert(!enables && !mutations);
    test_Recover();
}

/** @brief A changed SR2 after the first program must prevent the next WREN. */
static void test_FvStatusChange(void)
{
    const uint8_t faults[] = {0x42, 0x82};
    for (unsigned int i = 0U; i < 2U; ++i) {
        test_Reset(SLOT_B);
        test_Program();
        for (unsigned int n = 0U; n < 30U && !mutations; ++n) {
            assert(NorWriter_Process(tick++) == NOR_WRITER_PENDING);
        }
        assert(mutations == 1U);
        sr2 = faults[i];
        test_Run(i == 0U ? NOR_WRITER_PROTECTED : NOR_WRITER_SUSPENDED, 20);
        assert(enables == 1U && mutations == 1U);
        sr2 = 2;
        test_Recover();
    }
}

/** @brief Verify fail-closed behavior on WEL and data faults. */
static void test_Faults(void)
{
    test_Reset(SLOT_B);
    ignoreEnable = true;
    test_Program();
    test_Run(NOR_WRITER_LATCH_ERROR, 20);
    assert(!mutations);
    test_Recover();
    test_Reset(SLOT_B);
    lostReply = 0x06;
    test_Program();
    test_Run(NOR_WRITER_IO_ERROR, 20);
    assert(!mutations && (sr1 & 2));
    ignoreDisable = true;
    assert(NorWriter_StartRecovery(tick));
    test_Run(NOR_WRITER_LATCH_ERROR, 20);
    ignoreDisable = false;
    test_Recover();
    assert(disables == 2);
    test_Reset(SLOT_B);
    partial = true;
    test_Program();
    test_Run(NOR_WRITER_VERIFY_ERROR, 40);
    assert(mutations == 1);
    test_Recover();
    memset(flash + SECTOR, 0, SECTOR);
    assert(NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, test_Transfer, tick));
    test_Run(NOR_WRITER_VERIFY_ERROR, 300);
    assert(flash[sizeof(flash) - 1] == 0);
    test_Recover();
    test_Reset(SLOT_B);
    holdWel = true;
    test_Program();
    test_Run(NOR_WRITER_LATCH_ERROR, 30);
    test_Recover();
    assert(disables == 1);
}

/** @brief Distinguish frame stalls, late completion and unknown command outcome. */
static void test_Timeouts(void)
{
    test_Reset(SLOT_B);
    stallOpcode = 0x02;
    test_Program();
    test_Run(NOR_WRITER_TIMEOUT, 130);
    assert(aborts == 1 && !mutations);
    test_Recover();
    assert(disables == 1);
    test_Reset(SLOT_B);
    lostReply = 0x02;
    test_Program();
    test_Run(NOR_WRITER_IO_ERROR, 30);
    assert(mutations == 1 && busyPolls && flash[SECTOR] == payload[0]);
    test_Recover();
    test_Reset(SLOT_B);
    stuck = true;
    test_Program();
    test_Run(NOR_WRITER_TIMEOUT, 35);
    assert(mutations == 1 && busyPolls);
    assert(NorWriter_StartRecovery(tick));
    test_Run(NOR_WRITER_TIMEOUT, 501);
    busyPolls = 1;
    test_Recover();
    test_Reset(SLOT_B);
    stuck = true;
    tick = UINT32_MAX - 100U;
    assert(NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B, test_Transfer, tick));
    test_Run(NOR_WRITER_TIMEOUT, 520);
    assert(mutations == 1 && busyPolls);
    busyPolls = 0;
    test_Recover();
    test_Reset(SLOT_B);
    test_Program();
    assert(NorWriter_Process(tick) == NOR_WRITER_PENDING);
    tick += 60000U;
    assert(NorWriter_Process(tick) == NOR_WRITER_TIMEOUT && aborts == 1);
    test_Recover();
}

/** @brief Lose each possible reply after the device has consumed its command. */
static void test_LostReplies(bool sectorErase)
{
    unsigned int last = 0;
    for (unsigned int position = 0; position <= last; ++position) {
        test_Reset(SLOT_B);
        dropAt = position;
        if (sectorErase) {
            memset(flash + SECTOR, 0xA5, SECTOR);
            assert(NorWriter_StartErase(NOR_WRITER_REPLACE_B_KEEP_A, SLOT_B,
                                        test_Transfer, tick));
        } else {
            test_Program();
        }
        if (position == 0) {
            test_Run(NOR_WRITER_VERIFIED, 300);
            last = completed;
            assert(last == (sectorErase ? 138U : 20U));
        } else {
            test_Run(NOR_WRITER_IO_ERROR, 300);
            assert(completed == position);
            test_Recover();
        }
    }
}

/** @brief Run wire-level host tests without a physical SPI adapter. */
int main(void)
{
    for (unsigned int i = 0; i < sizeof(payload); ++i) {
        payload[i] = (uint8_t)(i % 251U);
    }
    test_Bounds();
    test_Success();
    test_FvPage();
    test_Preflight();
    test_FvStatusChange();
    test_Faults();
    test_Timeouts();
    test_LostReplies(false);
    test_LostReplies(true);
    return 0;
}
