/*
 * Read-only media checks for backup-gated NOR updates.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_AUDIT_H
#define XMAS_NOR_AUDIT_H

#include "nor_writer.h"
#include "scenario_slot.h"

/**
 * @brief Two independently validated sector identities; invalid means fully erased
 *        only when the complete audit succeeded.
 * @param slots Validity and generation, A then B.
 * @param headers Serialized headers including payload and metadata CRCs.
 */
typedef struct
{
    ScenarioSlot_TypeDef slots[2];
    uint8_t headers[2][SCENARIO_SLOT_HEADER_SIZE];
} NorAudit_TypeDef;

/**
 * @brief Start one exclusive media scan. Caller retains all buffers until done.
 * @param output Destination, valid only on success.
 * @param expected Boot selection, excluding ambiguous media.
 * @param backup Exact logical image, all FF for first provisioning.
 * @param nowMs Current millisecond tick.
 */
void NorAudit_Start(NorAudit_TypeDef *output, ScenarioSlotChoice_TypeDef expected,
                    const uint8_t *backup, uint32_t nowMs);

/**
 * @brief Advance one read step, application task only.
 * @param transfer Exclusive resettable transport.
 * @param nowMs Current millisecond tick.
 * @retval DONE only for two erased sectors or a matching, unambiguous active
 *         image with a fully valid or erased peer. Errors never permit writing.
 */
W25Q64Result_TypeDef NorAudit_Process(W25Q64Transfer_TypeDef transfer, uint32_t nowMs);

#endif
