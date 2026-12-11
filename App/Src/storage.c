/*
 * Portable bounded storage interface.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "storage.h"

bool Storage_IsRangeValid(const Storage_InterfaceTypeDef *storage,
                          uint16_t address, uint16_t length)
{
    return storage != 0U
        && ((uint32_t)address + length) <= storage->capacity;
}
