/*
 * Address-free, read-only model of one redundant library show.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_BANK_H
#define XMAS_SHOW_BANK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SHOW_BANK_SHOW_COUNT  8U  /* Logical shows, each with A and B. */
#define SHOW_BANK_SIZE        8192U
#define SHOW_BANK_CHUNK       32U
#define SHOW_BANK_TIMEOUT_MS  15000U

typedef enum {
    SHOW_BANK_A = 0,
    SHOW_BANK_B = 1
} ShowBankSide_TypeDef;

typedef enum {
    SHOW_BANK_UNKNOWN = 0, /* No complete observation; never treat as blank. */
    SHOW_BANK_BLANK,
    SHOW_BANK_ORPHAN,
    SHOW_BANK_INVALID,
    SHOW_BANK_INCOMPLETE,
    SHOW_BANK_COMMITTED
} ShowBankState_TypeDef;

/**
 * @brief Classification only. Neither a playback ticket nor a mutation grant.
 * @param show Logical ID 1..8 supplied by the owner, not inferred from media.
 * @param side Expected A or B within that show.
 * @param state Result of an independent scan.
 * @param generation Valid only for committed and incomplete records.
 * @param imageCrc Full-sector CRC for the same two states.
 * @param length Validated packed image length in bytes for those states.
 * @param count Validated entry count for those states.
 */
typedef struct {
    uint8_t show;
    ShowBankSide_TypeDef side;
    ShowBankState_TypeDef state;
    uint32_t generation;
    uint32_t imageCrc;
    uint16_t length;
    uint8_t count;
} ShowBankRecord_TypeDef;

typedef enum {
    SHOW_BANK_UNRESOLVED = 0,
    SHOW_BANK_EMPTY,
    SHOW_BANK_NO_VALID,
    SHOW_BANK_SELECT_A,
    SHOW_BANK_SELECT_B,
    SHOW_BANK_AMBIGUOUS_A
} ShowBankChoice_TypeDef;

/**
 * @brief Begin a single task-owned scan. No physical addresses or SPI access.
 * @param show Logical ID 1..8.
 * @param side Expected side.
 * @param nowMs Monotonic millisecond tick, wrap permitted.
 * @retval Nonzero local scan ticket, or zero on busy, invalid ID or exhaustion.
 */
uint32_t ShowBank_Begin(uint8_t show, ShowBankSide_TypeDef side, uint32_t nowMs);

/**
 * @brief Consume one ordered chunk per pass. Abort on any read failure.
 * @param ticket Current scan ticket.
 * @param offset Bank-relative offset starting at 0, never an address.
 * @param bytes Borrowed bytes, valid only during the call.
 * @param length Exactly SHOW_BANK_CHUNK bytes.
 * @param nowMs Current millisecond tick.
 * @retval false on stale ticket or failed scan. A malformed current feed cancels it.
 */
bool ShowBank_Feed(uint32_t ticket, size_t offset, const uint8_t *bytes,
                   size_t length, uint32_t nowMs);

/**
 * @brief After all chunks, advance verification once per application pass.
 * @param ticket Current scan ticket.
 * @param nowMs Current millisecond tick.
 * @param record Required output. Cleared to UNKNOWN until classification succeeds.
 * @retval false while pending, true on completion including UNKNOWN on errors.
 */
bool ShowBank_Process(uint32_t ticket, uint32_t nowMs, ShowBankRecord_TypeDef *record);

/** @brief Abandon a pending scan on read error, ownership loss or timeout.
 * @param ticket Ticket to retire. Stale tickets cannot cancel another scan.
 */
void ShowBank_Cancel(uint32_t ticket);

/** @brief Order two complete records from the same exclusive scan session.
 * @param show Expected logical ID 1..8.
 * @param a Observation for A, or NULL if unreadable.
 * @param b Observation for B, or NULL if unreadable.
 * @retval Playback classification only. UNKNOWN input gives UNRESOLVED.
 */
ShowBankChoice_TypeDef ShowBank_Select(uint8_t show, const ShowBankRecord_TypeDef *a,
                                      const ShowBankRecord_TypeDef *b);

#endif
