/*
 * Portable non-blocking button debounce state.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_BUTTON_H
#define XMAS_BUTTON_H

#include <stdbool.h>
#include <stdint.h>

/**
  * @brief Debounced state for one momentary button.
  * @param stablePressed (bool) Last accepted stable physical state.
  * @param candidatePressed (bool) Raw state currently being timed.
  * @param candidateSinceMs (uint32_t) Tick when the candidate state began.
  * @param debounceMs (uint32_t) Required stable interval in milliseconds.
  */
typedef struct
{
    bool stablePressed;
    bool candidatePressed;
    uint32_t candidateSinceMs;
    uint32_t debounceMs;
} Button_TypeDef;

/**
  * @brief Initialize debounce state from the current physical input.
  * @param button (Button_TypeDef*) State object; must not be NULL.
  * @param initialPressed (bool) Current normalized physical state.
  * @param nowMs (uint32_t) Current monotonic millisecond tick.
  * @param debounceMs (uint32_t) Required stable interval in milliseconds.
  */
void Button_Init(Button_TypeDef *button, bool initialPressed,
                 uint32_t nowMs, uint32_t debounceMs);

/**
  * @brief Process one raw sample and report a newly debounced press.
  *
  * A held button reports only once. A stable release must occur before another
  * press event can be emitted. The operation is non-blocking and wrap-safe.
  *
  * @param button (Button_TypeDef*) State object; must not be NULL.
  * @param rawPressed (bool) Current normalized physical state.
  * @param nowMs (uint32_t) Current monotonic millisecond tick.
  * @retval (bool) true exactly once when a new press becomes stable.
  */
bool Button_Process(Button_TypeDef *button, bool rawPressed, uint32_t nowMs);

/**
  * @brief Return the last accepted stable state.
  * @param button (const Button_TypeDef*) State object; must not be NULL.
  * @retval (bool) true while the button is stably pressed.
  */
bool Button_IsPressed(const Button_TypeDef *button);

#endif
