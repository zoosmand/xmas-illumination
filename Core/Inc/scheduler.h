/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCHEDULER_H
#define XMAS_SCHEDULER_H

/**
 * @brief Start the static application and idle tasks. Never returns.
 * Call once from main after GPIO, system clock and watchdog initialization.
 */
_Noreturn void Scheduler_Start(void);

/** @brief Wake the application from an IRQ at a kernel-safe priority only. */
void Scheduler_NotifyFromIsr(void);

#endif
