/* Cooperative, address-free show selection. No boot scan or persistent state.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_library.h"
#include <string.h>
#include "show_bank_playback.h"

static ScenarioPlayer_TypeDef *player;
static const ScenarioImage_TypeDef *bootImage;
static ShowLibraryAdapter_TypeDef io;
static ShowLibraryStatus_TypeDef status;
static uint32_t observedErrors;
static uint32_t transitionMs;
static uint32_t view;
static uint32_t scan;
static uint16_t offset;
static ShowBankSide_TypeDef side;
static bool listing;
static uint32_t stageView;
static uint8_t targetEntry;
static ShowBankRecord_TypeDef target;
static uint8_t chunk[SHOW_BANK_CHUNK];

const ShowLibraryStatus_TypeDef *ShowLibrary_GetStatus(void)
{
    return &status;
}

/** @brief Accept work only at a stable playback boundary. */
static bool showLibrary_IsIdle(void)
{
    return player != NULL && io.outputErrors(io.context) == observedErrors
           && !stageView && status.state != SHOW_LIBRARY_SCANNING
           && status.state != SHOW_LIBRARY_VERIFYING && status.state != SHOW_LIBRARY_SWITCHING
           && status.state != SHOW_LIBRARY_FAULT
           && (player->state == SCENARIO_PLAYER_STATE_RUNNING
               || player->state == SCENARIO_PLAYER_STATE_STOPPED);
}

uint32_t ShowLibrary_ReserveStage(void)
{
    if (!showLibrary_IsIdle()) return 0U;
    uint32_t owner = io.view(io.context);
    if (owner && ShowBank_ReserveStage()) stageView = owner;
    return stageView;
}

bool ShowLibrary_HasStage(uint32_t owner)
{
    return owner && stageView == owner && status.state != SHOW_LIBRARY_FAULT
           && io.view(io.context) == owner;
}

void ShowLibrary_ReleaseStage(void)
{
    ShowBank_ReleaseStage();
    stageView = 0U;
}

bool ShowLibrary_CanMaintain(void)
{
    return showLibrary_IsIdle() && status.active.show == 0U && player->image == bootImage
           && io.view(io.context) != 0U;
}

bool ShowLibrary_Init(ScenarioPlayer_TypeDef *boot, const ShowLibraryAdapter_TypeDef *adapter)
{
    if (player != NULL || boot == NULL || boot->vm == NULL || adapter == NULL
        || !adapter->view || !adapter->read || !adapter->outputErrors
        || boot->blackFramebuffer.pixelCount != 20U || boot->vm->framebuffer == NULL
        || boot->vm->framebuffer->pixelCount != 20U
        || (boot->state != SCENARIO_PLAYER_STATE_RUNNING
            && boot->state != SCENARIO_PLAYER_STATE_STOPPED)) {
        return false;
    }
    player = boot;
    bootImage = boot->image;
    io = *adapter;
    observedErrors = io.outputErrors(io.context);
    status.entry = boot->scenarioIndex;
    return true;
}

/** @brief Reserve one stable view for both observations and any winner reread. */
static bool showLibrary_Request(uint8_t show, uint8_t entry, bool list)
{
    if (!showLibrary_IsIdle() || show == 0U || show > SHOW_BANK_SHOW_COUNT
        || entry >= SCENARIO_IMAGE_MAX_SCENARIOS) return false;
    view = io.view(io.context);
    if (view == 0U) return false;
    listing = list;
    targetEntry = entry;
    side = SHOW_BANK_A;
    status = (ShowLibraryStatus_TypeDef){
        .state = SHOW_LIBRARY_SCANNING, .requested = show,
        .active = status.active, .entry = status.entry
    };
    return true;
}

bool ShowLibrary_List(uint8_t show)
{
    return showLibrary_Request(show, 0U, true);
}

/** @brief Stop only after all fallible storage and entry checks have passed. */
static void showLibrary_Switch(ShowBankRecord_TypeDef record, uint8_t entry, uint32_t nowMs)
{
    target = record;
    targetEntry = entry;
    transitionMs = nowMs;
    status.state = SHOW_LIBRARY_SWITCHING;
    if (record.show != 0U) {
        ScenarioPlayer_StopAfterBlack(player);
    } else if (bootImage != NULL) {
        ScenarioPlayer_SetImage(player, bootImage);
    } else {
        ScenarioPlayer_UseFallback(player);
    }
}

bool ShowLibrary_Select(uint8_t show, uint8_t entry, uint32_t nowMs)
{
    if (show != 0U) return showLibrary_Request(show, entry, false);
    if (entry != 0U || !showLibrary_IsIdle() || io.view(io.context) == 0U) return false;
    status = (ShowLibraryStatus_TypeDef){.active = status.active, .entry = status.entry};
    showLibrary_Switch((ShowBankRecord_TypeDef){0}, 0U, nowMs);
    return true;
}

bool ShowLibrary_PlayUpload(const ScenarioImage_TypeDef *image, uint32_t nowMs)
{
    static uint8_t bytes[SCENARIO_IMAGE_CAPACITY];
    static ScenarioImage_TypeDef upload;
    if (!image || !image->bytes || !image->scenarioCount || image->pixelCount != 20U
        || image->imageLength > sizeof(bytes) || !showLibrary_IsIdle()) return false;

    /* SetImage stops the previous VM before we reuse its bytecode buffer.
     * The player reads the new bytes only after the black-frame transition. */
    upload = *image;
    ScenarioPlayer_SetImage(player, &upload);
    memcpy(bytes, image->bytes, image->imageLength);
    upload.bytes = bytes;
    target = (ShowBankRecord_TypeDef){0};
    targetEntry = 0U;
    transitionMs = nowMs;
    status = (ShowLibraryStatus_TypeDef){
        .state = SHOW_LIBRARY_SWITCHING, .active = status.active, .entry = status.entry
    };
    return true;
}

bool ShowLibrary_Next(uint32_t nowMs)
{
    if (!showLibrary_IsIdle() || io.view(io.context) == 0U) return false;
    if (status.active.show == 0U) {
        if (player->state == SCENARIO_PLAYER_STATE_STOPPED && player->image == NULL
            && !player->fallbackPaused) return false;
        target = status.active;
        transitionMs = nowMs;
        status.state = SHOW_LIBRARY_SWITCHING;
        (void)ScenarioPlayer_Process(player, true, nowMs);
        targetEntry = player->scenarioIndex;
    } else {
        uint8_t next = (uint8_t)(status.entry + 1U);
        showLibrary_Switch(status.active, next < status.active.count ? next : 0U, nowMs);
    }
    return true;
}

/** @brief Abandon both observations on uncertainty; never promote the readable peer. */
static void showLibrary_RejectView(void)
{
    ShowBank_Cancel(scan);
    scan = 0U;
    ShowBank_Discard();
    status = (ShowLibraryStatus_TypeDef){
        .state = SHOW_LIBRARY_REJECTED, .requested = status.requested,
        .active = status.active, .entry = status.entry
    };
}

/** @brief One chunk or one bounded bank processing step, never a polling loop. */
static void showLibrary_Scan(uint32_t nowMs)
{
    if (io.view(io.context) != view) {
        showLibrary_RejectView();
        return;
    }
    if (scan == 0U) {
        scan = ShowBank_Begin(status.requested, side, nowMs);
        offset = 0U;
        if (scan == 0U) {
            showLibrary_RejectView();
            return;
        }
    }
    if (offset < SHOW_BANK_SIZE) {
        ShowReadResult_TypeDef result = io.read(io.context, view, status.requested, side,
                                                offset, chunk);
        if (result == SHOW_READ_PENDING) return;
        if (result != SHOW_READ_DONE
            || !ShowBank_Feed(scan, offset, chunk, sizeof(chunk), nowMs)) {
            showLibrary_RejectView();
            return;
        }
        offset += SHOW_BANK_CHUNK;
        return;
    }
    ShowBankRecord_TypeDef record;
    bool verifying = status.state == SHOW_LIBRARY_VERIFYING;
    bool done = verifying ? ShowBank_Prepare(scan, nowMs, &record)
                          : ShowBank_Process(scan, nowMs, &record);
    if (!done) return;
    scan = 0U;
    if (record.state == SHOW_BANK_UNKNOWN || io.view(io.context) != view) {
        showLibrary_RejectView();
        return;
    }
    if (verifying) {
        const ShowBankRecord_TypeDef *winner = &status.banks[side];
        if (record.state != SHOW_BANK_COMMITTED || record.show != winner->show
            || record.side != winner->side || record.generation != winner->generation
            || record.imageCrc != winner->imageCrc || record.length != winner->length
            || record.count != winner->count) {
            showLibrary_RejectView();
            return;
        }
        showLibrary_Switch(record, targetEntry, nowMs);
        return;
    }
    status.banks[side] = record;
    if (side == SHOW_BANK_A) {
        side = SHOW_BANK_B;
        return;
    }
    status.choice = ShowBank_Select(status.requested, &status.banks[0], &status.banks[1]);
    if (listing) {
        status.state = SHOW_LIBRARY_LISTED;
        return;
    }
    if (status.choice == SHOW_BANK_SELECT_B) {
        side = SHOW_BANK_B;
    } else if (status.choice == SHOW_BANK_SELECT_A || status.choice == SHOW_BANK_AMBIGUOUS_A) {
        side = SHOW_BANK_A;
    } else {
        status.state = SHOW_LIBRARY_REJECTED;
        return;
    }
    status.state = targetEntry < status.banks[side].count
                   ? SHOW_LIBRARY_VERIFYING : SHOW_LIBRARY_REJECTED;
}

/** @brief Latch output unavailable; never recycle bytes still held by DMA. */
static void showLibrary_Fault(void)
{
    showLibrary_RejectView();
    ScenarioVm_Stop(player->vm);
    player->state = SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE;
    status.state = SHOW_LIBRARY_FAULT;
}

/** @brief Complete ownership transfer only after transport release and black hold. */
static void showLibrary_Start(void)
{
    if (player->transport.isBusy(player->transport.context)
        || io.outputErrors(io.context) != observedErrors) {
        showLibrary_Fault();
        return;
    }
    if (!ShowBank_Start(player->vm, targetEntry)) {
        showLibrary_Fault();
        return;
    }
    player->image = NULL;
    player->usingFallback = false;
    player->fallbackPaused = false;
    player->scenarioIndex = targetEntry;
    player->state = SCENARIO_PLAYER_STATE_RUNNING;
}

/** @brief Restart v1 outside switches, but never trust a failed handoff or v2 output. */
static bool showLibrary_OutputChanged(void)
{
    uint32_t errors = io.outputErrors(io.context);
    if (errors == observedErrors) return false;
    if (status.active.show != 0U || status.state == SHOW_LIBRARY_SWITCHING) {
        showLibrary_Fault();
    } else {
        if (status.state == SHOW_LIBRARY_SCANNING || status.state == SHOW_LIBRARY_VERIFYING) {
            showLibrary_RejectView();
        }
        observedErrors = errors;
        ScenarioPlayer_Restart(player);
    }
    return true;
}

void ShowLibrary_Process(uint32_t nowMs)
{
    if (player == NULL || status.state == SHOW_LIBRARY_FAULT) return;
    bool switching = status.state == SHOW_LIBRARY_SWITCHING;
    if (showLibrary_OutputChanged()) return;
    if (switching && nowMs - transitionMs >= SHOW_LIBRARY_TRANSITION_MS) {
        showLibrary_Fault();
        return;
    }
    ScenarioPlayerState_TypeDef state = ScenarioPlayer_Process(player, false, nowMs);
    if (showLibrary_OutputChanged()) return;
    /* A v2 VM transport failure must not silently enter the v1 fallback. */
    if ((!switching && status.active.show != 0U && player->usingFallback)
        || state == SCENARIO_PLAYER_STATE_ERROR || state == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE) {
        showLibrary_Fault();
        return;
    }
    if (switching) {
        if (target.show == 0U) {
            /* The v1 player has verified black and will start on the next pass. */
            if (state == SCENARIO_PLAYER_STATE_STARTING_SCENARIO) ShowBank_Stop();
            if (state == SCENARIO_PLAYER_STATE_STOPPED && player->fallbackPaused) {
                status.state = SHOW_LIBRARY_PAUSED;
            }
        } else if (state == SCENARIO_PLAYER_STATE_STOPPED) {
            showLibrary_Start();
        }
        if (player->state == SCENARIO_PLAYER_STATE_RUNNING) {
            status.active = target;
            status.entry = targetEntry;
            status.state = SHOW_LIBRARY_STARTED;
        }
        return;
    }
    if (status.active.show == 0U) status.entry = player->scenarioIndex;
    if (status.state == SHOW_LIBRARY_SCANNING || status.state == SHOW_LIBRARY_VERIFYING) {
        showLibrary_Scan(nowMs);
    }
}
