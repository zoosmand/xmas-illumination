/*
 * Commit-last scenario installation under exclusive maintenance ownership.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_install.h"

#include <string.h>

#define NOR_INSTALL_FRAME_MS 100U

typedef enum
{
    NOR_INSTALL_AUDIT,
    NOR_INSTALL_ERASE,
    NOR_INSTALL_HEADER,
    NOR_INSTALL_IMAGE,
    NOR_INSTALL_CHECK_STAGE,
    NOR_INSTALL_COMMIT,
    NOR_INSTALL_CHECK_COMMIT,
    NOR_INSTALL_RECOVER
} NorInstallStep_TypeDef;

static NorInstallStep_TypeDef step;
static NorInstallResult_TypeDef result;
static const NorAudit_TypeDef *before;
static NorAudit_TypeDef current;
static const uint8_t *image;
static W25Q64Transfer_TypeDef transfer;
static W25Q64Frame_TypeDef frame;
static NorWriterGrant_TypeDef grant;
static uint8_t header[SCENARIO_SLOT_HEADER_SIZE];
static const uint8_t marker[] = SCENARIO_SLOT_COMMIT_MAGIC;
_Static_assert(sizeof(marker) == SCENARIO_SLOT_COMMIT_SIZE + 1U, "Exclude the string terminator");
static uint32_t base;
static uint32_t offset;
static uint32_t frameMs;
static bool pending;

_Static_assert(SCENARIO_SLOT_IMAGE_OFFSET + SCENARIO_IMAGE_CAPACITY == SCENARIO_SLOT_COMMIT_OFFSET,
               "The payload must stop at the separate commit page");
_Static_assert(SCENARIO_SLOT_COMMIT_OFFSET % W25Q64_CHUNK_SIZE == 0U, "Aligned commit read");

/** @brief Serialize an unsigned metadata word, least significant byte first. */
static void norInstall_Write32(uint8_t *bytes, uint32_t value)
{
    for (unsigned int i = 0U; i < 4U; ++i) {
        bytes[i] = (uint8_t)(value >> (8U * i));
    }
}

void NorInstall_Start(const NorAudit_TypeDef *previous, const uint8_t *backup,
                      const uint8_t *source, W25Q64Transfer_TypeDef adapter, uint32_t nowMs)
{
    before = previous;
    image = source;
    transfer = adapter;
    pending = false;
    step = NOR_INSTALL_AUDIT;
    result = NOR_INSTALL_PENDING;
    ScenarioSlotChoice_TypeDef active = ScenarioSlot_Select(before->slots[0], before->slots[1]);
    uint32_t generation = 0U;
    if (active == SCENARIO_SLOT_A) {
        base = SCENARIO_SLOT_B_BASE;
        grant = NOR_WRITER_REPLACE_B_KEEP_A;
        generation = before->slots[0].generation + 1U;
    } else if (active == SCENARIO_SLOT_B) {
        base = SCENARIO_SLOT_A_BASE;
        grant = NOR_WRITER_REPLACE_A_KEEP_B;
        generation = before->slots[1].generation + 1U;
    } else if (active == SCENARIO_SLOT_FALLBACK) {
        base = SCENARIO_SLOT_A_BASE;
        grant = NOR_WRITER_PROVISION_EMPTY_A;
    } else {
        result = NOR_INSTALL_FAILED;
        return;
    }
    memcpy(header, "XNOR\x01\x00\x00\x02", 8U);
    norInstall_Write32(header + 8, generation);
    norInstall_Write32(header + 12, ~generation);
    norInstall_Write32(header + 16, ScenarioImage_CalculateCrc32(image, SCENARIO_IMAGE_CAPACITY));
    norInstall_Write32(header + 20, ScenarioImage_CalculateCrc32(header, 20U));
    if (!ScenarioSlot_Validate(header, image, marker, 20U).valid) {
        result = NOR_INSTALL_FAILED;
        return;
    }
    NorAudit_Start(&current, active, backup, nowMs);
}

/** @brief Issue only fixed, disjoint ranges. Commit is reachable only after readback. */
static void norInstall_Begin(NorInstallStep_TypeDef next, uint32_t nowMs)
{
    bool accepted;
    step = next;
    switch (step) {
    case NOR_INSTALL_ERASE:
        accepted = NorWriter_StartErase(grant, base, transfer, nowMs);
        break;
    case NOR_INSTALL_HEADER:
        accepted = NorWriter_StartProgram(grant, base, header, sizeof(header), transfer, nowMs);
        break;
    case NOR_INSTALL_IMAGE:
        accepted = NorWriter_StartProgram(grant, base + SCENARIO_SLOT_IMAGE_OFFSET,
                                          image, SCENARIO_IMAGE_CAPACITY, transfer, nowMs);
        break;
    case NOR_INSTALL_COMMIT:
        accepted = NorWriter_StartProgram(grant, base + SCENARIO_SLOT_COMMIT_OFFSET,
                                          marker, SCENARIO_SLOT_COMMIT_SIZE, transfer, nowMs);
        break;
    default:
        accepted = false;
        break;
    }
    if (!accepted) {
        result = NOR_INSTALL_LOCKED;
    }
}

/** @brief Compare fresh reads through the commit page, including erased gaps. */
static void norInstall_Check(uint32_t nowMs)
{
    if (!pending) {
        if (!W25Q64_PrepareRead(&frame, base + offset, W25Q64_CHUNK_SIZE)) {
            result = NOR_INSTALL_FAILED;
            return;
        }
        frameMs = nowMs;
        pending = true;
    }
    if (nowMs - frameMs >= NOR_INSTALL_FRAME_MS) {
        (void)transfer(NULL);
        result = NOR_INSTALL_FAILED;
        return;
    }
    W25Q64Result_TypeDef status = transfer(&frame);
    if (status == W25Q64_PENDING) {
        return;
    }
    pending = false;
    if (status != W25Q64_DONE) {
        result = NOR_INSTALL_FAILED;
        return;
    }
    for (unsigned int i = 0U; i < W25Q64_CHUNK_SIZE; ++i) {
        uint32_t pos = offset + i;
        uint8_t expected = 0xFFU;
        if (pos < sizeof(header)) {
            expected = header[pos];
        } else if (pos >= SCENARIO_SLOT_IMAGE_OFFSET && pos < SCENARIO_SLOT_COMMIT_OFFSET) {
            expected = image[pos - SCENARIO_SLOT_IMAGE_OFFSET];
        } else if (step == NOR_INSTALL_CHECK_COMMIT && pos >= SCENARIO_SLOT_COMMIT_OFFSET
                   && pos < SCENARIO_SLOT_COMMIT_OFFSET + SCENARIO_SLOT_COMMIT_SIZE) {
            expected = marker[pos - SCENARIO_SLOT_COMMIT_OFFSET];
        }
        if (frame.bytes[4U + i] != expected) {
            result = NOR_INSTALL_FAILED;
            return;
        }
    }
    offset += W25Q64_CHUNK_SIZE;
    if (offset > SCENARIO_SLOT_COMMIT_OFFSET) {
        if (!ScenarioSlot_Validate(header, image, marker, 20U).valid) {
            result = NOR_INSTALL_FAILED;
        } else if (step == NOR_INSTALL_CHECK_STAGE) {
            norInstall_Begin(NOR_INSTALL_COMMIT, nowMs);
        } else {
            result = NOR_INSTALL_VERIFIED;
        }
    }
}

NorInstallResult_TypeDef NorInstall_Process(uint32_t nowMs)
{
    if (result != NOR_INSTALL_PENDING) {
        return result;
    }
    if (step == NOR_INSTALL_AUDIT) {
        W25Q64Result_TypeDef status = NorAudit_Process(transfer, nowMs);
        if (status != W25Q64_PENDING) {
            if (status != W25Q64_DONE
                || memcmp(current.headers, before->headers, sizeof(current.headers)) != 0) {
                result = NOR_INSTALL_FAILED;
            } else {
                norInstall_Begin(grant == NOR_WRITER_PROVISION_EMPTY_A
                                 ? NOR_INSTALL_HEADER : NOR_INSTALL_ERASE, nowMs);
            }
        }
    } else if (step == NOR_INSTALL_CHECK_STAGE || step == NOR_INSTALL_CHECK_COMMIT) {
        norInstall_Check(nowMs);
    } else {
        NorWriterResult_TypeDef status = NorWriter_Process(nowMs);
        if (status == NOR_WRITER_PENDING) {
            return result;
        }
        if (step == NOR_INSTALL_RECOVER) {
            result = status == NOR_WRITER_RESCAN_REQUIRED ? NOR_INSTALL_FAILED : NOR_INSTALL_LOCKED;
        } else if (status != NOR_WRITER_VERIFIED) {
            if (NorWriter_StartRecovery(nowMs)) {
                step = NOR_INSTALL_RECOVER;
            } else {
                result = NOR_INSTALL_LOCKED;
            }
        } else if (step == NOR_INSTALL_ERASE) {
            norInstall_Begin(NOR_INSTALL_HEADER, nowMs);
        } else if (step == NOR_INSTALL_HEADER) {
            norInstall_Begin(NOR_INSTALL_IMAGE, nowMs);
        } else {
            offset = 0U;
            step = step == NOR_INSTALL_IMAGE ? NOR_INSTALL_CHECK_STAGE : NOR_INSTALL_CHECK_COMMIT;
        }
    }
    return result;
}
