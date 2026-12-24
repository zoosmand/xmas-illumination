/*
 * Xmas Illumination DHCPv4.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w5500_dhcp.h"
#include "dhcp_client.h"
#include <string.h>

/* W5500 variable-length mode, socket 0, reset-default 2 KiB rings. */
enum {
    COMMON = 0x00, SOCKET = 0x08, TX_BUFFER = 0x10, RX_BUFFER = 0x18, WRITE = 4,
    SN_MR = 0, SN_CR = 1, SN_IR = 2, SN_SR = 3, SN_PORT = 4, SN_DHAR = 6,
    SN_TX_FSR = 0x20, SN_TX_WR = 0x24, SN_RX_RSR = 0x26, SN_RX_RD = 0x28,
    CMD_OPEN = 1, CMD_CLOSE = 0x10, CMD_SEND = 0x20, CMD_SEND_MAC = 0x21,
    CMD_RECV = 0x40, SEND_OK = 0x10, SEND_TIMEOUT = 8, UDP_OPEN = 0x22
};

typedef enum {
    STOPPED, CONFIGURE, VERIFY, MODE, PORT, OPEN, STATUS, IDLE, DESTINATION,
    TX_SPACE, TX_POINTER, TX_DATA, TX_ADVANCE, CLEAR_FLAGS, SEND, SEND_RESULT,
    CLOSE, RX_SIZE, RX_POINTER, RX_HEADER, RX_DATA, RX_ADVANCE, RELEASE,
    ACCEPT, COMMAND_WAIT, FAILED
} SocketStep_TypeDef;

static DhcpClient_TypeDef client;
static SocketStep_TypeDef step;
static SocketStep_TypeDef afterCommand;
static volatile bool ipv4Ready; /* Debugger: true only after register readback. */
static uint8_t packet[DHCP_PACKET_CAPACITY];
static uint8_t fields[18]; /* GAR, SUBR, SHAR and SIPR are consecutive. */
static uint8_t data[18];
static uint16_t pointer;
static uint16_t count;
static uint16_t previous;
static bool receive;
static uint32_t previousMs;
static uint32_t seconds;
static uint32_t progressMs;
static uint32_t pollMs;
static uint32_t verifiedMs;
static volatile uint32_t dhcpRestarts; /* Expiry, NAK, lost registers or socket stall. */
static uint32_t generation;

/** @brief Decode one big-endian socket register pair. */
static uint16_t w5500Dhcp_Word(const uint8_t *p)
{
    return ((uint16_t)p[0] << 8) | p[1];
}

void W5500Dhcp_Start(const uint32_t *uid, uint32_t nowMs)
{
    /* FNV-1a over the 12 little-endian UID bytes. Not a secret or credential. */
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned i = 0U; i < 12U; ++i) {
        hash ^= (uint8_t)(uid[i / 4U] >> (8U * (i % 4U)));
        hash *= UINT64_C(1099511628211);
    }
    memset(fields, 0, sizeof(fields));
    for (unsigned i = 0U; i < 6U; ++i) {
        fields[8U + i] = (uint8_t)(hash >> (8U * (5U - i)));
    }
    fields[8] = (fields[8] & 0xFCU) | 2U;
    DhcpClient_Init(&client, fields + 8, (uint32_t)hash ^ nowMs ^ (++generation * 65537U));
    ipv4Ready = false;
    previousMs = progressMs = pollMs = nowMs;
    seconds = 0U;
    step = CONFIGURE;
}

const uint8_t *W5500Dhcp_GetAddress(void)
{
    return ipv4Ready ? client.lease.address : NULL;
}

const uint8_t *W5500Dhcp_GetDns(void)
{
    return client.lease.dns;
}

bool W5500Dhcp_IsReady(void)
{
    return ipv4Ready;
}

void W5500Dhcp_Stop(void)
{
    ipv4Ready = false;
    step = STOPPED;
}

bool W5500Dhcp_ResetRequired(uint32_t nowMs)
{
    if (step == STOPPED) return false;
    const uint32_t elapsed = (nowMs - previousMs) / 1000U;
    previousMs += elapsed * 1000U;
    seconds += elapsed;
    if (step == FAILED || DhcpClient_Expired(&client, seconds)
        || (step != IDLE && nowMs - progressMs >= 5000U)) {
        ++dhcpRestarts;
        return true;
    }
    return false;
}

/** @brief Read changing counters twice; never spin on an unstable register. */
static bool w5500Dhcp_Stable(W5500Exchange_TypeDef exchange, uint16_t offset)
{
    if (!exchange(offset, SOCKET, data, 2U)) return false;
    const uint16_t value = w5500Dhcp_Word(data);
    if (value > 2048U || value != previous) {
        previous = value;
        return false;
    }
    return true;
}

/** @brief Wait for the W5500 to consume each socket command before proceeding. */
static void w5500Dhcp_Command(W5500Exchange_TypeDef exchange, uint8_t command,
                              SocketStep_TypeDef next)
{
    data[0] = command;
    if (exchange(SN_CR, SOCKET | WRITE, data, 1U)) {
        step = COMMAND_WAIT;
        afterCommand = next;
    }
}

/** @brief Consume only complete replies; malformed datagrams are drained. */
static void w5500Dhcp_Accept(void)
{
    step = IDLE;
    if (!receive) return;
    switch (DhcpClient_Receive(&client, packet, count)) {
    case DHCP_ACK:
        memcpy(fields, client.lease.router, 4U);
        memcpy(fields + 4, client.lease.mask, 4U);
        memcpy(fields + 14, client.lease.address, 4U);
        ipv4Ready = false;
        step = CONFIGURE;
        break;
    case DHCP_NAK:
        ipv4Ready = false;
        step = FAILED;
        break;
    default:
        break;
    }
}

void W5500Dhcp_Process(uint32_t nowMs, W5500Exchange_TypeDef exchange)
{
    const SocketStep_TypeDef before = step;
    switch (step) {
    case CONFIGURE:
        if (exchange(1U, COMMON | WRITE, fields, sizeof(fields))) step = VERIFY;
        break;
    case VERIFY:
        if (exchange(1U, COMMON, data, sizeof(fields))) {
            if (memcmp(data, fields, sizeof(fields))) {
                step = FAILED;
            } else if (client.state >= DHCP_BOUND) {
                verifiedMs = nowMs;
                step = STATUS;
            } else {
                step = MODE;
            }
        }
        break;
    case MODE:
        data[0] = 2U; /* UDP */
        if (exchange(SN_MR, SOCKET | WRITE, data, 1U)) step = PORT;
        break;
    case PORT:
        data[0] = 0U;
        data[1] = 68U;
        if (exchange(SN_PORT, SOCKET | WRITE, data, 2U)) step = OPEN;
        break;
    case OPEN:
        w5500Dhcp_Command(exchange, CMD_OPEN, STATUS);
        break;
    case STATUS:
        if (exchange(SN_SR, SOCKET, data, 1U)) {
            if (data[0] == UDP_OPEN) {
                ipv4Ready = client.state >= DHCP_BOUND;
                step = IDLE;
            } else if (ipv4Ready) {
                step = FAILED;
            }
        }
        break;
    case IDLE:
        if (DhcpClient_Prepare(&client, seconds, packet)) {
            memset(data, 0xFF, 10U); /* Broadcast DHAR and DIPR before binding. */
            if (client.state == DHCP_RENEWING) memcpy(data + 6, client.lease.server, 4U);
            data[10] = 0U;
            data[11] = 67U;
            step = DESTINATION;
        } else if (ipv4Ready && nowMs - verifiedMs >= 1000U) {
            /* A module-only reset can leave PHY link up but erase SIPR. */
            step = VERIFY;
        } else if (nowMs - pollMs >= 100U) {
            pollMs = nowMs;
            previous = UINT16_MAX;
            step = RX_SIZE;
        }
        break;
    case DESTINATION:
        if (exchange(SN_DHAR, SOCKET | WRITE, data, 12U)) {
            previous = UINT16_MAX;
            step = TX_SPACE;
        }
        break;
    case TX_SPACE:
        if (w5500Dhcp_Stable(exchange, SN_TX_FSR) && previous >= DHCP_REQUEST_SIZE) {
            step = TX_POINTER;
        }
        break;
    case TX_POINTER:
    case RX_POINTER:
        if (exchange(step == TX_POINTER ? SN_TX_WR : SN_RX_RD, SOCKET, data, 2U)) {
            pointer = w5500Dhcp_Word(data);
            step = step == TX_POINTER ? TX_DATA : RX_HEADER;
        }
        break;
    case TX_DATA:
        if (exchange(pointer, TX_BUFFER | WRITE, packet, DHCP_REQUEST_SIZE)) {
            pointer += DHCP_REQUEST_SIZE;
            step = TX_ADVANCE;
        }
        break;
    case TX_ADVANCE:
    case RX_ADVANCE:
        data[0] = (uint8_t)(pointer >> 8);
        data[1] = (uint8_t)pointer;
        if (exchange(step == TX_ADVANCE ? SN_TX_WR : SN_RX_RD, SOCKET | WRITE, data, 2U)) {
            step = step == TX_ADVANCE ? CLEAR_FLAGS : RELEASE;
        }
        break;
    case CLEAR_FLAGS:
        data[0] = SEND_OK | SEND_TIMEOUT;
        if (exchange(SN_IR, SOCKET | WRITE, data, 1U)) step = SEND;
        break;
    case SEND:
        w5500Dhcp_Command(exchange, client.state == DHCP_RENEWING ? CMD_SEND : CMD_SEND_MAC,
                          SEND_RESULT);
        break;
    case SEND_RESULT:
        if (exchange(SN_IR, SOCKET, data, 1U)) {
            if (data[0] & SEND_TIMEOUT) step = CLOSE;
            else if (data[0] & SEND_OK) step = IDLE;
        }
        break;
    case CLOSE:
        /* ARP failure during renewal must not discard an unexpired lease. */
        w5500Dhcp_Command(exchange, CMD_CLOSE, MODE);
        break;
    case RX_SIZE:
        if (w5500Dhcp_Stable(exchange, SN_RX_RSR)) {
            if (previous == 0U) step = IDLE;
            else if (previous >= 8U) step = RX_POINTER;
        }
        break;
    case RX_HEADER:
        if (exchange(pointer, RX_BUFFER, data, 8U)) {
            count = w5500Dhcp_Word(data + 6);
            if (count > previous - 8U) {
                step = CLOSE;
                break;
            }
            receive = w5500Dhcp_Word(data + 4) == 67U && count >= 241U
                      && count <= DHCP_PACKET_CAPACITY;
            pointer += 8U + count;
            step = receive ? RX_DATA : RX_ADVANCE;
        }
        break;
    case RX_DATA:
        if (exchange((uint16_t)(pointer - count), RX_BUFFER, packet, count)) step = RX_ADVANCE;
        break;
    case RELEASE:
        w5500Dhcp_Command(exchange, CMD_RECV, ACCEPT);
        break;
    case ACCEPT:
        w5500Dhcp_Accept();
        break;
    case COMMAND_WAIT:
        if (exchange(SN_CR, SOCKET, data, 1U) && data[0] == 0U) step = afterCommand;
        break;
    case FAILED:
    case STOPPED:
        break;
    }
    if (before != step) progressMs = nowMs;
}
