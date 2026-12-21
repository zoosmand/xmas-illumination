/*
 * Temporary strip diagnostics.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "strip_test.h"
#include <string.h>

_Static_assert(FRAMEBUFFER_MAX_PIXELS >= STRIP_TEST_PIXELS, "strip test capacity");

typedef enum {
    STRIP_TEST_NONE, STRIP_TEST_RED, STRIP_TEST_GREEN, STRIP_TEST_BLUE,
    STRIP_TEST_RGB, STRIP_TEST_BLINK
} StripTestProgram_TypeDef;

static StripTestProgram_TypeDef program;
static uint32_t startedMs;
static uint16_t count;
static unsigned lastPhase;
static RgbFramebuffer_TypeDef previous = { .pixelCount = STRIP_TEST_PIXELS };
static RgbFramebuffer_TypeDef output = { .pixelCount = STRIP_TEST_PIXELS };

void StripTest_Reset(void)
{
    /* Start initializes all phase state. Neither frame is safe to clear during DMA. */
    program = STRIP_TEST_NONE;
}

bool StripTest_IsActive(void)
{
    return program != STRIP_TEST_NONE;
}

void StripTest_Remember(const RgbFramebuffer_TypeDef *frame)
{
    previous = *frame;
}

bool StripTest_Start(const char *name, uint16_t pixels, uint32_t nowMs)
{
    if (StripTest_IsActive() || !pixels || pixels > STRIP_TEST_PIXELS) return false;
    if (!strcmp(name, "red")) program = STRIP_TEST_RED;
    else if (!strcmp(name, "green")) program = STRIP_TEST_GREEN;
    else if (!strcmp(name, "blue")) program = STRIP_TEST_BLUE;
    else if (!strcmp(name, "rgb")) program = STRIP_TEST_RGB;
    else if (!strcmp(name, "blink")) program = STRIP_TEST_BLINK;
    else return false;

    startedMs = nowMs;
    count = pixels;
    lastPhase = UINT32_MAX;
    return true;
}

const RgbFramebuffer_TypeDef *StripTest_Process(uint32_t nowMs, bool outputIdle)
{
    if (!StripTest_IsActive()) return NULL;
    uint32_t elapsed = nowMs - startedMs;
    if (elapsed >= 3000U) {
        StripTest_Reset();
        return outputIdle ? &previous : NULL;
    }
    if (!outputIdle) return NULL;

    unsigned phase = 0U;
    if (program == STRIP_TEST_RGB) phase = elapsed / 1000U;
    if (program == STRIP_TEST_BLINK) phase = elapsed / 500U;
    if (phase == lastPhase) return NULL;
    lastPhase = phase;

    /* Limit current even when testing every pixel. */
    static const RgbColor_TypeDef colors[] = {
        [STRIP_TEST_RED] = {32, 0, 0},
        [STRIP_TEST_GREEN] = {0, 32, 0},
        [STRIP_TEST_BLUE] = {0, 0, 32},
        [STRIP_TEST_BLINK] = {12, 12, 12}
    };
    unsigned color = program;
    if (program == STRIP_TEST_RGB) color = STRIP_TEST_RED + phase;
    if (program == STRIP_TEST_BLINK && phase % 2U) color = STRIP_TEST_NONE;
    for (unsigned i = 0; i < STRIP_TEST_PIXELS; ++i) {
        output.pixels[i] = colors[i < count ? color : STRIP_TEST_NONE];
    }
    return &output;
}
