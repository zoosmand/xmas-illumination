/*
 * Host-qualified XMUP NOR profile. Not linked into read-only firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NOR_UPLOAD_H
#define XMAS_NOR_UPLOAD_H

#include "scenario_player.h"
#include "upload_command.h"
#include "w25q64.h"

typedef enum
{
    NOR_UPLOAD_NORMAL,
    NOR_UPLOAD_STOPPING_PLAYER,
    NOR_UPLOAD_UPDATING,
    NOR_UPLOAD_RELOADING,
    NOR_UPLOAD_LOCKED
} NorUploadPhase_TypeDef;

/**
 * @brief Initialize once at boot, after the read-only loader has selected playback.
 * @param player Initialized 20-pixel player, exclusively serviced by this module.
 * @param transfer Exclusive synchronous-abort transport for this boot.
 * @param seed Fresh nonzero device seed, never reused across boots.
 * @param allowFirst Explicit permission for first installation on a blank pair.
 * @param errors Current strip transport error count.
 * @retval false Invalid configuration; do not service the profile.
 */
bool NorUpload_Init(ScenarioPlayer_TypeDef *player, W25Q64Transfer_TypeDef transfer,
                    uint64_t seed, bool allowFirst, uint32_t errors);

/**
 * @brief Handle one complete CRC-checked request in application task context.
 * @param request Parsed frame, retained only for this call.
 * @param nowMs Current millisecond tick.
 * @param errors Current strip transfer error count.
 * @param response Required response view; encode before the next service call.
 * @retval false Deferred stage response, otherwise true.
 */
bool NorUpload_Handle(const UploadProtocolParser_TypeDef *request, uint32_t nowMs,
                      uint32_t errors, UploadCommandResponse_TypeDef *response);

/**
 * @brief Advance one cooperative pass, even with no host connected.
 * @param nowMs Current millisecond tick.
 * @param errors Current strip transfer error count.
 * @param response Required response view for a deferred stage result.
 * @retval true Encode the deferred response before servicing another command.
 */
bool NorUpload_Process(uint32_t nowMs, uint32_t errors, UploadCommandResponse_TypeDef *response);

/** @brief Report current storage/playback ownership for diagnostics and tests. */
NorUploadPhase_TypeDef NorUpload_GetPhase(void);

#ifdef NOR_REPAIR_PROFILE
/** @brief Return the nonzero current repair token, or zero for ordinary operations. */
uint64_t NorUpload_RepairSession(void);
#endif

#endif
