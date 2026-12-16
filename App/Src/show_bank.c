/*
 * Streaming classification of an immutable library bank, not a writer.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_bank_playback.h"
#include "show_image.h"
#include "scenario_slot.h"
#include <string.h>

#define SHOW_BANK_MARKER_OFFSET (SHOW_IMAGE_CAPACITY + 256U)
_Static_assert(SHOW_IMAGE_CACHE_COUNT == 2U, "playing and candidate");

_Static_assert(SHOW_BANK_SIZE == 2U * SHOW_IMAGE_CAPACITY, "two sectors per bank");
_Static_assert(SHOW_BANK_CHUNK == 32U, "one full metadata header per chunk");

/* Only the candidate is writable, and only before validation starts. */
static uint8_t images[SHOW_IMAGE_CACHE_COUNT][SHOW_IMAGE_CAPACITY];
static uint8_t candidateIndex = 1U;
static uint32_t prepared;
static uint32_t playing;
static uint32_t lastScan;
static uint32_t scan;
static uint32_t startedMs;
static uint32_t imageTicket;
static uint32_t validationMs;
static uint32_t imageCrc;
static uint16_t received;
static uint8_t header[SHOW_BANK_CHUNK];
static uint8_t marker[4];
static uint8_t expectedShow;
static ShowBankSide_TypeDef expectedSide;
static bool blankImage;
static bool blankMetadata;
static bool cleanPadding;
static bool staging;
static uint16_t checkedBytes;

bool ShowBank_ReserveStage(void)
{
    if (staging || prepared || scan) return false;
    staging = true;
    received = checkedBytes = 0U;
    imageCrc = 0U;
    return true;
}

bool ShowBank_AppendStage(uint16_t offset, const uint8_t *data, uint16_t length)
{
    if (!staging || !data || offset != received || !length || length > 256U
        || length > SHOW_IMAGE_CAPACITY - received) return false;
    memcpy(images[candidateIndex] + received, data, length);
    received += length;
    return true;
}

bool ShowBank_IsStageFull(void)
{
    return staging && received == SHOW_IMAGE_CAPACITY;
}

ShowImageResult_TypeDef ShowBank_CheckStage(uint32_t nowMs, uint32_t crc, bool *mismatch)
{
    *mismatch = false;
    if (!ShowBank_IsStageFull()) return SHOW_IMAGE_INVALID;
    const uint8_t *file = images[candidateIndex];
    if (checkedBytes < SHOW_IMAGE_CAPACITY) {
        imageCrc = ScenarioImage_ExtendCrc32(imageCrc, file + checkedBytes, SHOW_BANK_CHUNK);
        checkedBytes += SHOW_BANK_CHUNK;
        return SHOW_IMAGE_PENDING;
    }
    if (crc != imageCrc) {
        *mismatch = true;
        return SHOW_IMAGE_INVALID;
    }
    if (!imageTicket) {
        imageTicket = ShowImage_Begin(candidateIndex, file, SHOW_IMAGE_CAPACITY, nowMs);
        return imageTicket ? SHOW_IMAGE_PENDING : SHOW_IMAGE_INVALID;
    }
    return ShowImage_Process(imageTicket, nowMs);
}

const uint8_t *ShowBank_GetStage(void)
{
    return ShowBank_IsStageFull() && imageTicket ? images[candidateIndex] : NULL;
}

void ShowBank_ReleaseStage(void)
{
    if (!staging) return;
    if (imageTicket) (void)ShowImage_Release(imageTicket);
    imageTicket = 0U;
    staging = false;
}

/** @brief Decode one unaligned, little-endian metadata word. */
static uint32_t showBank_Read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U)
           | ((uint32_t)p[3] << 24U);
}

/** @brief Check at most one chunk of erased bytes. */
static bool showBank_Blank(const uint8_t *p, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        if (p[i] != 0xFFU) return false;
    }
    return true;
}

uint32_t ShowBank_Begin(uint8_t show, ShowBankSide_TypeDef side, uint32_t nowMs)
{
    if (staging || prepared != 0U || scan != 0U || lastScan == UINT32_MAX
        || show == 0U || show > SHOW_BANK_SHOW_COUNT
        || (side != SHOW_BANK_A && side != SHOW_BANK_B)) {
        return 0U;
    }
    expectedShow = show;
    expectedSide = side;
    startedMs = nowMs;
    received = 0U;
    imageCrc = 0U;
    blankImage = true;
    blankMetadata = true;
    cleanPadding = true;
    /* Every byte must arrive again before any retained data can be used. */
    scan = ++lastScan;
    return scan;
}

void ShowBank_Cancel(uint32_t ticket)
{
    if (ticket != 0U && ticket == scan) {
        if (imageTicket != 0U) {
            /* This private binding is never used to start a VM. */
            (void)ShowImage_Release(imageTicket);
            imageTicket = 0U;
        }
        scan = 0U;
    }
}

bool ShowBank_Feed(uint32_t ticket, size_t offset, const uint8_t *bytes,
                   size_t length, uint32_t nowMs)
{
    if (ticket == 0U || ticket != scan) return false;
    if (bytes == NULL || length != SHOW_BANK_CHUNK || offset != received
        || received == SHOW_BANK_SIZE || nowMs - startedMs >= SHOW_BANK_TIMEOUT_MS) {
        ShowBank_Cancel(ticket);
        return false;
    }
    if (offset < SHOW_IMAGE_CAPACITY) {
        memcpy(images[candidateIndex] + offset, bytes, length);
        blankImage = blankImage && showBank_Blank(bytes, length);
        imageCrc = ScenarioImage_ExtendCrc32(imageCrc, bytes, SHOW_BANK_CHUNK);
    } else {
        blankMetadata = blankMetadata && showBank_Blank(bytes, length);
        if (offset == SHOW_IMAGE_CAPACITY) {
            memcpy(header, bytes, sizeof(header));
        } else {
            if (offset == SHOW_BANK_MARKER_OFFSET) {
                memcpy(marker, bytes, sizeof(marker));
                bytes += sizeof(marker);
                length -= sizeof(marker);
            }
            cleanPadding = cleanPadding && showBank_Blank(bytes, length);
        }
    }
    received += SHOW_BANK_CHUNK;
    return true;
}

/** @brief Require physical expectation, protected metadata and image to agree. */
static bool showBank_HeaderValid(void)
{
    const uint8_t *candidate = images[candidateIndex];
    return cleanPadding && memcmp(header, "XBNK", 4U) == 0 && header[4] == 1U
           && header[5] == expectedShow && header[6] == expectedSide && header[7] == 2U
           && showBank_Read32(header + 12) == ~showBank_Read32(header + 8)
           && memcmp(header + 16, candidate + 8, 2U) == 0
           && header[18] == candidate[6] && header[19] == candidate[7]
           && showBank_Read32(header + 20) == imageCrc && showBank_Blank(header + 24, 4U)
           && showBank_Read32(header + 28) == ScenarioImage_CalculateCrc32(header, 28U);
}

/** @brief Distinguish exact DONE, a possible incomplete program, and other data. */
static ShowBankState_TypeDef showBank_Marker(void)
{
    static const uint8_t done[] = {'D', 'O', 'N', 'E'};
    for (size_t i = 0; i < sizeof(done); ++i) {
        if ((marker[i] & done[i]) != done[i]) return SHOW_BANK_INVALID;
    }
    return memcmp(marker, done, sizeof(done)) == 0 ? SHOW_BANK_COMMITTED : SHOW_BANK_INCOMPLETE;
}

/** @brief Classify one pass, optionally pinning a freshly checked committed image. */
static bool showBank_Process(uint32_t ticket, uint32_t nowMs, ShowBankRecord_TypeDef *record,
                             bool retain)
{
    if (record != NULL) *record = (ShowBankRecord_TypeDef){0};
    if (ticket == 0U || ticket != scan) return true;
    if (record == NULL || received != SHOW_BANK_SIZE || nowMs - startedMs >= SHOW_BANK_TIMEOUT_MS) {
        ShowBank_Cancel(ticket);
        return true;
    }
    ShowBankState_TypeDef state;
    if (imageTicket == 0U) {
        if (blankMetadata) {
            state = blankImage ? SHOW_BANK_BLANK : SHOW_BANK_ORPHAN;
        } else if (!showBank_HeaderValid()) {
            state = SHOW_BANK_INVALID;
        } else {
            imageTicket = ShowImage_Begin(candidateIndex, images[candidateIndex],
                                          SHOW_IMAGE_CAPACITY, nowMs);
            if (imageTicket != 0U) {
                validationMs = nowMs;
                return false;
            }
            state = SHOW_BANK_UNKNOWN;
        }
    } else if (nowMs - validationMs >= SHOW_IMAGE_TIMEOUT_MS) {
        /* An expired validation is not evidence that the bank is corrupt. */
        state = SHOW_BANK_UNKNOWN;
    } else {
        ShowImageResult_TypeDef result = ShowImage_Process(imageTicket, nowMs);
        if (result == SHOW_IMAGE_PENDING) return false;
        if (result == SHOW_IMAGE_READY) {
            state = showBank_Marker();
        } else {
            /* Only a still-owned failed validation is evidence of damage. */
            state = ShowImage_Release(imageTicket) ? SHOW_BANK_INVALID : SHOW_BANK_UNKNOWN;
            imageTicket = 0U;
        }
    }
    record->show = expectedShow;
    record->side = expectedSide;
    record->state = state;
    if (state == SHOW_BANK_COMMITTED || state == SHOW_BANK_INCOMPLETE) {
        record->generation = showBank_Read32(header + 8);
        record->imageCrc = imageCrc;
        record->length = (uint16_t)(header[16] | ((uint16_t)header[17] << 8U));
        record->count = header[18];
    }
    if (retain && state == SHOW_BANK_COMMITTED) {
        prepared = imageTicket;
        imageTicket = 0U;
    }
    ShowBank_Cancel(ticket);
    return true;
}

bool ShowBank_Process(uint32_t ticket, uint32_t nowMs, ShowBankRecord_TypeDef *record)
{
    return showBank_Process(ticket, nowMs, record, false);
}

bool ShowBank_Prepare(uint32_t ticket, uint32_t nowMs, ShowBankRecord_TypeDef *record)
{
    return showBank_Process(ticket, nowMs, record, true);
}

void ShowBank_Discard(void)
{
    if (prepared != 0U) {
        (void)ShowImage_Release(prepared);
        prepared = 0U;
    }
}

void ShowBank_Stop(void)
{
    if (playing != 0U && ShowImage_Release(playing)) {
        playing = 0U;
    }
}

bool ShowBank_Start(ScenarioVm_TypeDef *vm, uint8_t entry)
{
    if (!ShowImage_StartVm(prepared != 0U ? prepared : playing, entry, vm)) {
        return false;
    }
    if (prepared != 0U) {
        /* StartVm detached the stopped VM from its previous receipt. */
        ShowBank_Stop();
        playing = prepared;
        prepared = 0U;
        candidateIndex ^= 1U;
    }
    return true;
}

ShowBankChoice_TypeDef ShowBank_Select(uint8_t show, const ShowBankRecord_TypeDef *a,
                                      const ShowBankRecord_TypeDef *b)
{
    if (show == 0U || show > SHOW_BANK_SHOW_COUNT || a == NULL || b == NULL
        || a->show != show || b->show != show || a->side != SHOW_BANK_A || b->side != SHOW_BANK_B
        || a->state < SHOW_BANK_BLANK || a->state > SHOW_BANK_COMMITTED
        || b->state < SHOW_BANK_BLANK || b->state > SHOW_BANK_COMMITTED) {
        return SHOW_BANK_UNRESOLVED;
    }
    if (a->state == SHOW_BANK_BLANK && b->state == SHOW_BANK_BLANK) return SHOW_BANK_EMPTY;
    if (a->state != SHOW_BANK_COMMITTED) {
        return b->state == SHOW_BANK_COMMITTED ? SHOW_BANK_SELECT_B : SHOW_BANK_NO_VALID;
    }
    if (b->state != SHOW_BANK_COMMITTED) return SHOW_BANK_SELECT_A;
    switch (ScenarioSlot_Order(a->generation, b->generation)) {
    case SCENARIO_SLOT_A: return SHOW_BANK_SELECT_A;
    case SCENARIO_SLOT_B: return SHOW_BANK_SELECT_B;
    case SCENARIO_SLOT_AMBIGUOUS_A: return SHOW_BANK_AMBIGUOUS_A;
    default: return SHOW_BANK_UNRESOLVED;
    }
}
