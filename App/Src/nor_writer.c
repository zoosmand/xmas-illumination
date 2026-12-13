/*
 * Cooperative inactive-slot erase and programming. Not linked in read-only builds.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_writer.h"
#include "scenario_slot.h"

#include <string.h>

#define NOR_WRITER_PAGE_SIZE       256U
#define NOR_WRITER_FRAME_MS        100U
#define NOR_WRITER_PROGRAM_MS       10U
#define NOR_WRITER_ERASE_MS        500U
#define NOR_WRITER_OPERATION_MS  60000U
#define NOR_WRITER_RECOVERY_MS    1000U

#define NOR_WRITER_BUSY 0x01U
#define NOR_WRITER_WEL  0x02U
#define NOR_WRITER_BP   0x1CU
#define NOR_WRITER_CMP  0x40U
#define NOR_WRITER_SUS  0x80U
#define NOR_WRITER_WPS  0x04U

_Static_assert(SCENARIO_SLOT_B_BASE + SCENARIO_SLOT_SECTOR_SIZE == W25Q64_CAPACITY,
               "Expected top two W25Q64 sectors");
_Static_assert(SCENARIO_SLOT_A_BASE + SCENARIO_SLOT_SECTOR_SIZE == SCENARIO_SLOT_B_BASE,
               "Slots must be independent adjacent sectors");

typedef enum
{
    NOR_WRITER_WAIT_IDLE,
    NOR_WRITER_IDENTIFY,
    NOR_WRITER_CHECK_SR2,
    NOR_WRITER_CHECK_SR3,
    NOR_WRITER_CHECK_ERASED,
    NOR_WRITER_ENABLE,
    NOR_WRITER_CHECK_WEL,
    NOR_WRITER_MUTATE,
    NOR_WRITER_WAIT_COMPLETE,
    NOR_WRITER_CHECK_SUSPEND,
    NOR_WRITER_VERIFY,
    NOR_WRITER_FINAL_ID,
    NOR_WRITER_DISABLE,
    NOR_WRITER_CHECK_DISABLED
} NorWriterStep_TypeDef;

static W25Q64Frame_TypeDef frame;
static W25Q64Transfer_TypeDef transfer;
static NorWriterStep_TypeDef step;
static NorWriterResult_TypeDef result;
static const uint8_t *source;
static uint32_t base;
static uint32_t length;
static uint32_t offset;
static uint32_t startedMs;
static uint32_t frameMs;
static uint32_t waitMs;
static uint32_t pollMs;
static uint8_t chunk;
static bool erase;
static bool recovering;
static bool inFlight;
static bool deferPoll;
static bool latched;

/**
 * @brief Begin an exclusive operation or recovery with no pending frame.
 * @param nowMs Current millisecond tick.
 * @param recovery True to check quiescence rather than start a new mutation.
 */
static void norWriter_Begin(uint32_t nowMs, bool recovery)
{
    recovering = recovery;
    inFlight = false;
    deferPoll = false;
    startedMs = nowMs;
    waitMs = nowMs;
    offset = 0U;
    step = NOR_WRITER_WAIT_IDLE;
    result = NOR_WRITER_PENDING;
}

/**
 * @brief Validate the complete operation before touching the transport.
 * @param grant Permission supplied by the maintenance owner.
 * @param address Absolute first flash byte.
 * @param data Borrowed source or NULL for a full sector erase.
 * @param size Total affected bytes.
 * @param adapter Exclusive transport, including synchronous abort.
 * @param nowMs Current millisecond tick.
 * @retval true The request was accepted without starting bus traffic.
 */
static bool norWriter_Start(NorWriterGrant_TypeDef grant, uint32_t address,
                            const uint8_t *data, uint32_t size,
                            W25Q64Transfer_TypeDef adapter, uint32_t nowMs)
{
    if (adapter == NULL || size == 0U || size > SCENARIO_SLOT_SECTOR_SIZE
        || (result != NOR_WRITER_IDLE && result != NOR_WRITER_VERIFIED
            && result != NOR_WRITER_RESCAN_REQUIRED)) {
        return false;
    }
    uint32_t target;
    switch (grant) {
    case NOR_WRITER_REPLACE_B_KEEP_A:
        target = SCENARIO_SLOT_B_BASE;
        break;
    case NOR_WRITER_PROVISION_EMPTY_A:
        if (data == NULL) {
            return false;
        }
        /* fall through */
    case NOR_WRITER_REPLACE_A_KEEP_B:
        target = SCENARIO_SLOT_A_BASE;
        break;
    default:
        return false;
    }
    if (address < target || address - target > SCENARIO_SLOT_SECTOR_SIZE - size) {
        return false;
    }
    base = address;
    length = size;
    source = data;
    erase = data == NULL;
    transfer = adapter;
    norWriter_Begin(nowMs, false);
    return true;
}

bool NorWriter_StartErase(NorWriterGrant_TypeDef grant, uint32_t address,
                          W25Q64Transfer_TypeDef adapter, uint32_t nowMs)
{
    return norWriter_Start(grant, address, NULL, SCENARIO_SLOT_SECTOR_SIZE, adapter, nowMs);
}

bool NorWriter_StartProgram(NorWriterGrant_TypeDef grant, uint32_t address,
                            const uint8_t *data, uint32_t size,
                            W25Q64Transfer_TypeDef adapter, uint32_t nowMs)
{
    return data != NULL && norWriter_Start(grant, address, data, size, adapter, nowMs);
}

bool NorWriter_StartRecovery(uint32_t nowMs)
{
    if (result == NOR_WRITER_IDLE || result == NOR_WRITER_PENDING
        || result == NOR_WRITER_VERIFIED || result == NOR_WRITER_RESCAN_REQUIRED) {
        return false;
    }
    norWriter_Begin(nowMs, true);
    return true;
}

/** @brief Construct a fresh frame once. RX overwrites TX in place. */
static void norWriter_Prepare(void)
{
    static const uint8_t commands[] = {
        [NOR_WRITER_WAIT_IDLE] = 0x05U,
        [NOR_WRITER_IDENTIFY] = 0x9FU,
        [NOR_WRITER_CHECK_SR2] = 0x35U,
        [NOR_WRITER_CHECK_SR3] = 0x15U,
        [NOR_WRITER_ENABLE] = 0x06U,
        [NOR_WRITER_CHECK_WEL] = 0x05U,
        [NOR_WRITER_WAIT_COMPLETE] = 0x05U,
        [NOR_WRITER_CHECK_SUSPEND] = 0x35U,
        [NOR_WRITER_FINAL_ID] = 0x9FU,
        [NOR_WRITER_DISABLE] = 0x04U,
        [NOR_WRITER_CHECK_DISABLED] = 0x05U
    };
    if (step == NOR_WRITER_CHECK_ERASED || step == NOR_WRITER_VERIFY
        || step == NOR_WRITER_MUTATE) {
        uint32_t address = base + offset;
        uint32_t count = NOR_WRITER_PAGE_SIZE - (address % NOR_WRITER_PAGE_SIZE);
        if (count > W25Q64_CHUNK_SIZE) {
            count = W25Q64_CHUNK_SIZE;
        }
        if (count > length - offset) {
            count = length - offset;
        }
        chunk = (uint8_t)count;
        if (!W25Q64_PrepareRead(&frame, address, count)) {
            result = NOR_WRITER_IO_ERROR;
            return;
        }
        if (step == NOR_WRITER_MUTATE) {
            if (erase) {
                frame.bytes[0] = 0x20U;
                frame.length = 4U;
            } else {
                frame.bytes[0] = 0x02U;
                memcpy(&frame.bytes[4], source + offset, count);
            }
        }
        return;
    }
    frame.bytes[0] = commands[step];
    memset(&frame.bytes[1], 0xFF, 3U);
    frame.length = 2U;
    if (step == NOR_WRITER_IDENTIFY || step == NOR_WRITER_FINAL_ID) {
        frame.length = 4U;
    } else if (step == NOR_WRITER_ENABLE || step == NOR_WRITER_DISABLE) {
        frame.length = 1U;
    }
}

/**
 * @brief Consume a completed response or advance after command CS release.
 * @param nowMs Tick observed on completion.
 */
static void norWriter_Complete(uint32_t nowMs)
{
    uint8_t status = frame.bytes[1];
    switch (step) {
    case NOR_WRITER_WAIT_IDLE:
    case NOR_WRITER_WAIT_COMPLETE:
        if ((status & NOR_WRITER_BUSY) != 0U) {
            pollMs = nowMs;
            deferPoll = true;
            break;
        }
        latched = (status & NOR_WRITER_WEL) != 0U;
        if (latched && !recovering) {
            result = NOR_WRITER_LATCH_ERROR;
        } else if (!recovering && (status & NOR_WRITER_BP) != 0U) {
            result = NOR_WRITER_PROTECTED;
        } else {
            step = step == NOR_WRITER_WAIT_IDLE ? NOR_WRITER_IDENTIFY : NOR_WRITER_CHECK_SUSPEND;
        }
        break;
    case NOR_WRITER_IDENTIFY:
    case NOR_WRITER_FINAL_ID:
        if (memcmp(&frame.bytes[1], "\xEF\x40\x17", 3U) != 0) {
            result = NOR_WRITER_WRONG_ID;
        } else if (step == NOR_WRITER_FINAL_ID) {
            result = NOR_WRITER_VERIFIED;
        } else {
            step = NOR_WRITER_CHECK_SR2;
        }
        break;
    case NOR_WRITER_CHECK_SR2:
    case NOR_WRITER_CHECK_SUSPEND:
        if ((status & NOR_WRITER_SUS) != 0U) {
            result = NOR_WRITER_SUSPENDED;
        } else if (recovering) {
            step = latched ? NOR_WRITER_DISABLE : NOR_WRITER_CHECK_DISABLED;
        } else if ((status & NOR_WRITER_CMP) != 0U) {
            result = NOR_WRITER_PROTECTED;
        } else {
            step = step == NOR_WRITER_CHECK_SR2 ? NOR_WRITER_CHECK_SR3 : NOR_WRITER_VERIFY;
        }
        break;
    case NOR_WRITER_CHECK_SR3:
        /* Refuse individual-lock mode rather than assume any sector is unlocked. */
        if ((status & NOR_WRITER_WPS) != 0U) {
            result = NOR_WRITER_PROTECTED;
        } else {
            step = erase ? NOR_WRITER_ENABLE : NOR_WRITER_CHECK_ERASED;
        }
        break;
    case NOR_WRITER_CHECK_ERASED:
    case NOR_WRITER_VERIFY:
        for (uint32_t i = 0U; i < chunk; ++i) {
            bool blank = erase || step == NOR_WRITER_CHECK_ERASED;
            uint8_t expected = blank ? 0xFFU : source[offset + i];
            if (frame.bytes[4U + i] != expected) {
                result = step == NOR_WRITER_CHECK_ERASED ? NOR_WRITER_NOT_ERASED
                                                        : NOR_WRITER_VERIFY_ERROR;
                return;
            }
        }
        offset += chunk;
        if (step == NOR_WRITER_CHECK_ERASED) {
            if (offset == length) {
                offset = 0U;
                step = NOR_WRITER_ENABLE;
            }
        } else if (offset == length) {
            step = NOR_WRITER_FINAL_ID;
        } else if (!erase) {
            step = NOR_WRITER_ENABLE;
        }
        break;
    case NOR_WRITER_ENABLE:
        step = NOR_WRITER_CHECK_WEL;
        break;
    case NOR_WRITER_CHECK_WEL:
        if ((status & (NOR_WRITER_BUSY | NOR_WRITER_WEL | NOR_WRITER_BP)) != NOR_WRITER_WEL) {
            result = NOR_WRITER_LATCH_ERROR;
        } else {
            step = NOR_WRITER_MUTATE;
        }
        break;
    case NOR_WRITER_MUTATE:
        waitMs = nowMs;
        step = NOR_WRITER_WAIT_COMPLETE;
        break;
    case NOR_WRITER_DISABLE:
        step = NOR_WRITER_CHECK_DISABLED;
        break;
    case NOR_WRITER_CHECK_DISABLED:
        result = (status & (NOR_WRITER_BUSY | NOR_WRITER_WEL)) == 0U
                 ? NOR_WRITER_RESCAN_REQUIRED : NOR_WRITER_LATCH_ERROR;
        break;
    }
}

NorWriterResult_TypeDef NorWriter_Process(uint32_t nowMs)
{
    if (result != NOR_WRITER_PENDING) {
        return result;
    }
    uint32_t limit = recovering ? NOR_WRITER_RECOVERY_MS : NOR_WRITER_OPERATION_MS;
    uint32_t busyLimit = step == NOR_WRITER_WAIT_COMPLETE && !erase
                         ? NOR_WRITER_PROGRAM_MS : NOR_WRITER_ERASE_MS;
    if (nowMs - startedMs >= limit || (inFlight && nowMs - frameMs >= NOR_WRITER_FRAME_MS)
        || ((step == NOR_WRITER_WAIT_IDLE || step == NOR_WRITER_WAIT_COMPLETE)
            && nowMs - waitMs >= busyLimit)) {
        if (inFlight) {
            (void)transfer(NULL);
        }
        result = NOR_WRITER_TIMEOUT;
    } else if (!deferPoll || nowMs != pollMs) {
        deferPoll = false;
        if (!inFlight) {
            norWriter_Prepare();
            if (result != NOR_WRITER_PENDING) {
                return result;
            }
            frameMs = nowMs;
            inFlight = true;
        }
        W25Q64Result_TypeDef status = transfer(&frame);
        if (status != W25Q64_PENDING) {
            inFlight = false;
            if (status == W25Q64_DONE) {
                norWriter_Complete(nowMs);
            } else {
                result = status == W25Q64_TIMEOUT ? NOR_WRITER_TIMEOUT : NOR_WRITER_IO_ERROR;
            }
        }
    }
    return result;
}
