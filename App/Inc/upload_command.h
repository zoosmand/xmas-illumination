/*
 * Portable scenario upload command processor.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_COMMAND_H
#define XMAS_UPLOAD_COMMAND_H

#include <stdbool.h>
#include <stdint.h>
#include "scenario_updater.h"
#include "upload_protocol.h"

#define UPLOAD_COMMAND_NONCE_SIZE       8U
#define UPLOAD_COMMAND_FRAME_BUFFER_SIZE 520U
#define UPLOAD_COMMAND_STATUS_SIZE      16U

/** @brief Stable version-1 command processor states serialized in status. */
typedef enum
{
    UPLOAD_COMMAND_STATE_IDLE = 0,
    UPLOAD_COMMAND_STATE_READING_IMAGE,
    UPLOAD_COMMAND_STATE_BACKING_UP,
    UPLOAD_COMMAND_STATE_BACKUP_READY,
    UPLOAD_COMMAND_STATE_UPDATING,
    UPLOAD_COMMAND_STATE_COMPLETE,
    UPLOAD_COMMAND_STATE_ERROR
} UploadCommandState_TypeDef;

/** @brief Stable version-1 ERROR payload codes. */
typedef enum
{
    UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE = 1,
    UPLOAD_COMMAND_ERROR_INVALID_LENGTH,
    UPLOAD_COMMAND_ERROR_INVALID_STATE,
    UPLOAD_COMMAND_ERROR_INVALID_IMAGE,
    UPLOAD_COMMAND_ERROR_INVALID_NONCE,
    UPLOAD_COMMAND_ERROR_SESSION_MISMATCH,
    UPLOAD_COMMAND_ERROR_BACKUP_CRC_MISMATCH,
    UPLOAD_COMMAND_ERROR_STORAGE,
    UPLOAD_COMMAND_ERROR_CONFIGURATION,
    UPLOAD_COMMAND_ERROR_UPDATE_DISABLED
} UploadCommandError_TypeDef;

/**
 * @brief One response payload valid until the next command/process call.
 * @param payload (const uint8_t*) Retained or internal response bytes.
 * @param payloadLength (uint16_t) Response payload size.
 * @param type (uint8_t) Version-1 response frame type.
 * @param sequence (uint8_t) Request correlation value.
 */
typedef struct
{
    const uint8_t *payload;
    uint16_t payloadLength;
    uint8_t type;
    uint8_t sequence;
} UploadCommandResponse_TypeDef;

/**
 * @brief Fixed-allocation command processor state.
 *
 * sourceFrame and backupFrame are caller-owned, non-overlapping 520-byte
 * buffers retained for the complete session. Source bytes 0..7 receive the
 * host attempt nonce and are replaced by the device session token after image
 * validation; bytes 8..519 hold the image. Backup bytes 0..7 hold the same
 * device token and bytes 8..519 hold the verified backup.
 */
typedef struct
{
    /** @brief Copied readable/writable storage interface. */
    Storage_InterfaceTypeDef storage;
    /** @brief Updater state used after a valid staged image. */
    ScenarioUpdater_TypeDef updater;
    /** @brief Caller-owned nonce/token plus staged image buffer. */
    uint8_t *sourceFrame;
    /** @brief Caller-owned session token plus verified backup buffer. */
    uint8_t *backupFrame;
    /** @brief Current diagnostic or updater progress address. */
    uint16_t address;
    /** @brief Failed attempts for one diagnostic read. */
    uint8_t failedAttempts;
    /** @brief Configured storage attempt bound. */
    uint8_t maxAttempts;
    /** @brief Exact configured strip pixel count. */
    uint8_t requiredPixelCount;
    /** @brief Sequence of the active delayed request. */
    uint8_t requestSequence;
    /** @brief Current serialized command state. */
    UploadCommandState_TypeDef state;
    /** @brief Last storage result. */
    StorageStatus_TypeDef storageStatus;
    /** @brief Staged image validation result. */
    ScenarioImageStatus_TypeDef imageStatus;
    /** @brief Small immediate response storage. */
    uint8_t responsePayload[UPLOAD_COMMAND_STATUS_SIZE];
    /** @brief Monotonic device-issued session token counter. */
    uint64_t sessionCounter;
    /** @brief Whether backup-gated EEPROM updates are enabled. */
    bool updatesEnabled;
    /** @brief Whether any device session token has been issued. */
    bool sessionTokenIssued;
    /** @brief Whether updater fields describe the active/terminal session. */
    bool updaterActive;
    /** @brief Whether backup confirmation crossed the write boundary. */
    bool updateStarted;
} UploadCommand_TypeDef;

/**
 * @brief Initialize a command processor without accessing storage.
 * @param command (UploadCommand_TypeDef*) Caller-owned command state.
 * @param storage (const Storage_InterfaceTypeDef*) Read/write 512-byte storage.
 * @param sourceFrame (uint8_t*) Caller-owned retained 520-byte source buffer.
 * @param sourceFrameLength (uint16_t) Accessible source buffer size.
 * @param backupFrame (uint8_t*) Caller-owned retained 520-byte backup buffer.
 * @param backupFrameLength (uint16_t) Accessible backup buffer size.
 * @param requiredPixelCount (uint8_t) Exact target strip pixel count.
 * @param maxAttempts (uint8_t) Storage attempt bound, at least one.
 * @param sessionSeed (uint64_t) Initial device token counter value. Production
 *        integration uses a nonzero epoch-varying high-bit seed; zero is for
 *        deterministic tests and simulators only.
 * @param updatesEnabled (bool) true only when EEPROM update activation has
 *        been explicitly authorized by the integration.
 */
void UploadCommand_Init(UploadCommand_TypeDef *command,
                        const Storage_InterfaceTypeDef *storage,
                        uint8_t *sourceFrame, uint16_t sourceFrameLength,
                        uint8_t *backupFrame, uint16_t backupFrameLength,
                        uint8_t requiredPixelCount, uint8_t maxAttempts,
                        uint64_t sessionSeed, bool updatesEnabled);

/**
 * @brief Install a nonzero production seed before the first session token.
 *
 * This supports boot-time initialization with seed zero followed by timing
 * sampling when the first valid transport frame arrives. The seed can be set
 * only while idle and before any accepted stage has issued a token.
 * @param command (UploadCommand_TypeDef*) Initialized command state.
 * @param sessionSeed (uint64_t) Nonzero epoch-varying high-bit seed.
 * @retval (bool) true when the seed was installed.
 */
bool UploadCommand_SetSessionSeed(UploadCommand_TypeDef *command,
                                  uint64_t sessionSeed);

/**
 * @brief Cancel a confirmed update before its first storage operation.
 * @param command (UploadCommand_TypeDef*) Initialized command state.
 * @param storageStatus (StorageStatus_TypeDef) Failure reported in status.
 * @retval (bool) true only from pristine pre-write INVALIDATING state.
 */
bool UploadCommand_CancelUpdate(UploadCommand_TypeDef *command,
                                StorageStatus_TypeDef storageStatus);

/**
 * @brief Handle one complete decoded request without a storage operation.
 *
 * Accepted STAGE_IMAGE and READ_IMAGE requests return false because their
 * direct response is produced later by UploadCommand_Process(). Other valid or
 * rejected requests produce an immediate response and return true.
 * @param command (UploadCommand_TypeDef*) Initialized command state.
 * @param type (uint8_t) Decoded request frame type.
 * @param sequence (uint8_t) Request correlation value.
 * @param payload (const uint8_t*) Decoded payload, NULL only when empty.
 * @param payloadLength (uint16_t) Decoded payload size.
 * @param response (UploadCommandResponse_TypeDef*) Output response descriptor.
 * @retval (bool) true when response contains an immediate response.
 */
bool UploadCommand_Handle(UploadCommand_TypeDef *command, uint8_t type,
                          uint8_t sequence, const uint8_t *payload,
                          uint16_t payloadLength,
                          UploadCommandResponse_TypeDef *response);

/**
 * @brief Advance cooperative reading/updating by at most one storage operation.
 * @param command (UploadCommand_TypeDef*) Initialized command state.
 * @param response (UploadCommandResponse_TypeDef*) Output response descriptor.
 * @retval (bool) true when a delayed response/event is available.
 */
bool UploadCommand_Process(UploadCommand_TypeDef *command,
                           UploadCommandResponse_TypeDef *response);

#endif
