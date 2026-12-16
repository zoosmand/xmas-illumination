/* Private handoff between the bank scanner and its sole playback owner.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_BANK_PLAYBACK_H
#define XMAS_SHOW_BANK_PLAYBACK_H

#include "show_bank.h"
#include "scenario_vm.h"
#include "show_image.h"

/** @brief Reserve staging at a stable playback boundary.
 * @retval Nonzero ownership view on success.
 */
uint32_t ShowLibrary_ReserveStage(void);

/** @brief Check that staging still owns its original view.
 * @param owner View returned by reservation.
 * @retval false after fault or view loss.
 */
bool ShowLibrary_HasStage(uint32_t owner);

/** @brief Release the reservation and invalidate its candidate. */
void ShowLibrary_ReleaseStage(void);

/** @brief Reserve the private non-playing cache for the library owner.
 * @retval true if no scan or binding conflicts.
 */
bool ShowBank_ReserveStage(void);

/** @brief Append exactly the next fragment before validation.
 * @param offset File byte offset.
 * @param data Borrowed source for this call.
 * @param length Fragment size, 1..256 bytes.
 * @retval true on copy.
 */
bool ShowBank_AppendStage(uint16_t offset, const uint8_t *data, uint16_t length);

/** @brief Check full coverage before starting the RAM walk.
 * @retval true only after 4096 bytes.
 */
bool ShowBank_IsStageFull(void);

/** @brief Check one RAM chunk or advance v2 validation once.
 * @param nowMs Current millisecond tick.
 * @param crc Expected whole file checksum.
 * @param mismatch Required output, true only on file CRC failure.
 * @retval Validation progress, never a playback grant.
 */
ShowImageResult_TypeDef ShowBank_CheckStage(uint32_t nowMs, uint32_t crc, bool *mismatch);

/** @brief Drop staging without changing playback or a scanner binding. */
void ShowBank_ReleaseStage(void);

/** @brief Borrow the candidate only after successful validation by the sole owner.
 * @retval Read-only file until release, NULL if unbound.
 */
const uint8_t *ShowBank_GetStage(void);

/** @brief Like ShowBank_Process, but pin a committed reread until Start or Discard.
 * @param ticket Current winner scan.
 * @param nowMs Current millisecond tick.
 * @param record Required output, to compare against the original observation.
 * @retval true on completion, including failure.
 */
bool ShowBank_Prepare(uint32_t ticket, uint32_t nowMs, ShowBankRecord_TypeDef *record);

/** @brief Release any unplayed candidate; never release the playing cache. */
void ShowBank_Discard(void);

/** @brief Retire the playing binding after VM stop and transport release. */
void ShowBank_Stop(void);

/** @brief Start the pinned reread or restart the playing cache after verified black.
 * @param vm Same stopped VM for the entire session.
 * @param entry Zero-based validated index.
 * @retval true if the VM acquired the image.
 */
bool ShowBank_Start(ScenarioVm_TypeDef *vm, uint8_t entry);

#endif
