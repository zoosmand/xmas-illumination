/*
 * W25Q64 read-only commands and startup probe.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_W25Q64_H
#define XMAS_W25Q64_H

#include <stdbool.h>
#include <stdint.h>

#define W25Q64_CAPACITY 0x800000UL
#define W25Q64_CHUNK_SIZE 32U

typedef enum
{
    W25Q64_PENDING,
    W25Q64_DONE,
    W25Q64_IO_ERROR,
    W25Q64_TIMEOUT,
    W25Q64_WRONG_ID
} W25Q64Result_TypeDef;

/**
 * @brief One in-place SPI frame. Never modify while pending.
 * @param bytes Opcode, optional address and dummy bytes replaced by RX.
 * @param length Total number of bytes, including the command.
 */
typedef struct
{
    uint8_t bytes[4U + W25Q64_CHUNK_SIZE];
    uint8_t length;
} W25Q64Frame_TypeDef;

/**
 * @brief Advance one task-owned transaction without waiting.
 * @param frame Same frame until completion; NULL requests synchronous abort.
 * @retval W25Q64_PENDING, W25Q64_DONE or W25Q64_IO_ERROR. Release CS on
 *         all terminal results and abort, including a partially shifted byte.
 */
typedef W25Q64Result_TypeDef (*W25Q64Transfer_TypeDef)(W25Q64Frame_TypeDef *frame);

/**
 * @brief Build a READ frame. After successful transfer data starts at byte 4.
 * @param frame Non-null idle frame, unchanged on rejection.
 * @param address First byte offset within the 8 MiB device.
 * @param length Data length, 1..32 bytes, wholly within the device.
 * @retval true if the frame is ready.
 */
bool W25Q64_PrepareRead(W25Q64Frame_TypeDef *frame, uint32_t address, uint32_t length);

/**
 * @brief Reset the single startup probe before its first transfer, task only.
 * @param nowMs Current millisecond tick.
 */
void W25Q64_InitProbe(uint32_t nowMs);

/** @brief True only after a successful boot status and JEDEC probe. Task only. */
bool W25Q64_IsReady(void);

/**
 * @brief Advance the probe once per application pass. Never waits for BUSY.
 * @param nowMs Current millisecond tick (wrap permitted).
 * @param transfer Required dedicated SPI adapter, unchanged for the probe.
 * @retval W25Q64_PENDING until success or a latched failure.
 */
W25Q64Result_TypeDef W25Q64_ProcessProbe(uint32_t nowMs, W25Q64Transfer_TypeDef transfer);

#endif
