/*
 * Host tests for portable button debounce handling.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include "button.h"

#define DEBOUNCE_MS 20U

static void testPressBounceAndHold(void)
{
    Button_TypeDef button;

    Button_Init(&button, false, 100U, DEBOUNCE_MS);
    assert(!Button_IsPressed(&button));

    assert(!Button_Process(&button, true, 110U));
    assert(!Button_Process(&button, false, 115U));
    assert(!Button_Process(&button, true, 119U));
    assert(!Button_Process(&button, true, 138U));
    assert(Button_Process(&button, true, 139U));
    assert(Button_IsPressed(&button));

    assert(!Button_Process(&button, true, 500U));
    assert(!Button_Process(&button, true, 5000U));
}

static void testReleaseRearmsNextPress(void)
{
    Button_TypeDef button;

    Button_Init(&button, true, 0U, DEBOUNCE_MS);
    assert(Button_IsPressed(&button));

    assert(!Button_Process(&button, false, 10U));
    assert(!Button_Process(&button, true, 15U));
    assert(!Button_Process(&button, false, 20U));
    assert(!Button_Process(&button, false, 39U));
    assert(!Button_Process(&button, false, 40U));
    assert(!Button_IsPressed(&button));

    assert(!Button_Process(&button, true, 50U));
    assert(!Button_Process(&button, true, 69U));
    assert(Button_Process(&button, true, 70U));
    assert(Button_IsPressed(&button));
}

static void testTickWraparound(void)
{
    Button_TypeDef button;
    uint32_t candidateStart = UINT32_MAX - 9U;

    Button_Init(&button, false, UINT32_MAX - 20U, DEBOUNCE_MS);
    assert(!Button_Process(&button, true, candidateStart));
    assert(!Button_Process(&button, true, 9U));
    assert(Button_Process(&button, true, 10U));
}

int main(void)
{
    testPressBounceAndHold();
    testReleaseRearmsNextPress();
    testTickWraparound();
    return 0;
}
