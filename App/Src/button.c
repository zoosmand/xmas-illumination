/*
 * Portable non-blocking button debounce state.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "button.h"

void Button_Init(Button_TypeDef *button, bool initialPressed,
                 uint32_t nowMs, uint32_t debounceMs)
{
    button->stablePressed = initialPressed;
    button->candidatePressed = initialPressed;
    button->candidateSinceMs = nowMs;
    button->debounceMs = debounceMs;
}

bool Button_Process(Button_TypeDef *button, bool rawPressed, uint32_t nowMs)
{
    if (rawPressed != button->candidatePressed) {
        button->candidatePressed = rawPressed;
        button->candidateSinceMs = nowMs;
        return false;
    }

    if (button->candidatePressed != button->stablePressed
        && (uint32_t)(nowMs - button->candidateSinceMs) >= button->debounceMs) {
        button->stablePressed = button->candidatePressed;
        return button->stablePressed;
    }

    return false;
}

bool Button_IsPressed(const Button_TypeDef *button)
{
    return button->stablePressed;
}
