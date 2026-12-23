/* Read-only, single-owner show discovery and playback.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_LIBRARY_H
#define XMAS_SHOW_LIBRARY_H

#include "scenario_player.h"
#include "show_bank.h"

#define SHOW_LIBRARY_TRANSITION_MS 1000U

typedef enum {
    SHOW_LIBRARY_IDLE = 0,
    SHOW_LIBRARY_SCANNING,
    SHOW_LIBRARY_VERIFYING,
    SHOW_LIBRARY_SWITCHING,
    SHOW_LIBRARY_LISTED,
    SHOW_LIBRARY_REJECTED,
    SHOW_LIBRARY_STARTED,
    SHOW_LIBRARY_PAUSED,
    SHOW_LIBRARY_FAULT
} ShowLibraryState_TypeDef;

typedef enum {
    SHOW_READ_ERROR,
    SHOW_READ_DONE,
    SHOW_READ_PENDING
} ShowReadResult_TypeDef;

/** @brief Nonblocking, non-reentrant adapter. No physical addresses or write operations.
 * @param context Borrowed for the session; may be NULL.
 * @param view Nonzero stable pair epoch; change on any mutation or ownership loss,
 *             never reuse. Zero while unavailable, including maintenance.
 * @param read Fill exactly SHOW_BANK_CHUNK bytes at a logical bank offset in
 *             the specified view. PENDING retries the same chunk next pass;
 *             bound the transfer and abort outstanding I/O on scan exit.
 * @param outputErrors Transport error counter; publish failures before reporting idle.
 */
typedef struct {
    void *context;
    uint32_t (*view)(void *context);
    ShowReadResult_TypeDef (*read)(void *context, uint32_t view, uint8_t show,
                                   ShowBankSide_TypeDef side, uint16_t offset, uint8_t *bytes);
    uint32_t (*outputErrors)(void *context);
} ShowLibraryAdapter_TypeDef;

/** @brief Last request and actual playback, not a storage authorization.
 * @param state Pending or latched result; STARTED means VM start, not frame delivery.
 * @param requested Last requested library ID, zero for boot.
 * @param banks Observations A and B for that request, UNKNOWN until verified.
 * @param choice Pair health, including deterministic A on ambiguity.
 * @param active Last successfully started library record, zero show for boot/fallback.
 * @param entry Zero-based last started entry, unchanged during a library transition.
 */
typedef struct {
    ShowLibraryState_TypeDef state;
    uint8_t requested;
    ShowBankRecord_TypeDef banks[2];
    ShowBankChoice_TypeDef choice;
    ShowBankRecord_TypeDef active;
    uint8_t entry;
} ShowLibraryStatus_TypeDef;

/** @brief Attach once after normal boot. No reads. Application task owns all APIs,
 *         including exclusive use of the player, bank and image services until reset.
 * @param player Running or stopped initialized 20-pixel boot player. Keep its VM,
 *               transport and boot image/fallback alive and immutable until reset.
 * @param adapter Required callbacks, copied on success.
 * @retval true on attachment.
 */
bool ShowLibrary_Init(ScenarioPlayer_TypeDef *player, const ShowLibraryAdapter_TypeDef *adapter);

/** @brief Queue full discovery for one logical pair.
 * @param show ID 1..8.
 * @retval true on acceptance only.
 */
bool ShowLibrary_List(uint8_t show);

/** @brief Queue a volatile selection. ID zero explicitly returns to boot entry zero.
 * @param show ID 0..8.
 * @param entry Zero-based index 0..15, checked again against the winner.
 * @param nowMs Current millisecond tick.
 * @retval true on acceptance only.
 */
bool ShowLibrary_Select(uint8_t show, uint8_t entry, uint32_t nowMs);

/** @brief Advance locally, preserving v1 next/fallback behavior at boot.
 * @param nowMs Current millisecond tick.
 * @retval true on acceptance only.
 */
/**
 * @brief Queue entry zero of a validated 20-pixel v1 image in volatile RAM.
 * @param image Borrowed until return; caller must validate before submission.
 * @param nowMs Millisecond tick. Application task only, no I/O.
 * @retval false Busy or unavailable; current playback remains unchanged.
 */
bool ShowLibrary_PlayUpload(const ScenarioImage_TypeDef *image, uint32_t nowMs);

bool ShowLibrary_Next(uint32_t nowMs);

/** @brief Gate legacy storage access; reserve by setting view to zero before work.
 * @retval true only at boot with no library operation or fault.
 */
bool ShowLibrary_CanMaintain(void);

/** @brief Service playback and at most one read or validation step per pass.
 * @param nowMs Current millisecond tick, wrap permitted.
 */
void ShowLibrary_Process(uint32_t nowMs);

/** @brief Inspect status without doing work.
 * @retval Borrowed singleton, updated by subsequent calls.
 */
const ShowLibraryStatus_TypeDef *ShowLibrary_GetStatus(void);

#endif
