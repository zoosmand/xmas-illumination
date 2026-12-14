/*
 * Inactive-slot W25Q64FV operations, separate from the read-only loader.
 * Requires the two-register FV profile in docs/nor-writer.md. The caller
 * must establish the part independently; EF 40 17 alone is insufficient.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_WRITER_H
#define XMAS_NOR_WRITER_H

#include "w25q64.h"

/* A trusted owner grants exactly one operation after resolving both slots.
 * Neither a fallback playback choice nor an ambiguous pair is a grant. */
typedef enum
{
    NOR_WRITER_NO_GRANT = 0,
    /* Deliberately disjoint from all ScenarioSlotChoice_TypeDef values. */
    NOR_WRITER_REPLACE_B_KEEP_A = 0x51,
    NOR_WRITER_REPLACE_A_KEEP_B = 0x62,
    NOR_WRITER_PROVISION_EMPTY_A = 0x73
} NorWriterGrant_TypeDef;

typedef enum
{
    NOR_WRITER_IDLE = 0,
    NOR_WRITER_PENDING,
    NOR_WRITER_VERIFIED,
    NOR_WRITER_RESCAN_REQUIRED,
    NOR_WRITER_IO_ERROR,
    NOR_WRITER_TIMEOUT,
    NOR_WRITER_WRONG_ID,
    NOR_WRITER_PROTECTED,
    NOR_WRITER_SUSPENDED,
    NOR_WRITER_LATCH_ERROR,
    NOR_WRITER_NOT_ERASED,
    NOR_WRITER_VERIFY_ERROR
} NorWriterResult_TypeDef;

/**
 * @brief Start one aligned 4 KiB inactive-sector erase, application task only.
 * @param grant Explicit replacement grant (not first provisioning).
 * @param address Absolute target sector base.
 * @param adapter Exclusive mutation-capable transport, retained through recovery.
 * @param nowMs Current millisecond tick.
 * @retval false Invalid request or writer not available; no state change.
 */
bool NorWriter_StartErase(NorWriterGrant_TypeDef grant, uint32_t address,
                          W25Q64Transfer_TypeDef adapter, uint32_t nowMs);

/**
 * @brief Program an erased range, splitting at page and frame boundaries.
 * @param grant Explicit permission for one inactive slot or verified first install.
 * @param address Absolute first byte within the granted sector.
 * @param data Caller-owned immutable bytes, retained while pending.
 * @param size Nonzero byte count, wholly within that sector.
 * @param adapter Exclusive mutation-capable transport, retained through recovery.
 * @param nowMs Current millisecond tick.
 * @retval false Invalid request or writer not available; no state change.
 */
bool NorWriter_StartProgram(NorWriterGrant_TypeDef grant, uint32_t address,
                            const uint8_t *data, uint32_t size,
                            W25Q64Transfer_TypeDef adapter, uint32_t nowMs);

/**
 * @brief Advance at most one transport step. Never replay a failed command.
 * @param nowMs Current millisecond tick, wrap permitted.
 * @retval Latched result. On any failure keep exclusive ownership until recovery.
 */
NorWriterResult_TypeDef NorWriter_Process(uint32_t nowMs);

/**
 * @brief Start bounded idle/latch recovery after a failure, never an update retry.
 * @param nowMs Current millisecond tick.
 * @retval true Recovery started. RESCAN_REQUIRED means idle, not operation success.
 */
bool NorWriter_StartRecovery(uint32_t nowMs);

#endif
