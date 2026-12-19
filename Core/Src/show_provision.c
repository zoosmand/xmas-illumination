/* One-shot RET6 qualification transaction, not a general library writer.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_provision.h"
#ifdef NOR_SHOW_PROVISION
#include <string.h>
#include "nor_loader.h"
#include "nor_spi1.h"
#include "scenario_ws2812.h"
#include "show_library.h"
#include "show_image.h"
#include "show_map.h"
#include "show_transfer.h"
#include "ws2812.h"
#include "xmup_epoch.h"

enum { DATA = 0x21, FINISH, CANCEL, OPEN, CONFIRM = 0x26 };
enum { INVALID = 3, UNSAFE = 14, MISMATCH };
enum { IMAGE = SHOW_IMAGE_CAPACITY, DONE = IMAGE + 256, STEP = SHOW_BANK_CHUNK };
static enum { IDLE, AUDIT, OFFER, BLACK, PROGRAM, RESCAN, RESTART, CLOSED } phase;
static enum { RECHECK, IDENTITY, IDLE_CHECK, PROTECTION, ENABLE, LATCH, WRITE,
              BUSY, SUSPEND, CHECK_SLOT, VERIFY, READBACK } step;
static const uint8_t manifest[] = {0, 16, 0x73, 0x1f, 0xc8, 0x56};
static uint8_t token[25], header[STEP];
static uint32_t startedMs, errors, frameMs, programMs;
static unsigned position, nextSlot;
static bool pending, verified;
static uint32_t view = 1U;
static W25Q64Frame_TypeDef frame;

bool ShowProvision_IsAvailable(void)
{
    return phase == IDLE && NorLoader_GetChoice() == SCENARIO_SLOT_A
           && NorLoader_GetImage() != NULL;
}

uint32_t ShowProvision_GetView(void)
{
    return view;
}

W25Q64Frame_TypeDef *ShowProvision_GetFrame(void)
{
    return phase == PROGRAM && pending ? &frame : NULL;
}

bool ShowProvision_CanCommit(void)
{
    return phase == PROGRAM && verified;
}

void ShowProvision_Abort(void)
{
    if (phase == CLOSED) return;
    if (phase >= BLACK) {
        view = 0U;
        if (pending) (void)NorSpi1_Transfer(NULL);
        if ((phase == BLACK || phase == PROGRAM || phase == RESCAN)
            && ShowLibrary_GetStatus()->state != SHOW_LIBRARY_FAULT) {
            ScenarioPlayer_SetImage(ScenarioWs2812_GetPlayer(), NorLoader_GetImage());
        }
    }
    pending = false;
    ShowTransfer_End();
    phase = CLOSED;
}

/** @brief Prepare fixed 8A generation one metadata from the checked candidate. */
static void showProvision_Header(const uint8_t *image)
{
    static const uint8_t prefix[16] = {
        'X', 'B', 'N', 'K', 1, 8, 0, 2, 1, 0, 0, 0, 0xfe, 0xff, 0xff, 0xff
    };
    memcpy(header, prefix, sizeof(prefix));
    memcpy(header + 16, image + 8, 2);
    memcpy(header + 18, image + 6, 2);
    memcpy(header + 20, manifest + 2, 4);
    memset(header + 24, 255, 4);
    uint32_t crc = ScenarioImage_CalculateCrc32(header, 28);
    for (unsigned i = 0; i < 4; ++i) header[28 + i] = (uint8_t)(crc >> (8 * i));
}

/** @brief Resolve one aligned pair offset; no host-supplied addresses. */
static bool showProvision_Prepare(const uint8_t *image)
{
    static const uint8_t commands[] = {
        [IDENTITY] = 0x9f, [IDLE_CHECK] = 5, [PROTECTION] = 0x35,
        [ENABLE] = 6, [LATCH] = 5, [BUSY] = 5, [SUSPEND] = 0x35
    };
    if (step == RECHECK || step == VERIFY || step == READBACK || step == WRITE
        || step == CHECK_SLOT) {
        unsigned offset = step == WRITE || step == CHECK_SLOT ? nextSlot : position;
        uint32_t address;
        unsigned size = step == WRITE && verified ? 4U : STEP;
        if (!ShowMap_GetReadAddress(8, offset >= SHOW_BANK_SIZE ? SHOW_BANK_B : SHOW_BANK_A,
                                    offset % SHOW_BANK_SIZE, &address)
            || !W25Q64_PrepareRead(&frame, address, size)) return false;
        if (step == WRITE) {
            frame.bytes[0] = 2;
            const uint8_t *data = verified ? (const uint8_t *)"DONE"
                                  : offset == IMAGE ? header : image + offset;
            memcpy(frame.bytes + 4, data, size);
        }
    } else {
        frame.bytes[0] = commands[step];
        frame.length = step == IDENTITY ? 4 : step == ENABLE ? 1 : 2;
        memset(frame.bytes + 1, 255, 3);
    }
    return true;
}

/** @brief Compare both full banks, including padding, peer and marker page. */
static bool showProvision_Compare(const uint8_t *image)
{
    if (step == RECHECK && position < IMAGE
        && !NorSpi1_MatchesPlan(position, image + position)) return false;
    for (unsigned i = 0; i < STEP; ++i) {
        unsigned index = position + i;
        uint8_t expected = 255;
        if (step != RECHECK) {
            if (index < IMAGE) expected = image[index];
            else if (index < IMAGE + STEP) expected = header[index - IMAGE];
            else if (step == READBACK && index >= DONE && index < DONE + 4)
                expected = (uint8_t)"DONE"[index - DONE];
        }
        if (frame.bytes[4 + i] != expected) return false;
    }
    position += STEP;
    if (position == 2 * SHOW_BANK_SIZE) {
        position = 0;
        if (step == READBACK) {
            ShowTransfer_End();
            ++view;
            if (!ShowLibrary_List(8)) return false;
            phase = RESCAN;
        } else {
            verified = step == VERIFY;
            nextSlot = verified ? DONE : 0;
            step = IDENTITY;
        }
    }
    return true;
}

/** @brief Advance at most one SPI byte. Never repeat an uncertain command. */
static bool showProvision_Program(uint32_t nowMs)
{
    const uint8_t *image = ShowTransfer_GetStage(token);
    if (!image || WS2812_IsBusy() || ScenarioWs2812_GetPlayer()->state != SCENARIO_PLAYER_STATE_STOPPED
        || (step == BUSY && nowMs - programMs >= 10U)) return false;
    if (!pending) {
        if (!showProvision_Prepare(image)) return false;
        frameMs = nowMs;
        pending = true;
    } else if (nowMs - frameMs >= 100U) return false;
    W25Q64Result_TypeDef result = NorSpi1_ShowTransfer();
    if (result == W25Q64_PENDING) return true;
    pending = false;
    if (result != W25Q64_DONE) return false;
    uint8_t status = frame.bytes[1];
    switch (step) {
    case RECHECK: case VERIFY: case READBACK:
        return showProvision_Compare(image);
    case IDENTITY:
        if (memcmp(frame.bytes + 1, "\xef\x40\x17", 3)) return false;
        step = IDLE_CHECK;
        break;
    case IDLE_CHECK:
        if (status & 0x1fU) return false;
        step = PROTECTION;
        break;
    case PROTECTION:
        if (status & 0xc0U) return false;
        step = ENABLE;
        break;
    case ENABLE: step = LATCH; break;
    case LATCH:
        if ((status & 0x1fU) != 2U) return false;
        step = WRITE;
        break;
    case WRITE:
        programMs = nowMs;
        step = BUSY;
        break;
    case BUSY:
        if (status & 1U) break;
        if (status & 0x1eU) return false;
        step = SUSPEND;
        break;
    case SUSPEND:
        if (status & 0xc0U) return false;
        step = verified ? READBACK : CHECK_SLOT;
        break;
    case CHECK_SLOT:
        if (memcmp(frame.bytes + 4, nextSlot == IMAGE ? header : image + nextSlot, STEP))
            return false;
        if (nextSlot == IMAGE) step = VERIFY;
        else {
            nextSlot += STEP;
            if (nextSlot >= 1040U) nextSlot = IMAGE; /* FF tail */
            step = IDENTITY;
        }
        break;
    }
    return true;
}

/** @brief Hold CONFIRM through verified black, full readback, rescan and boot restart. */
static bool showProvision_Complete(uint32_t nowMs)
{
    ScenarioPlayer_TypeDef *player = ScenarioWs2812_GetPlayer();
    const ShowLibraryStatus_TypeDef *status = ShowLibrary_GetStatus();
    if (nowMs - startedMs >= 15000U || status->state == SHOW_LIBRARY_FAULT) return false;
    if (phase == BLACK) {
        if (nowMs - startedMs >= SHOW_LIBRARY_TRANSITION_MS) return false;
        if (player->state == SCENARIO_PLAYER_STATE_STOPPED && !WS2812_IsBusy()) phase = PROGRAM;
    } else if (phase == PROGRAM) {
        return showProvision_Program(nowMs);
    } else if (phase == RESCAN && status->state != SHOW_LIBRARY_SCANNING) {
        if (status->state != SHOW_LIBRARY_LISTED || status->choice != SHOW_BANK_SELECT_A
            || status->banks[1].state != SHOW_BANK_BLANK || status->banks[0].generation != 1
            || status->banks[0].imageCrc != 0x56c81f73U) return false;
        ScenarioPlayer_SetImage(player, NorLoader_GetImage());
        phase = RESTART;
    } else if (phase == RESTART && player->state == SCENARIO_PLAYER_STATE_RUNNING) {
        if (player->image != NorLoader_GetImage() || player->usingFallback) return false;
        phase = CLOSED;
    }
    return true;
}

size_t ShowProvision_Process(uint32_t nowMs, const UploadProtocolParser_TypeDef *request,
                             uint8_t *reply)
{
    if (phase != IDLE && phase != CLOSED && errors != WS2812_GetTransferErrorCount())
        ShowProvision_Abort();
    if (phase == OFFER && (!request || request->type == CONFIRM))
        (void)ShowTransfer_Process(nowMs, NULL, reply);
    if (!request) return 0;
    const uint8_t *p = request->payload;
    uint8_t type = request->type;
    const ShowLibraryStatus_TypeDef *status = ShowLibrary_GetStatus();
    uint8_t out[33];
    uint8_t error = INVALID;
    unsigned size = 0;
    if (phase == OFFER && type >= DATA && type <= CANCEL) {
        size_t length = ShowTransfer_Process(nowMs, request, reply);
        if (type == CANCEL && length) ShowProvision_Abort();
        return length;
    }
    if (type == OPEN && phase == IDLE && request->payloadLength == 16 && p[8] == 8
        && p[15] == 1 && !memcmp(p + 9, manifest, 6) && ShowProvision_IsAvailable()
        && ShowLibrary_CanMaintain() && !status->entry
        && ScenarioWs2812_GetPlayer()->state == SCENARIO_PLAYER_STATE_RUNNING
        && ScenarioWs2812_GetPlayer()->image == NorLoader_GetImage()
        && ShowTransfer_Connect((uint32_t)(XmupEpoch_Seed(nowMs) >> 32)) && ShowLibrary_List(8)) {
        errors = WS2812_GetTransferErrorCount();
        startedMs = nowMs;
        phase = AUDIT;
        return 0;
    }
    if (phase == AUDIT) {
        if (status->state == SHOW_LIBRARY_SCANNING && nowMs - startedMs < 10000U) return 0;
        if (status->state != SHOW_LIBRARY_LISTED || status->choice != SHOW_BANK_EMPTY
            || ShowTransfer_Begin(p, 15, nowMs, out)) {
            ShowProvision_Abort();
            error = UNSAFE;
        } else {
            memcpy(token, out + 8, 9);
            token[9] = 1;
            token[10] = 255;
            memcpy(token + 19, manifest, 6);
            memcpy(out + 8, token, sizeof(token));
            size = sizeof(out);
            phase = OFFER;
        }
    } else if (type == CONFIRM && phase == OFFER) {
        const uint8_t *image = ShowTransfer_GetStage(token);
        if (!image || request->payloadLength != sizeof(token) || memcmp(p, token, sizeof(token))
            || image[8] != 16 || image[9] != 4 || image[6] != 6) {
            ShowProvision_Abort();
            error = MISMATCH;
        } else {
            showProvision_Header(image);
            ScenarioPlayer_StopAfterBlack(ScenarioWs2812_GetPlayer());
            startedMs = nowMs;
            phase = BLACK;
            return 0;
        }
    } else if (phase >= BLACK && phase < CLOSED) {
        if (!showProvision_Complete(nowMs)) {
            ShowProvision_Abort();
            error = UNSAFE;
        } else if (phase != CLOSED) return 0;
        else {
            memcpy(out, token, sizeof(token));
            size = sizeof(token);
        }
    }
    if (!size) {
        out[0] = error;
        out[1] = type;
    }
    return UploadProtocol_Encode(reply, UPLOAD_PROTOCOL_HEADER_SIZE + sizeof(out) + UPLOAD_PROTOCOL_CRC_SIZE,
        size ? type | 0x80U : UPLOAD_PROTOCOL_TYPE_ERROR, request->sequence, out, size ? size : 2);
}
#endif
