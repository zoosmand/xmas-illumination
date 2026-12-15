/* Private handoff between the bank scanner and its sole playback owner.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SHOW_BANK_PLAYBACK_H
#define XMAS_SHOW_BANK_PLAYBACK_H

#include "show_bank.h"
#include "scenario_vm.h"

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
