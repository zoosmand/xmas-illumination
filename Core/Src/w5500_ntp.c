/*
 * Xmas Illumination network time.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w5500_ntp.h"
#include "ntp_client.h"
#include <string.h>

/* Socket 2, one datagram per fresh 2 KiB ring. CLOSE releases the entire RX queue. */
enum {
    SOCKET = 0x48, TX_BUFFER = 0x50, RX_BUFFER = 0x58, WRITE = 4,
    SN_MR = 0, SN_CR = 1, SN_IR = 2, SN_SR = 3, SN_PORT = 4, SN_DIPR = 12,
    SN_TX_WR = 0x24, SN_RX_RSR = 0x26, SN_RX_RD = 0x28,
    CMD_OPEN = 1, CMD_CLOSE = 0x10, CMD_SEND = 0x20, UDP_OPEN = 0x22
};

typedef enum {
    CLOSE, MODE, PORT, OPEN, STATUS, DESTINATION, TX_POINTER, TX_DATA, TX_ADVANCE,
    CLEAR_FLAGS, SEND, SEND_RESULT, RX_SIZE, RX_POINTER, RX_HEADER, RX_DATA,
    RELEASE, COMPLETE, COMMAND_WAIT
} NtpStep_TypeDef;

static NtpStep_TypeDef step;
static NtpStep_TypeDef afterCommand;
static NtpQuery_TypeDef *query;
static uint32_t startedMs;
static uint32_t pollMs;
static uint16_t pointer;
static uint16_t previous;
static uint16_t length;
static uint8_t data[8];

void W5500Ntp_Reset(void)
{
    if (query) {
        NtpClient_Receive(0U);
        query = NULL;
    }
}

/** @brief Start each DNS or time query with its own deadline. */
static void w5500Ntp_Begin(NtpQuery_TypeDef *next, uint32_t nowMs)
{
    query = next;
    startedMs = nowMs;
    step = CLOSE;
    length = 0U;
}

bool W5500Ntp_IsDue(uint32_t nowMs)
{
    if (!query) {
        NtpQuery_TypeDef *next = NtpClient_Start(W5500Dhcp_GetDns());
        if (!next) return false;
        w5500Ntp_Begin(next, nowMs);
    }
    /* Only switch operations between complete frames, never while CS is low. */
    if (nowMs - startedMs >= 5000U) {
        /* Close a silent peer's socket, but never wait indefinitely for CLOSE. */
        if (step == RX_SIZE) step = RELEASE;
        bool closing = step == RELEASE || step == COMPLETE
                       || (step == COMMAND_WAIT && afterCommand == COMPLETE);
        if (!closing || nowMs - startedMs >= 5500U) {
            W5500Ntp_Reset();
            return false;
        }
    }
    return step != RX_SIZE || nowMs - pollMs >= 50U;
}

/** @brief Decode a socket register pair. */
static uint16_t w5500Ntp_Word(const uint8_t *p)
{
    return ((uint16_t)p[0] << 8) | p[1];
}

/** @brief Serialize command acknowledgement before accessing socket state. */
static void w5500Ntp_Command(W5500Exchange_TypeDef exchange, uint8_t command, NtpStep_TypeDef next)
{
    data[0] = command;
    if (exchange(SN_CR, SOCKET | WRITE, data, 1U)) {
        step = COMMAND_WAIT;
        afterCommand = next;
    }
}

void W5500Ntp_Process(uint32_t nowMs, W5500Exchange_TypeDef exchange)
{
    switch (step) {
    case CLOSE:
        w5500Ntp_Command(exchange, CMD_CLOSE, MODE);
        break;
    case MODE:
        data[0] = 2U;
        if (exchange(SN_MR, SOCKET | WRITE, data, 1U)) step = PORT;
        break;
    case PORT:
        data[0] = 0xC0U | ((startedMs >> 8) & 0x3FU);
        data[1] = (uint8_t)startedMs;
        if (exchange(SN_PORT, SOCKET | WRITE, data, 2U)) step = OPEN;
        break;
    case OPEN:
        w5500Ntp_Command(exchange, CMD_OPEN, STATUS);
        break;
    case STATUS:
        if (exchange(SN_SR, SOCKET, data, 1U) && data[0] == UDP_OPEN) step = DESTINATION;
        break;
    case DESTINATION:
        memcpy(data, query->address, 4U);
        data[4] = 0U;
        data[5] = (uint8_t)query->port;
        if (exchange(SN_DIPR, SOCKET | WRITE, data, 6U)) step = TX_POINTER;
        break;
    case TX_POINTER:
    case RX_POINTER:
        if (exchange(step == TX_POINTER ? SN_TX_WR : SN_RX_RD, SOCKET, data, 2U)) {
            pointer = w5500Ntp_Word(data);
            step = step == TX_POINTER ? TX_DATA : RX_HEADER;
        }
        break;
    case TX_DATA:
        if (exchange(pointer, TX_BUFFER | WRITE, query->packet, query->size)) {
            pointer += query->size;
            step = TX_ADVANCE;
        }
        break;
    case TX_ADVANCE:
        data[0] = (uint8_t)(pointer >> 8);
        data[1] = (uint8_t)pointer;
        if (exchange(SN_TX_WR, SOCKET | WRITE, data, 2U)) step = CLEAR_FLAGS;
        break;
    case CLEAR_FLAGS:
        data[0] = 0x1FU;
        if (exchange(SN_IR, SOCKET | WRITE, data, 1U)) step = SEND;
        break;
    case SEND:
        w5500Ntp_Command(exchange, CMD_SEND, SEND_RESULT);
        break;
    case SEND_RESULT:
        if (exchange(SN_IR, SOCKET, data, 1U)) {
            if (data[0] & 8U) step = RELEASE;
            else if (data[0] & 0x10U) {
                previous = UINT16_MAX;
                pollMs = nowMs;
                step = RX_SIZE;
            }
        }
        break;
    case RX_SIZE:
        if (exchange(SN_RX_RSR, SOCKET, data, 2U)) {
            uint16_t count = w5500Ntp_Word(data);
            if (count >= 8U && count == previous) step = RX_POINTER;
            if (!count) pollMs = nowMs;
            previous = count;
        }
        break;
    case RX_HEADER:
        if (exchange(pointer, RX_BUFFER, data, 8U)) {
            uint16_t count = w5500Ntp_Word(data + 6);
            if (memcmp(data, query->address, 4U) || w5500Ntp_Word(data + 4) != query->port
                || !count || count > previous - 8U || count > sizeof(query->packet)) {
                step = RELEASE;
            } else {
                length = count;
                step = RX_DATA;
            }
        }
        break;
    case RX_DATA:
        if (exchange((uint16_t)(pointer + 8U), RX_BUFFER, query->packet, length)) step = RELEASE;
        break;
    case RELEASE:
        w5500Ntp_Command(exchange, CMD_CLOSE, COMPLETE);
        break;
    case COMPLETE:
        w5500Ntp_Begin(NtpClient_Receive(length), nowMs);
        break;
    case COMMAND_WAIT:
        if (exchange(SN_CR, SOCKET, data, 1U) && !data[0]) step = afterCommand;
        break;
    }
}
