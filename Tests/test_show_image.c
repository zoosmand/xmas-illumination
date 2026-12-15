/*
 * V2 validation budgets, differential checks and immutable VM handoff.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "show_image.h"

/* Inspect per-pass cursors and ticket exhaustion without a production test API. */
#include "../App/Src/show_image.c"

static uint8_t input[4097];
static uint8_t playing[4096];
static RgbFramebuffer_TypeDef pixels;
static ScenarioVm_TypeDef vm;
static bool busy;
static unsigned frames;

/** @brief Check the long program output, then retain it until transport release. */
static ScenarioFrameResult_TypeDef test_Frame(void *context, const RgbFramebuffer_TypeDef *frame)
{
    assert(context == &frames && frame->pixelCount == 20U && !busy);
    for (unsigned i = 0; i < 20; ++i) {
        assert(frame->pixels[i].red == 249U && frame->pixels[i].green == 34U
               && frame->pixels[i].blue == 56U);
    }
    ++frames;
    busy = true;
    return SCENARIO_FRAME_RESULT_OK;
}

/** @brief Report fake DMA ownership. */
static bool test_Busy(void *context)
{
    assert(context == &frames);
    return busy;
}

/** @brief Decode an unaligned little-endian test field. */
static unsigned test_U16(const uint8_t *p)
{
    return p[0] + 256U * p[1];
}

/** @brief Independent whole-buffer oracle, using the original synchronous v1 ISA checker. */
static bool test_Whole(const uint8_t *data, size_t size)
{
    if (size != 4096 || memcmp(data, "XMAS\x02\x01", 6) != 0 || data[7] != 20
        || data[10] != 4 || data[11] != 0 || data[6] < 1 || data[6] > 16) {
        return false;
    }
    unsigned length = test_U16(data + 8);
    if (length < 16U + 5U * data[6] || length > 4096) return false;
    static uint8_t covered[4096];
    memcpy(covered, data, 12);
    memcpy(covered + 12, data + 16, length - 16U);
    uint32_t crc = ScenarioImage_CalculateCrc32(covered, (uint16_t)(length - 4U));
    if (crc != test_U16(data + 12) + 65536U * test_U16(data + 14)) return false;
    for (unsigned i = length; i < 4096; ++i) {
        if (data[i] != 0xFFU) return false;
    }
    unsigned pos = 16U + 4U * data[6];
    for (unsigned i = 0; i < data[6]; ++i) {
        const uint8_t *entry = data + 16 + i * 4;
        unsigned n = test_U16(entry + 2);
        if (test_U16(entry) != pos || n > length - pos
            || ScenarioImage_ValidateBytecode(data + pos, (uint16_t)n, 20)
               != SCENARIO_IMAGE_STATUS_OK) return false;
        pos += n;
    }
    return pos == length;
}

/** @brief Check the private phase, cursor and instruction budgets around one pass. */
static ShowImageResult_TypeDef test_Step(uint32_t ticket, uint32_t now)
{
    ShowCache_TypeDef before = *showImage_Find(ticket);
    ShowImageResult_TypeDef result = ShowImage_Process(ticket, now);
    const ShowCache_TypeDef *after = showImage_Find(ticket);
    if (before.phase == SHOW_INTEGRITY) {
        assert(after->cursor >= before.cursor && after->cursor - before.cursor <= 32);
        assert(after->entry == 0);
    } else if (before.phase == SHOW_PROGRAM) {
        static const uint8_t widths[] = {1, 1, 4, 5, 1, 3, 2, 2, 1, 2};
        unsigned ops = 0, pos = before.cursor;
        assert(after->cursor >= pos && after->cursor - pos <= 32);
        while (pos < after->cursor) {
            uint8_t op = before.bytes[pos];
            assert(op < sizeof(widths));
            pos += widths[op];
            ++ops;
        }
        assert(ops <= 16 && pos == after->cursor);
        assert(pos <= before.boundary[before.entry + 1U]);
    }
    if (result == SHOW_IMAGE_INVALID) {
        assert(after->phase == SHOW_FAILED);
    } else if (before.phase == SHOW_HEADER) {
        assert(after->phase == SHOW_INTEGRITY && after->cursor == 0);
    } else if (before.phase == SHOW_DIRECTORY) {
        if (before.entry + 1U == before.count) {
            assert(after->phase == SHOW_PROGRAM && after->cursor == before.boundary[0]);
        } else {
            assert(after->phase == SHOW_DIRECTORY && after->entry == before.entry + 1U);
        }
    } else if (before.phase == SHOW_PUBLISH) {
        assert(result == SHOW_IMAGE_READY);
    }
    if (before.phase != SHOW_PUBLISH) assert(result != SHOW_IMAGE_READY);
    return result;
}

/** @brief Finish a bounded validation starting just before tick wrap. */
static bool test_Run(uint32_t ticket)
{
    uint32_t start = UINT32_MAX - 100U;
    ShowImageResult_TypeDef result = SHOW_IMAGE_PENDING;
    for (unsigned i = 0; result == SHOW_IMAGE_PENDING; ++i) {
        assert(i < 500U);
        assert(!ShowImage_StartVm(ticket, 0, &vm));
        result = test_Step(ticket, start + i);
    }
    assert(ShowImage_Process(ticket, start + 5000U) == result);
    return result == SHOW_IMAGE_READY;
}

/** @brief Compare both C paths to the host verdict and check all published ranges. */
static void test_Vector(size_t size, bool expected)
{
    assert(test_Whole(input, size) == expected);
    uint32_t ticket = ShowImage_Begin(0, input, size, UINT32_MAX - 100U);
    if (size != 4096U) {
        assert(!expected && !ticket);
        return;
    }
    assert(ticket && test_Run(ticket) == expected);
    if (expected) {
        for (uint8_t i = 0; i < input[6]; ++i) {
            const uint8_t *entry = input + 16 + 4 * i;
            assert(ShowImage_StartVm(ticket, i, &vm));
            assert(vm.bytecode == input + test_U16(entry));
            assert(vm.bytecodeLength == test_U16(entry + 2));
            assert(!ShowImage_Release(ticket));
            ScenarioVm_Stop(&vm);
        }
        assert(!ShowImage_StartVm(ticket, input[6], &vm));
    } else {
        assert(!ShowImage_StartVm(ticket, 0, &vm));
    }
    assert(ShowImage_Release(ticket));
    assert(!ShowImage_StartVm(ticket, 0, &vm));
}

/** @brief Exercise a maximum-size program, restart, failed candidate and cache switch. */
static void test_LongProgram(void)
{
    /* Exactly 4,076 bytes: final FILL is beyond the old 512-byte limit. */
    memcpy(playing, "XMAS\x02\x01\x01\x14\x00\x10\x04\x00", 12);
    memcpy(playing + 16, "\x14\x00\xec\x0f", 4);
    for (unsigned i = 0; i < 1018; ++i) {
        memcpy(playing + 20 + i * 4, (uint8_t[]){2, (uint8_t)i, 34, 56}, 4);
    }
    memcpy(playing + 4092, "\x09\xff\x04\x00", 4);
    uint32_t crc = ScenarioImage_ExtendCrc32(ScenarioImage_CalculateCrc32(playing, 12),
                                              playing + 16, 4080);
    for (unsigned i = 0; i < 4; ++i) playing[12 + i] = (uint8_t)(crc >> (8 * i));
    uint32_t first = ShowImage_Begin(0, playing, sizeof(playing), UINT32_MAX - 100U);
    assert(test_Run(first));
    assert(!ShowImage_Begin(0, input, 4096, 0));
    assert(!ShowImage_Begin(1, playing, 4096, 0));
    pixels.pixelCount = 16;
    assert(!ShowImage_StartVm(first, 0, &vm));
    pixels.pixelCount = 20;
    assert(ShowImage_StartVm(first, 0, &vm));
    assert(!ShowImage_StartVm(first, 0, &vm));
    for (unsigned i = 0; i < 64; ++i) ScenarioVm_Process(&vm, i);
    assert(frames == 1 && busy && vm.programCounter == 4075);
    ScenarioVm_Stop(&vm);
    assert(!ShowImage_StartVm(first, 0, &vm));
    assert(vm.transmitFramebuffer.pixels[0].red == 249);
    busy = false;
    assert(ShowImage_StartVm(first, 0, &vm));
    assert(vm.programCounter == 0 && vm.brightness == 255 && vm.loopDepth == 0);
    memcpy(input, playing, 4096);
    input[4095] ^= 1U;
    uint32_t bad = ShowImage_Begin(1, input, 4096, UINT32_MAX - 100U);
    assert(!test_Run(bad));
    assert(ShowImage_Release(bad));
    assert(vm.bytecode == playing + 20 && vm.state == SCENARIO_VM_STATE_RUNNABLE);
    memcpy(input, playing, 4096);
    uint32_t next = ShowImage_Begin(1, input, 4096, UINT32_MAX - 100U);
    assert(test_Run(next));
    assert(!ShowImage_StartVm(next, 0, &vm));
    for (unsigned i = 0; i < 66; ++i) {
        ScenarioVm_Process(&vm, i);
        busy = false;
    }
    assert(frames == 2 && vm.state == SCENARIO_VM_STATE_STOPPED);
    assert(ShowImage_StartVm(next, 0, &vm));
    assert(ShowImage_Release(first));
    assert(vm.bytecode == input + 20 && !ShowImage_Release(next));
    ScenarioVm_Stop(&vm);
    assert(ShowImage_Release(next));
}

/** @brief Cancel and expire each phase, then exhaust the non-repeating ticket space. */
static void test_Cancel(void)
{
    assert(!ShowImage_Begin(2, playing, 4096, 0));
    assert(!ShowImage_Begin(0, NULL, 4096, 0));
    assert(!ShowImage_Begin(0, playing, 65536U + 4096U, 0));
    assert(ShowImage_Process(0, 0) == SHOW_IMAGE_INVALID && !ShowImage_Release(0));
    for (unsigned phase = SHOW_HEADER; phase <= SHOW_PUBLISH; ++phase) {
        uint32_t id = ShowImage_Begin(0, playing, 4096, 0);
        for (unsigned i = 0; caches[0].phase != phase; ++i) {
            assert(i < 500 && test_Step(id, i) == SHOW_IMAGE_PENDING);
        }
        assert(ShowImage_Release(id));
        uint32_t other = ShowImage_Begin(0, playing, 4096, UINT32_MAX - 10U);
        assert(ShowImage_Process(id, 1) == SHOW_IMAGE_INVALID && !ShowImage_Release(id));
        for (unsigned i = 0; caches[0].phase != phase; ++i) {
            assert(i < 500 && test_Step(other, 3988) == SHOW_IMAGE_PENDING);
        }
        assert(ShowImage_Process(other, 3989) == SHOW_IMAGE_INVALID);
        assert(!ShowImage_StartVm(other, 0, &vm));
        assert(ShowImage_Process(other, 0) == SHOW_IMAGE_INVALID);
        assert(ShowImage_Release(other));
    }
    lastTicket = UINT32_MAX - 1U;
    assert(ShowImage_Begin(0, playing, 4096, 0) == UINT32_MAX);
    assert(ShowImage_Release(UINT32_MAX));
    assert(!ShowImage_Begin(0, playing, 4096, 0));
}

/** @brief Read the framed host corpus before exercising cache ownership. */
int main(void)
{
    ScenarioFrameTransport_TypeDef transport = {&frames, test_Frame, test_Busy};
    RgbFramebuffer_Init(&pixels, 20);
    ScenarioVm_Init(&vm, &pixels, &transport);
    unsigned count = 0;
    int verdict;
    while ((verdict = getchar()) != EOF) {
        uint8_t length[2];
        assert(fread(length, 1, 2, stdin) == 2);
        unsigned size = test_U16(length);
        assert(size <= sizeof(input) && fread(input, 1, size, stdin) == size);
        test_Vector(size, verdict != 0);
        ++count;
    }
    assert(!ferror(stdin) && count >= 321);
    test_LongProgram();
    test_Cancel();
    printf("v2: %u host/whole/cooperative verdicts matched; VM and ownership passed\n", count);
    return 0;
}
