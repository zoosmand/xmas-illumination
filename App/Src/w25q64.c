/*
 * W25Q64 read-only commands and startup probe.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w25q64.h"

#include <stddef.h>
#include <string.h>

#define W25Q64_PROBE_TIMEOUT_MS 500U

typedef enum
{
    W25Q64_STATUS,
    W25Q64_IDENTIFY
} W25Q64Step_TypeDef;

static W25Q64Frame_TypeDef frame;
static W25Q64Step_TypeDef step;
static uint32_t startedMs;
static uint32_t busyMs;
static bool waiting;
static volatile W25Q64Result_TypeDef probeResult;
static volatile uint8_t statusRegister;
static volatile uint8_t jedecId[3];

bool W25Q64_PrepareRead(W25Q64Frame_TypeDef *request, uint32_t address, uint32_t length)
{
    if (request == NULL || length == 0U || length > W25Q64_CHUNK_SIZE
        || address >= W25Q64_CAPACITY || length > W25Q64_CAPACITY - address) {
        return false;
    }
    request->bytes[0] = 0x03U;
    request->bytes[1] = (uint8_t)(address >> 16U);
    request->bytes[2] = (uint8_t)(address >> 8U);
    request->bytes[3] = (uint8_t)address;
    memset(&request->bytes[4], 0xFF, length);
    request->length = (uint8_t)(length + 4U);
    return true;
}

/**
 * @brief Start a short command with no address.
 * @param opcode Read SR1 or JEDEC ID.
 * @param length Total bytes including opcode.
 */
static void w25q64_StartCommand(uint8_t opcode, uint8_t length)
{
    frame.bytes[0] = opcode;
    memset(&frame.bytes[1], 0xFF, length - 1U);
    frame.length = length;
}

bool W25Q64_IsReady(void)
{
    return probeResult == W25Q64_DONE;
}

void W25Q64_InitProbe(uint32_t nowMs)
{
    startedMs = nowMs;
    step = W25Q64_STATUS;
    waiting = false;
    probeResult = W25Q64_PENDING;
    w25q64_StartCommand(0x05U, 2U);
}

W25Q64Result_TypeDef W25Q64_ProcessProbe(uint32_t nowMs, W25Q64Transfer_TypeDef transfer)
{
    if (probeResult != W25Q64_PENDING) {
        return probeResult;
    }
    if (nowMs - startedMs >= W25Q64_PROBE_TIMEOUT_MS) {
        (void)transfer(NULL);
        probeResult = W25Q64_TIMEOUT;
        return probeResult;
    }
    if (waiting && nowMs == busyMs) {
        return W25Q64_PENDING;
    }
    waiting = false;
    W25Q64Result_TypeDef result = transfer(&frame);
    if (result != W25Q64_DONE) {
        probeResult = result;
        return result;
    }

    switch (step) {
    case W25Q64_STATUS:
        statusRegister = frame.bytes[1];
        if ((statusRegister & 1U) != 0U) {
            busyMs = nowMs;
            waiting = true;
            w25q64_StartCommand(0x05U, 2U);
        } else {
            step = W25Q64_IDENTIFY;
            w25q64_StartCommand(0x9FU, 4U);
        }
        break;
    case W25Q64_IDENTIFY:
        for (size_t i = 0U; i < sizeof(jedecId); ++i) {
            jedecId[i] = frame.bytes[i + 1U];
        }
        if (jedecId[0] != 0xEFU || jedecId[1] != 0x40U || jedecId[2] != 0x17U) {
            probeResult = W25Q64_WRONG_ID;
            break;
        }
        probeResult = W25Q64_DONE;
        break;
    }
    return probeResult;
}
