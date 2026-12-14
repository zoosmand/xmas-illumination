/*
 * Host-only full-sector evidence and recovery policy. No program operation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_repair.h"

#include <string.h>

typedef enum
{
    REPAIR_CAPTURE,
    REPAIR_READY,
    REPAIR_COMPARE,
    REPAIR_ERASE,
    REPAIR_RECOVER,
    REPAIR_VERIFY,
    REPAIR_FINISHED
} RepairStep_TypeDef;

static RepairStep_TypeDef step;
static ScenarioSlotChoice_TypeDef selection;
static W25Q64Transfer_TypeDef adapter;
static const uint8_t *saved;
static uint8_t sectors[2][SCENARIO_SLOT_SECTOR_SIZE];
static NorAudit_TypeDef finalAudit;
static W25Q64Frame_TypeDef frame;
static uint32_t startedMs;
static uint32_t frameMs;
static uint32_t offset;
static bool pending;
static unsigned int preflight;

_Static_assert(SCENARIO_SLOT_B_BASE == SCENARIO_SLOT_A_BASE + SCENARIO_SLOT_SECTOR_SIZE,
               "Snapshot requires adjacent sectors");
_Static_assert(SCENARIO_SLOT_SECTOR_SIZE % W25Q64_CHUNK_SIZE == 0U,
               "Snapshot reads must not cross sectors");

/** @brief Initialize one bounded, read-only snapshot pass. */
static void norRepair_ResetScan(uint32_t nowMs)
{
    startedMs = nowMs;
    offset = 0U;
    pending = false;
    preflight = 0U;
    W25Q64_InitProbe(nowMs);
}

void NorRepair_Start(ScenarioSlotChoice_TypeDef active, const uint8_t *image,
                     W25Q64Transfer_TypeDef transfer, uint32_t nowMs)
{
    selection = active;
    saved = image;
    adapter = transfer;
    step = REPAIR_CAPTURE;
    norRepair_ResetScan(nowMs);
}

const uint8_t *NorRepair_Backup(void)
{
    return sectors[selection == SCENARIO_SLOT_A ? 1 : 0];
}

/** @brief Require a canonical active record and only a missing or torn DONE on its peer. */
static bool norRepair_Eligible(void)
{
    static const uint8_t done[] = SCENARIO_SLOT_COMMIT_MAGIC;
    const uint8_t *active = sectors[selection == SCENARIO_SLOT_A ? 0 : 1];
    const uint8_t *peer = NorRepair_Backup();
    const uint8_t *marker = peer + SCENARIO_SLOT_COMMIT_OFFSET;
    if (memcmp(marker, done, SCENARIO_SLOT_COMMIT_SIZE) == 0) {
        return false;
    }
    for (unsigned int i = 0U; i < SCENARIO_SLOT_COMMIT_SIZE; ++i) {
        /* An interrupted 1-to-0 program cannot clear a bit DONE leaves set. */
        if ((marker[i] & done[i]) != done[i]) {
            return false;
        }
    }
    ScenarioSlot_TypeDef keep = ScenarioSlot_Validate(active, active + SCENARIO_SLOT_IMAGE_OFFSET,
                                                      active + SCENARIO_SLOT_COMMIT_OFFSET, 20U);
    /* Validate the would-be record without changing its stored marker or publishing it. */
    ScenarioSlot_TypeDef candidate = ScenarioSlot_Validate(peer, peer + SCENARIO_SLOT_IMAGE_OFFSET,
                                                           done, 20U);
    return keep.valid && candidate.valid && candidate.generation == keep.generation + 1U
           && memcmp(active + SCENARIO_SLOT_IMAGE_OFFSET, saved, SCENARIO_IMAGE_CAPACITY) == 0;
}

W25Q64Result_TypeDef NorRepair_Scan(uint32_t nowMs)
{
    if ((selection != SCENARIO_SLOT_A && selection != SCENARIO_SLOT_B)
        || (step != REPAIR_CAPTURE && step != REPAIR_COMPARE) || offset >= sizeof(sectors)) {
        return W25Q64_IO_ERROR;
    }
    if (nowMs - startedMs >= 15000U || (pending && nowMs - frameMs >= 100U)) {
        (void)adapter(NULL);
        return W25Q64_TIMEOUT;
    }
    if (preflight == 0U) {
        W25Q64Result_TypeDef result = W25Q64_ProcessProbe(nowMs, adapter);
        if (result != W25Q64_DONE) {
            return result;
        }
        ++preflight;
        return W25Q64_PENDING;
    }
    uint32_t pos = offset % SCENARIO_SLOT_SECTOR_SIZE;
    if (!pending) {
        if (preflight <= 2U) {
            frame.length = 2U;
            frame.bytes[0] = preflight == 1U ? 0x05U : 0x35U;
            frame.bytes[1] = 0xFFU;
        } else if (!W25Q64_PrepareRead(&frame, SCENARIO_SLOT_A_BASE + offset, W25Q64_CHUNK_SIZE)) {
            return W25Q64_IO_ERROR;
        }
        frameMs = nowMs;
        pending = true;
    }
    W25Q64Result_TypeDef result = adapter(&frame);
    if (result != W25Q64_DONE) {
        return result;
    }
    pending = false;
    if (preflight <= 2U) {
        /* FV: reject BUSY, WEL, BP, CMP or SUS; never change protection. */
        if ((frame.bytes[1] & (preflight == 1U ? 0x1FU : 0xC0U)) != 0U) {
            return W25Q64_IO_ERROR;
        }
        ++preflight;
        return W25Q64_PENDING;
    }
    uint8_t *snapshot = &sectors[offset / SCENARIO_SLOT_SECTOR_SIZE][pos];
    for (unsigned int i = 0U; i < W25Q64_CHUNK_SIZE; ++i) {
        uint8_t byte = frame.bytes[4U + i];
        bool reserved = (pos + i >= SCENARIO_SLOT_HEADER_SIZE && pos + i < SCENARIO_SLOT_IMAGE_OFFSET)
                        || pos + i >= SCENARIO_SLOT_COMMIT_OFFSET + SCENARIO_SLOT_COMMIT_SIZE;
        if ((reserved && byte != 0xFFU) || (step == REPAIR_COMPARE && byte != snapshot[i])) {
            return W25Q64_IO_ERROR;
        }
        if (step == REPAIR_CAPTURE) {
            snapshot[i] = byte;
        }
    }
    offset += W25Q64_CHUNK_SIZE;
    if (offset < sizeof(sectors)) {
        return W25Q64_PENDING;
    }
    if (!norRepair_Eligible()) {
        return W25Q64_IO_ERROR;
    }
    if (step == REPAIR_CAPTURE) {
        step = REPAIR_READY;
    }
    return W25Q64_DONE;
}

void NorRepair_Recheck(uint32_t nowMs)
{
    if (step != REPAIR_READY) {
        return;
    }
    step = REPAIR_COMPARE;
    norRepair_ResetScan(nowMs);
}

NorInstallResult_TypeDef NorRepair_Process(uint32_t nowMs)
{
    if (step == REPAIR_COMPARE) {
        W25Q64Result_TypeDef scan = NorRepair_Scan(nowMs);
        if (scan == W25Q64_PENDING) {
            return NOR_INSTALL_PENDING;
        }
        step = REPAIR_FINISHED;
        if (scan != W25Q64_DONE) {
            return NOR_INSTALL_FAILED;
        }
        bool keepA = selection == SCENARIO_SLOT_A;
        if (!NorWriter_StartErase(keepA ? NOR_WRITER_REPLACE_B_KEEP_A : NOR_WRITER_REPLACE_A_KEEP_B,
                                  keepA ? SCENARIO_SLOT_B_BASE : SCENARIO_SLOT_A_BASE, adapter, nowMs)) {
            return NOR_INSTALL_LOCKED;
        }
        step = REPAIR_ERASE;
    } else if (step == REPAIR_ERASE || step == REPAIR_RECOVER) {
        NorWriterResult_TypeDef status = NorWriter_Process(nowMs);
        if (status == NOR_WRITER_PENDING) {
            return NOR_INSTALL_PENDING;
        }
        if (step == REPAIR_RECOVER) {
            step = REPAIR_FINISHED;
            return status == NOR_WRITER_RESCAN_REQUIRED ? NOR_INSTALL_FAILED : NOR_INSTALL_LOCKED;
        }
        if (status == NOR_WRITER_VERIFIED) {
            NorAudit_Start(&finalAudit, selection, saved, nowMs);
            step = REPAIR_VERIFY;
        } else if (NorWriter_StartRecovery(nowMs)) {
            step = REPAIR_RECOVER;
        } else {
            return NOR_INSTALL_LOCKED;
        }
    } else if (step == REPAIR_VERIFY) {
        W25Q64Result_TypeDef status = NorAudit_Process(adapter, nowMs);
        if (status == W25Q64_PENDING) {
            return NOR_INSTALL_PENDING;
        }
        step = REPAIR_FINISHED;
        unsigned int keep = selection == SCENARIO_SLOT_A ? 0U : 1U;
        return status == W25Q64_DONE && !finalAudit.slots[1U - keep].valid
               && memcmp(finalAudit.headers[keep], sectors[keep], SCENARIO_SLOT_HEADER_SIZE) == 0
               ? NOR_INSTALL_VERIFIED : NOR_INSTALL_FAILED;
    } else {
        return NOR_INSTALL_LOCKED;
    }
    return NOR_INSTALL_PENDING;
}
