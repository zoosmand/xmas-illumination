/*
 * Read-only media checks for backup-gated NOR updates.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_audit.h"

#include <string.h>

#define NOR_AUDIT_FRAME_MS 100U
#define NOR_AUDIT_LIMIT_MS 15000U

_Static_assert(W25Q64_CHUNK_SIZE == 32U, "Audit requires 32-byte aligned reads");

typedef enum
{
    NOR_AUDIT_PROBE,
    NOR_AUDIT_STATUS,
    NOR_AUDIT_SUSPEND,
    NOR_AUDIT_READ
} NorAuditStep_TypeDef;

static NorAuditStep_TypeDef step;
static NorAudit_TypeDef *audit;
static ScenarioSlotChoice_TypeDef selection;
static const uint8_t *saved;
static W25Q64Frame_TypeDef frame;
static uint8_t image[SCENARIO_IMAGE_CAPACITY];
static uint8_t commit[SCENARIO_SLOT_COMMIT_SIZE];
static uint32_t startedMs;
static uint32_t frameMs;
static uint32_t offset;
static unsigned int slot;
static bool pending;
static bool blank;

void NorAudit_Start(NorAudit_TypeDef *output, ScenarioSlotChoice_TypeDef expected,
                    const uint8_t *backup, uint32_t nowMs)
{
    audit = output;
    memset(audit, 0, sizeof(*audit));
    selection = expected;
    saved = backup;
    startedMs = nowMs;
    pending = false;
    slot = 0U;
    offset = 0U;
    blank = true;
    step = NOR_AUDIT_PROBE;
    W25Q64_InitProbe(nowMs);
}

/** @brief Admit only canonical records or erased space, including reserved bytes. */
static bool norAudit_Consume(void)
{
    for (unsigned int i = 0U; i < W25Q64_CHUNK_SIZE; ++i) {
        uint32_t pos = offset + i;
        uint8_t byte = frame.bytes[4U + i];
        blank = blank && byte == 0xFFU;
        if (pos < SCENARIO_SLOT_HEADER_SIZE) {
            audit->headers[slot][pos] = byte;
        } else if (pos >= SCENARIO_SLOT_IMAGE_OFFSET && pos < SCENARIO_SLOT_COMMIT_OFFSET) {
            image[pos - SCENARIO_SLOT_IMAGE_OFFSET] = byte;
        } else if (pos >= SCENARIO_SLOT_COMMIT_OFFSET
                   && pos < SCENARIO_SLOT_COMMIT_OFFSET + sizeof(commit)) {
            commit[pos - SCENARIO_SLOT_COMMIT_OFFSET] = byte;
        } else if (byte != 0xFFU) {
            return false;
        }
    }
    return true;
}

W25Q64Result_TypeDef NorAudit_Process(W25Q64Transfer_TypeDef transfer, uint32_t nowMs)
{
    if (nowMs - startedMs >= NOR_AUDIT_LIMIT_MS
        || (pending && nowMs - frameMs >= NOR_AUDIT_FRAME_MS)) {
        (void)transfer(NULL);
        return W25Q64_TIMEOUT;
    }
    if (step == NOR_AUDIT_PROBE) {
        W25Q64Result_TypeDef result = W25Q64_ProcessProbe(nowMs, transfer);
        if (result != W25Q64_DONE) {
            return result;
        }
        step = NOR_AUDIT_STATUS;
        return W25Q64_PENDING;
    }
    if (!pending) {
        frameMs = nowMs;
        if (step == NOR_AUDIT_READ) {
            uint32_t base = slot == 0U ? SCENARIO_SLOT_A_BASE : SCENARIO_SLOT_B_BASE;
            if (!W25Q64_PrepareRead(&frame, base + offset, W25Q64_CHUNK_SIZE)) {
                return W25Q64_IO_ERROR;
            }
        } else {
            frame.length = 2U;
            frame.bytes[0] = step == NOR_AUDIT_STATUS ? 0x05U : 0x35U;
            frame.bytes[1] = 0xFFU;
        }
        pending = true;
    }
    W25Q64Result_TypeDef result = transfer(&frame);
    if (result != W25Q64_DONE) {
        return result;
    }
    pending = false;
    if (step != NOR_AUDIT_READ) {
        if ((frame.bytes[1] & (step == NOR_AUDIT_STATUS ? 3U : 0x80U)) != 0U) {
            return W25Q64_IO_ERROR;
        }
        step = step == NOR_AUDIT_STATUS ? NOR_AUDIT_SUSPEND : NOR_AUDIT_READ;
        return W25Q64_PENDING;
    }
    if (!norAudit_Consume()) {
        return W25Q64_IO_ERROR;
    }
    offset += W25Q64_CHUNK_SIZE;
    if (offset < SCENARIO_SLOT_SECTOR_SIZE) {
        return W25Q64_PENDING;
    }
    if (!blank) {
        audit->slots[slot] = ScenarioSlot_Validate(audit->headers[slot], image, commit, 20U);
        bool active = selection == (slot == 0U ? SCENARIO_SLOT_A : SCENARIO_SLOT_B);
        if (!audit->slots[slot].valid || (active && memcmp(saved, image, sizeof(image)) != 0)) {
            return W25Q64_IO_ERROR;
        }
    }
    if (++slot < 2U) {
        offset = 0U;
        blank = true;
        return W25Q64_PENDING;
    }
    ScenarioSlotChoice_TypeDef choice = ScenarioSlot_Select(audit->slots[0], audit->slots[1]);
    return choice != SCENARIO_SLOT_AMBIGUOUS_A && choice == selection
           ? W25Q64_DONE : W25Q64_IO_ERROR;
}
