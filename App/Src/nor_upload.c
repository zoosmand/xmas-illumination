/*
 * Backup-gated XMUP NOR profile. Single owner, no EEPROM write adapter.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_upload.h"

#include <string.h>
#include "nor_install.h"
#include "nor_loader.h"
#include "upload_lifecycle.h"

#define NOR_UPLOAD_READY_MS 60000U

static ScenarioPlayer_TypeDef *player;
static W25Q64Transfer_TypeDef transfer;
static uint64_t counter;
static uint32_t observedErrors;
static uint32_t sinceMs;
static uint8_t sequence;
static uint8_t staged[SCENARIO_IMAGE_CAPACITY];
static uint8_t backup[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
static uint8_t reply[UPLOAD_COMMAND_STATUS_SIZE];
static NorAudit_TypeDef audit;
static NorUploadPhase_TypeDef phase;
static UploadCommandState_TypeDef state;
static ScenarioSlotChoice_TypeDef destination;
static bool firstAllowed;
static bool verified;
static bool inhibited;

/** @brief Clear the current token without rewinding the session counter. */
static void norUpload_Clear(void)
{
    memset(backup, 0, UPLOAD_COMMAND_NONCE_SIZE);
    state = UPLOAD_COMMAND_STATE_IDLE;
}

bool NorUpload_Init(ScenarioPlayer_TypeDef *owner, W25Q64Transfer_TypeDef adapter,
                    uint64_t seed, bool allowFirst, uint32_t errors)
{
    if (!owner || !adapter || !seed || owner->state == SCENARIO_PLAYER_STATE_UNINITIALIZED
        || owner->blackFramebuffer.pixelCount != 20U) {
        return false;
    }
    player = owner;
    transfer = adapter;
    counter = seed;
    firstAllowed = allowFirst;
    observedErrors = errors;
    inhibited = false;
    phase = NOR_UPLOAD_NORMAL;
    norUpload_Clear();
    return true;
}

NorUploadPhase_TypeDef NorUpload_GetPhase(void)
{
    return phase;
}

/** @brief Return a borrowed response correlated to the current request. */
static bool norUpload_Reply(UploadCommandResponse_TypeDef *response, uint8_t type,
                            const uint8_t *payload, uint16_t length)
{
    response->type = type;
    response->payload = payload;
    response->payloadLength = length;
    return true;
}

/** @brief Do not roll the session counter into a different boot's token range. */
static bool norUpload_CanStage(void)
{
    return !inhibited && (uint32_t)counter != UINT32_MAX
           && NorLoader_GetChoice() != SCENARIO_SLOT_AMBIGUOUS_A
           && (NorLoader_GetImage() != NULL || firstAllowed);
}

/** @brief Format the two-byte XMUP error response. */
static bool norUpload_Error(UploadCommandResponse_TypeDef *response, uint8_t type,
                            UploadCommandError_TypeDef error)
{
    reply[0] = (uint8_t)error;
    reply[1] = type;
    return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_ERROR, reply, 2U);
}

/** @brief Check the session token and CRC of the exact 512 bytes exported. */
static UploadCommandError_TypeDef norUpload_Confirm(const uint8_t *payload)
{
    if (memcmp(payload, backup, UPLOAD_COMMAND_NONCE_SIZE) != 0) {
        return UPLOAD_COMMAND_ERROR_SESSION_MISMATCH;
    }
    uint32_t crc = ScenarioImage_CalculateCrc32(backup + 8, sizeof(staged));
    for (unsigned int i = 0U; i < 4U; ++i) {
        if (payload[8U + i] != (uint8_t)(crc >> (8U * i))) {
            return UPLOAD_COMMAND_ERROR_BACKUP_CRC_MISMATCH;
        }
    }
    return 0;
}

/** @brief Expire disconnected pre-write clients even if a command arrives first. */
static void norUpload_Expire(uint32_t nowMs)
{
    if (state == UPLOAD_COMMAND_STATE_BACKUP_READY && nowMs - sinceMs >= NOR_UPLOAD_READY_MS) {
        norUpload_Clear();
    }
}

bool NorUpload_Handle(const UploadProtocolParser_TypeDef *request, uint32_t nowMs,
                      uint32_t errors, UploadCommandResponse_TypeDef *response)
{
    uint8_t type = request->type;
    uint16_t expected = type == UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE ? sizeof(backup)
                        : type == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP ? 12U : 0U;
    response->sequence = request->sequence;
    norUpload_Expire(nowMs);
    if (request->payloadLength != expected) {
        return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
    }
    memset(reply, 0, sizeof(reply));
    if (type == UPLOAD_PROTOCOL_TYPE_GET_INFO) {
        reply[0] = UPLOAD_PROTOCOL_VERSION;
        reply[1] = norUpload_CanStage() ? 3U : 2U;
        reply[2] = (uint8_t)UPLOAD_PROTOCOL_MAX_PAYLOAD;
        reply[3] = (uint8_t)(UPLOAD_PROTOCOL_MAX_PAYLOAD >> 8U);
        reply[5] = (uint8_t)(sizeof(staged) >> 8U);
        return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_INFO, reply, 8U);
    }
    if (type == UPLOAD_PROTOCOL_TYPE_GET_STATUS) {
        reply[0] = (uint8_t)state;
        if (state == UPLOAD_COMMAND_STATE_ERROR) {
            reply[2] = STORAGE_STATUS_IO_ERROR;
        }
        memcpy(reply + 8, backup, 8U);
        return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS, reply, sizeof(reply));
    }
    if (phase != NOR_UPLOAD_NORMAL) {
        return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_STATE);
    }
    if (type == UPLOAD_PROTOCOL_TYPE_ABORT) {
        if (state == UPLOAD_COMMAND_STATE_BACKING_UP) {
            (void)transfer(NULL);
        }
        norUpload_Clear();
    } else if (type == UPLOAD_PROTOCOL_TYPE_GET_BACKUP && state == UPLOAD_COMMAND_STATE_BACKUP_READY) {
        return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_BACKUP_READY, backup, sizeof(backup));
    } else if (type == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP && state == UPLOAD_COMMAND_STATE_BACKUP_READY) {
        UploadCommandError_TypeDef error = norUpload_Confirm(request->payload);
        if (error != 0) {
            return norUpload_Error(response, type, error);
        }
        if (errors != observedErrors || player->state == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE
            || player->state == SCENARIO_PLAYER_STATE_ERROR) {
            return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        ScenarioPlayer_StopAfterBlack(player);
        phase = NOR_UPLOAD_STOPPING_PLAYER;
        state = UPLOAD_COMMAND_STATE_UPDATING;
        sinceMs = nowMs;
    } else if (state != UPLOAD_COMMAND_STATE_IDLE || type == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP
               || type == UPLOAD_PROTOCOL_TYPE_GET_BACKUP) {
        return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_STATE);
    } else if (type == UPLOAD_PROTOCOL_TYPE_NEXT_SCENARIO) {
        if (errors != observedErrors || (player->state != SCENARIO_PLAYER_STATE_RUNNING
            && !(player->state == SCENARIO_PLAYER_STATE_STOPPED
                 && (player->fallbackPaused || player->image != NULL)))) {
            return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_STATE);
        }
        (void)ScenarioPlayer_Process(player, true, nowMs);
    } else if (type == UPLOAD_PROTOCOL_TYPE_READ_IMAGE) {
        const ScenarioImage_TypeDef *active = NorLoader_GetImage();
        if (!active) {
            return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_STORAGE);
        }
        return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_IMAGE, active->bytes, sizeof(staged));
    } else if (type == UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE) {
        const ScenarioImage_TypeDef *active = NorLoader_GetImage();
        ScenarioSlotChoice_TypeDef choice = NorLoader_GetChoice();
        if (!norUpload_CanStage()) {
            return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);
        }
        static const uint8_t zeroNonce[UPLOAD_COMMAND_NONCE_SIZE] = {0};
        if (memcmp(request->payload, zeroNonce, sizeof(zeroNonce)) == 0) {
            return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_NONCE);
        }
        ScenarioImage_TypeDef view;
        if (ScenarioImage_Validate(&view, request->payload + 8, sizeof(staged), 20U)
            != SCENARIO_IMAGE_STATUS_OK) {
            return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_INVALID_IMAGE);
        }
        memcpy(staged, request->payload + 8, sizeof(staged));
        ++counter;
        for (unsigned int i = 0U; i < 8U; ++i) {
            backup[i] = (uint8_t)(counter >> (8U * i));
        }
        if (active) {
            memcpy(backup + 8, active->bytes, sizeof(staged));
        } else {
            memset(backup + 8, 0xFF, sizeof(staged));
        }
        destination = choice == SCENARIO_SLOT_A ? SCENARIO_SLOT_B : SCENARIO_SLOT_A;
        sequence = request->sequence;
        state = UPLOAD_COMMAND_STATE_BACKING_UP;
        NorAudit_Start(&audit, choice, backup + 8, nowMs);
        return false;
    } else {
        return norUpload_Error(response, type, UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE);
    }
    reply[0] = type;
    return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_ACK, reply, 1U);
}

/** @brief Drop cache references before reconstructing playback from persistent bytes. */
static void norUpload_Reload(uint32_t nowMs, bool success)
{
    verified = success;
    if (!success && phase == NOR_UPLOAD_UPDATING) {
        inhibited = true;
    }
    ScenarioPlayer_UseFallback(player);
    phase = NOR_UPLOAD_RELOADING;
    NorLoader_Init(nowMs, 20U);
}

bool NorUpload_Process(uint32_t nowMs, uint32_t errors, UploadCommandResponse_TypeDef *response)
{
    bool outputError = errors != observedErrors;
    observedErrors = errors;
    if (phase == NOR_UPLOAD_LOCKED) {
        return false;
    }
    if (phase == NOR_UPLOAD_RELOADING) {
        if (NorLoader_Process(nowMs, transfer)) {
            const ScenarioImage_TypeDef *active = NorLoader_GetImage();
            if (active) {
                ScenarioPlayer_SetImage(player, active);
            } else {
                ScenarioPlayer_UseFallback(player);
            }
            if (verified && active && NorLoader_GetChoice() == destination
                && memcmp(active->bytes, staged, sizeof(staged)) == 0) {
                state = UPLOAD_COMMAND_STATE_COMPLETE;
                firstAllowed = false;
            } else {
                state = UPLOAD_COMMAND_STATE_ERROR;
                inhibited = inhibited || verified;
            }
            phase = NOR_UPLOAD_NORMAL;
        }
        return false;
    }
    if (phase == NOR_UPLOAD_UPDATING) {
        NorInstallResult_TypeDef status = NorInstall_Process(nowMs);
        if (status == NOR_INSTALL_LOCKED) {
            phase = NOR_UPLOAD_LOCKED;
            state = UPLOAD_COMMAND_STATE_ERROR;
            inhibited = true;
        } else if (status != NOR_INSTALL_PENDING) {
            norUpload_Reload(nowMs, status == NOR_INSTALL_VERIFIED);
        }
        return false;
    }
    if (outputError) {
        ScenarioPlayer_Restart(player);
    }
    ScenarioPlayerState_TypeDef playback = ScenarioPlayer_Process(player, false, nowMs);
    if (phase == NOR_UPLOAD_STOPPING_PLAYER) {
        if (outputError || playback == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE
            || playback == SCENARIO_PLAYER_STATE_ERROR
            || nowMs - sinceMs >= UPLOAD_LIFECYCLE_MAINTENANCE_TIMEOUT_MS) {
            norUpload_Reload(nowMs, false);
        } else if (playback == SCENARIO_PLAYER_STATE_STOPPED) {
            NorInstall_Start(&audit, backup + 8, staged, transfer, nowMs);
            phase = NOR_UPLOAD_UPDATING;
        }
        return false;
    }
    norUpload_Expire(nowMs);
    if (state == UPLOAD_COMMAND_STATE_BACKING_UP) {
        W25Q64Result_TypeDef status = NorAudit_Process(transfer, nowMs);
        response->sequence = sequence;
        if (status == W25Q64_DONE) {
            state = UPLOAD_COMMAND_STATE_BACKUP_READY;
            sinceMs = nowMs;
            return norUpload_Reply(response, UPLOAD_PROTOCOL_TYPE_BACKUP_READY, backup, sizeof(backup));
        }
        if (status != W25Q64_PENDING) {
            state = UPLOAD_COMMAND_STATE_ERROR;
            return norUpload_Error(response, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                   UPLOAD_COMMAND_ERROR_STORAGE);
        }
    }
    return false;
}
