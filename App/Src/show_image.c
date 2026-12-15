/*
 * Cooperative validation and VM handoff for a cached v2 show.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_image.h"
#include <string.h>

#define SHOW_IMAGE_PIXELS 20U

_Static_assert(FRAMEBUFFER_MAX_PIXELS >= SHOW_IMAGE_PIXELS, "v2 needs a 20-pixel framebuffer");

typedef enum {
    SHOW_HEADER, SHOW_INTEGRITY, SHOW_DIRECTORY, SHOW_PROGRAM, SHOW_PUBLISH,
    SHOW_READY, SHOW_FAILED
} ShowPhase_TypeDef;

/**
 * @brief Private validation receipt, never supplied by a caller.
 * @param bytes Immutable candidate for this binding.
 * @param vm VM retaining an entry, or NULL before handoff.
 * @param ticket Local ownership identity; zero means unbound.
 * @param startedMs Validation start tick in milliseconds.
 * @param crc Finalized running CRC, excluding the stored field and padding.
 * @param expectedCrc CRC captured in the header pass.
 * @param boundary Checked offsets and exclusive end of the last entry.
 * @param length Packed length including the header.
 * @param cursor Current CRC, padding or bytecode offset.
 * @param count Number of entries.
 * @param entry Current directory or program index.
 * @param depth Open loops carried across yields.
 * @param phase Current validation phase or latched outcome.
 */
typedef struct {
    const uint8_t *bytes;
    ScenarioVm_TypeDef *vm;
    uint32_t ticket;
    uint32_t startedMs;
    uint32_t crc;
    uint32_t expectedCrc;
    uint16_t boundary[SCENARIO_IMAGE_MAX_SCENARIOS + 1U];
    uint16_t length;
    uint16_t cursor;
    uint8_t count;
    uint8_t entry;
    uint8_t depth;
    ShowPhase_TypeDef phase;
} ShowCache_TypeDef;

static ShowCache_TypeDef caches[SHOW_IMAGE_CACHE_COUNT];
static uint32_t lastTicket;

/** @brief Resolve a live nonzero binding or return NULL for a stale ticket. */
static ShowCache_TypeDef *showImage_Find(uint32_t ticket)
{
    for (unsigned i = 0; i < SHOW_IMAGE_CACHE_COUNT; ++i) {
        if (ticket != 0U && caches[i].ticket == ticket) {
            return &caches[i];
        }
    }
    return NULL;
}

/** @brief Read two accessible unaligned little-endian bytes. */
static uint16_t showImage_Read16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U));
}

uint32_t ShowImage_Begin(uint8_t cache, const uint8_t *bytes, size_t size, uint32_t nowMs)
{
    if (cache >= SHOW_IMAGE_CACHE_COUNT || caches[cache].ticket != 0U
        || bytes == NULL || size != SHOW_IMAGE_CAPACITY || lastTicket == UINT32_MAX) {
        return 0U;
    }
    for (unsigned i = 0; i < SHOW_IMAGE_CACHE_COUNT; ++i) {
        if (caches[i].ticket != 0U) {
            uintptr_t a = (uintptr_t)caches[i].bytes;
            uintptr_t b = (uintptr_t)bytes;
            if ((a < b ? b - a : a - b) < SHOW_IMAGE_CAPACITY) {
                return 0U;
            }
        }
    }
    caches[cache] = (ShowCache_TypeDef){
        .ticket = ++lastTicket, .bytes = bytes, .startedMs = nowMs, .phase = SHOW_HEADER
    };
    return lastTicket;
}

bool ShowImage_Release(uint32_t ticket)
{
    ShowCache_TypeDef *c = showImage_Find(ticket);
    if (c == NULL || (c->vm != NULL && c->vm->state != SCENARIO_VM_STATE_STOPPED)) {
        return false;
    }
    *c = (ShowCache_TypeDef){0};
    return true;
}

/** @brief Check fixed fields and minimum packed extent before using any offset. */
static bool showImage_Header(ShowCache_TypeDef *c)
{
    const uint8_t *p = c->bytes;
    c->count = p[6];
    c->length = showImage_Read16(p + 8);
    if (memcmp(p, "XMAS", 4U) != 0 || p[4] != 2U || p[5] != SCENARIO_IMAGE_INSTRUCTION_VERSION
        || c->count == 0U || c->count > SCENARIO_IMAGE_MAX_SCENARIOS
        || p[7] != SHOW_IMAGE_PIXELS || p[10] != SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE
        || p[11] != 0U || c->length > SHOW_IMAGE_CAPACITY) {
        return false;
    }
    uint32_t start = SCENARIO_IMAGE_HEADER_SIZE + SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE * c->count;
    if (c->length < start + c->count) {
        return false;
    }
    c->expectedCrc = showImage_Read16(p + 12) | ((uint32_t)showImage_Read16(p + 14) << 16U);
    c->boundary[0] = (uint16_t)start;
    c->phase = SHOW_INTEGRITY;
    return true;
}

/** @brief The first window covers [0,12) and [16,32); never hash the stored CRC. */
static bool showImage_Integrity(ShowCache_TypeDef *c)
{
    const uint8_t *p = c->bytes;
    uint32_t end = c->cursor + SHOW_IMAGE_BYTES_PER_PASS;
    if (end > SHOW_IMAGE_CAPACITY) {
        end = SHOW_IMAGE_CAPACITY;
    }
    if (c->cursor == 0U) {
        c->crc = ScenarioImage_ExtendCrc32(0U, p, 12U);
        c->cursor = SCENARIO_IMAGE_HEADER_SIZE;
    }
    if (c->cursor < c->length) {
        uint32_t limit = end < c->length ? end : c->length;
        c->crc = ScenarioImage_ExtendCrc32(c->crc, p + c->cursor, (uint16_t)(limit - c->cursor));
        c->cursor = (uint16_t)limit;
    }
    while (c->cursor < end) {
        if (p[c->cursor++] != 0xFFU) {
            return false;
        }
    }
    if (end == SHOW_IMAGE_CAPACITY) {
        if (c->expectedCrc != c->crc) {
            return false;
        }
        c->phase = SHOW_DIRECTORY;
    }
    return true;
}

/** @brief Validate one contiguous range before retaining its exclusive end. */
static bool showImage_Directory(ShowCache_TypeDef *c)
{
    const uint8_t *p = c->bytes + SCENARIO_IMAGE_HEADER_SIZE
                       + c->entry * SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE;
    uint32_t offset = showImage_Read16(p);
    uint32_t length = showImage_Read16(p + 2);
    if (offset != c->boundary[c->entry] || length == 0U || offset + length > c->length) {
        return false;
    }
    c->boundary[++c->entry] = (uint16_t)(offset + length);
    if (c->entry == c->count) {
        if (offset + length != c->length) {
            return false;
        }
        c->entry = 0U;
        c->cursor = c->boundary[0];
        c->phase = SHOW_PROGRAM;
    }
    return true;
}

/** @brief Walk encoded instructions, never loop iterations. A deferred instruction
 * must not change depth or read operands before it fits both bounds. */
static bool showImage_Program(ShowCache_TypeDef *c)
{
    static const uint8_t widths[] = {
        [SCENARIO_OPCODE_END] = 1, [SCENARIO_OPCODE_CLEAR] = 1,
        [SCENARIO_OPCODE_FILL] = 4, [SCENARIO_OPCODE_SET_PIXEL] = 5,
        [SCENARIO_OPCODE_SHOW] = 1, [SCENARIO_OPCODE_WAIT] = 3,
        [SCENARIO_OPCODE_SHIFT] = 2, [SCENARIO_OPCODE_LOOP] = 2,
        [SCENARIO_OPCODE_END_LOOP] = 1, [SCENARIO_OPCODE_BRIGHTNESS] = 2
    };
    uint32_t limit = c->cursor + SHOW_IMAGE_BYTES_PER_PASS;
    uint16_t end = c->boundary[c->entry + 1U];
    for (unsigned i = 0U; i < SCENARIO_VM_INSTRUCTION_BUDGET && c->cursor < limit; ++i) {
        if (c->cursor >= end) {
            return false;
        }
        const uint8_t *p = c->bytes + c->cursor;
        uint8_t op = p[0];
        if (op >= sizeof(widths) || widths[op] == 0U) {
            return false;
        }
        uint32_t next = (uint32_t)c->cursor + widths[op];
        if (next > end) {
            return false;
        }
        if (next > limit) {
            break;
        }
        if (op == SCENARIO_OPCODE_END) {
            if (next != end || c->depth != 0U) {
                return false;
            }
            c->cursor = end;
            if (++c->entry == c->count) {
                c->phase = SHOW_PUBLISH;
            }
            return true;
        }
        if ((op == SCENARIO_OPCODE_SET_PIXEL && p[1] >= SHOW_IMAGE_PIXELS)
            || (op == SCENARIO_OPCODE_SHIFT && p[1] > 1U)) {
            return false;
        }
        if (op == SCENARIO_OPCODE_LOOP) {
            if (c->depth == SCENARIO_IMAGE_MAX_LOOP_DEPTH) {
                return false;
            }
            ++c->depth;
        } else if (op == SCENARIO_OPCODE_END_LOOP) {
            if (c->depth == 0U) {
                return false;
            }
            --c->depth;
        }
        c->cursor = (uint16_t)next;
    }
    return true;
}

ShowImageResult_TypeDef ShowImage_Process(uint32_t ticket, uint32_t nowMs)
{
    ShowCache_TypeDef *c = showImage_Find(ticket);
    if (c == NULL || c->phase == SHOW_FAILED) {
        return SHOW_IMAGE_INVALID;
    }
    if (c->phase == SHOW_READY) {
        return SHOW_IMAGE_READY;
    }
    if (nowMs - c->startedMs < SHOW_IMAGE_TIMEOUT_MS) {
        bool ok = false;
        switch (c->phase) {
        case SHOW_HEADER: ok = showImage_Header(c); break;
        case SHOW_INTEGRITY: ok = showImage_Integrity(c); break;
        case SHOW_DIRECTORY: ok = showImage_Directory(c); break;
        case SHOW_PROGRAM: ok = showImage_Program(c); break;
        case SHOW_PUBLISH:
            c->phase = SHOW_READY;
            return SHOW_IMAGE_READY;
        default: break;
        }
        if (ok) {
            return SHOW_IMAGE_PENDING;
        }
    }
    c->phase = SHOW_FAILED;
    return SHOW_IMAGE_INVALID;
}

bool ShowImage_StartVm(uint32_t ticket, uint8_t index, ScenarioVm_TypeDef *vm)
{
    ShowCache_TypeDef *c = showImage_Find(ticket);
    if (c == NULL || c->phase != SHOW_READY || index >= c->count || vm == NULL
        || (c->vm != NULL && c->vm != vm) || vm->state != SCENARIO_VM_STATE_STOPPED
        || vm->framebuffer == NULL || vm->framebuffer->pixelCount != SHOW_IMAGE_PIXELS
        || vm->transport.startFrame == NULL || vm->transport.isBusy == NULL
        || vm->transport.isBusy(vm->transport.context)) {
        return false;
    }
    for (unsigned i = 0; i < SHOW_IMAGE_CACHE_COUNT; ++i) {
        if (caches[i].vm == vm) {
            caches[i].vm = NULL;
        }
    }
    c->vm = vm;
    /* Reset via the existing initialization path only after transport release.
     * The private receipt, not a caller-provided range, supplies the program. */
    ScenarioVm_Init(vm, vm->framebuffer, &vm->transport);
    RgbFramebuffer_Clear(vm->framebuffer);
    vm->bytecode = c->bytes + c->boundary[index];
    vm->bytecodeLength = (uint16_t)(c->boundary[index + 1U] - c->boundary[index]);
    vm->state = SCENARIO_VM_STATE_RUNNABLE;
    return true;
}
