/*
 * Xmas Illumination read-only HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w5500_http.h"
#include "http_api.h"
#include "ws2812.h"

/* Socket 1, default 2 KiB rings. The W5500 wraps the 16-bit pointers. */
enum {
    SOCKET = 0x28, TX = 0x30, RX = 0x38, WRITE = 4,
    MR = 0, CR = 1, IR = 2, SR = 3, PORT = 4,
    TX_FSR = 0x20, TX_WR = 0x24, RX_RSR = 0x26, RX_RD = 0x28,
    CMD_OPEN = 1, CMD_LISTEN = 2, CMD_DISCONNECT = 8, CMD_CLOSE = 0x10,
    CMD_SEND = 0x20, CMD_RECV = 0x40, SEND_OK = 0x10, TIMEOUT = 8,
    INIT = 0x13, LISTENING = 0x14, CONNECTED = 0x17, CLOSE_WAIT = 0x1C
};

typedef enum {
    CLOSE, CLEAR, MODE, SET_PORT, OPEN, CHECK_INIT, LISTEN, ACCEPT,
    RX_SIZE, RX_POINTER, RX_DATA, RX_ADVANCE, RELEASE, PROCESS,
    TX_SPACE, TX_POINTER, TX_DATA, TX_ADVANCE, SEND, RESULT,
    DISCONNECT, WAIT_CLOSED, COMMAND_WAIT
} HttpStep_TypeDef;

static HttpStep_TypeDef step;
static HttpStep_TypeDef next;
static uint32_t startedMs;
static uint32_t pollMs;
static uint8_t reg[2];
static uint16_t pointer;
static uint16_t previous;
static uint16_t count;
static uint16_t used;
static char buffer[HTTP_API_LIMIT + 1U];

void W5500Http_Reset(void)
{
    step = CLOSE;
}

/** @brief Start a command; wait for acceptance before touching other registers. */
static void w5500Http_Command(W5500Exchange_TypeDef exchange, uint8_t command,
                              HttpStep_TypeDef after)
{
    reg[0] = command;
    if (exchange(CR, SOCKET | WRITE, reg, 1U)) {
        next = after;
        step = COMMAND_WAIT;
    }
}

/** @brief Decode the last big-endian register pair. */
static uint16_t w5500Http_Word(void)
{
    return ((uint16_t)reg[0] << 8) | reg[1];
}

void W5500Http_Process(uint32_t nowMs, W5500Exchange_TypeDef exchange, bool pending)
{
    /* Never change the SPI transaction under an asserted chip select. */
    if (!pending && nowMs - startedMs >= 3000U) step = CLOSE;
    switch (step) {
    case CLOSE:
        startedMs = nowMs;
        w5500Http_Command(exchange, CMD_CLOSE, CLEAR);
        break;
    case CLEAR:
        reg[0] = 0x1FU;
        if (exchange(IR, SOCKET | WRITE, reg, 1U)) step = MODE;
        break;
    case MODE:
        reg[0] = 1U; /* TCP */
        if (exchange(MR, SOCKET | WRITE, reg, 1U)) step = SET_PORT;
        break;
    case SET_PORT:
        reg[0] = 0U;
        reg[1] = 80U;
        if (exchange(PORT, SOCKET | WRITE, reg, 2U)) step = OPEN;
        break;
    case OPEN:
        w5500Http_Command(exchange, CMD_OPEN, CHECK_INIT);
        break;
    case CHECK_INIT:
        if (exchange(SR, SOCKET, reg, 1U) && reg[0] == INIT) step = LISTEN;
        break;
    case LISTEN:
        w5500Http_Command(exchange, CMD_LISTEN, ACCEPT);
        break;
    case ACCEPT:
        if (!pending && nowMs - pollMs < 20U) break;
        if (!exchange(SR, SOCKET, reg, 1U)) break;
        pollMs = nowMs;
        if (reg[0] == LISTENING) {
            startedMs = nowMs;
        } else if (reg[0] == CONNECTED || reg[0] == CLOSE_WAIT) {
            startedMs = nowMs;
            used = 0U;
            previous = UINT16_MAX;
            step = RX_SIZE;
        } else if (!reg[0]) {
            step = CLOSE;
        }
        break;
    case RX_SIZE:
    case TX_SPACE:
        if (!exchange(step == RX_SIZE ? RX_RSR : TX_FSR, SOCKET, reg, 2U)) break;
        /* Require two matching samples of each asynchronous size register. */
        if (previous != w5500Http_Word() || previous > 2048U) {
            previous = w5500Http_Word();
        } else if (step == TX_SPACE) {
            if (previous >= used) step = TX_POINTER;
        } else if (previous) {
            count = previous;
            if (count > HTTP_API_LIMIT - used) count = HTTP_API_LIMIT - used;
            step = RX_POINTER;
        }
        break;
    case RX_POINTER:
    case TX_POINTER:
        if (exchange(step == RX_POINTER ? RX_RD : TX_WR, SOCKET, reg, 2U)) {
            pointer = w5500Http_Word();
            step = step == RX_POINTER ? RX_DATA : TX_DATA;
        }
        break;
    case RX_DATA:
        if (exchange(pointer, RX, (uint8_t *)buffer + used, count)) {
            pointer += count;
            used += count;
            step = RX_ADVANCE;
        }
        break;
    case RX_ADVANCE:
    case TX_ADVANCE:
        reg[0] = (uint8_t)(pointer >> 8);
        reg[1] = (uint8_t)pointer;
        if (exchange(step == RX_ADVANCE ? RX_RD : TX_WR, SOCKET | WRITE, reg, 2U)) {
            step = step == RX_ADVANCE ? RELEASE : SEND;
        }
        break;
    case RELEASE:
        w5500Http_Command(exchange, CMD_RECV, PROCESS);
        break;
    case PROCESS: {
        WS2812_Status_TypeDef status = WS2812_GetStatus();
        bool ready = status == WS2812_STATUS_IDLE || status == WS2812_STATUS_BUSY
                     || status == WS2812_STATUS_RESET;
        uint16_t length = HttpApi_Process(buffer, used, nowMs, ready);
        previous = UINT16_MAX;
        if (length) {
            used = length;
            step = TX_SPACE;
        } else {
            step = RX_SIZE;
        }
        break;
    }
    case TX_DATA:
        if (exchange(pointer, TX | WRITE, (uint8_t *)buffer, used)) {
            pointer += used;
            step = TX_ADVANCE;
        }
        break;
    case SEND:
        w5500Http_Command(exchange, CMD_SEND, RESULT);
        break;
    case RESULT:
        if (exchange(IR, SOCKET, reg, 1U)) {
            if (reg[0] & TIMEOUT) step = CLOSE;
            else if (reg[0] & SEND_OK) step = DISCONNECT;
        }
        break;
    case DISCONNECT:
        w5500Http_Command(exchange, CMD_DISCONNECT, WAIT_CLOSED);
        break;
    case WAIT_CLOSED:
        if (exchange(SR, SOCKET, reg, 1U) && !reg[0]) step = CLOSE;
        break;
    case COMMAND_WAIT:
        if (exchange(CR, SOCKET, reg, 1U) && !reg[0]) step = next;
        break;
    }
}
