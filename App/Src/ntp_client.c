/*
 * Xmas Illumination network time.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ntp_client.h"
#include <string.h>

static NtpClock_TypeDef clockUtc;
static NtpQuery_TypeDef query;
static uint32_t tickMs;
static uint32_t fractionMs;
static uint32_t remainingMs;
static uint32_t sequence;
static uint16_t dnsId;
static uint8_t timestamp[8];
static const uint8_t question[] = "\004pool\003ntp\003org\000\000\001\000\001";

void NtpClient_Process(uint32_t nowMs)
{
    uint32_t elapsed = nowMs - tickMs;
    tickMs = nowMs;
    remainingMs = elapsed >= remainingMs ? 0U : remainingMs - elapsed;
    if (clockUtc.synchronized) {
        uint32_t age = clockUtc.lastSyncAgeMs;
        clockUtc.lastSyncAgeMs = elapsed > UINT32_MAX - age ? UINT32_MAX : age + elapsed;
    }
    fractionMs += elapsed % 1000U;
    clockUtc.unixTime += elapsed / 1000U + fractionMs / 1000U;
    fractionMs %= 1000U;
}

NtpClock_TypeDef NtpClient_GetClock(void)
{
    return clockUtc;
}

/** @brief Decode big-endian wire values. */
static uint32_t ntpClient_Read(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/** @brief Exclude unspecified, loopback, multicast and reserved destinations. */
static bool ntpClient_Unicast(const uint8_t *address)
{
    return address[0] && address[0] != 127U && address[0] < 224U;
}

/** @brief Preserve holdover on failure and limit retries to one per minute. */
static NtpQuery_TypeDef *ntpClient_Fail(void)
{
    remainingMs = 60000U;
    if (clockUtc.failures < UINT16_MAX) ++clockUtc.failures;
    return NULL;
}

NtpQuery_TypeDef *NtpClient_Start(const uint8_t *dns)
{
    if (remainingMs) return NULL;
    if (!ntpClient_Unicast(dns)) return ntpClient_Fail();
    memcpy(query.address, dns, 4U);
    query.port = 53U;
    query.size = 12U + sizeof(question) - 1U;
    dnsId = (uint16_t)(++sequence ^ tickMs);
    for (unsigned i = 0; i < 4U; ++i) {
        timestamp[i] = (uint8_t)(tickMs >> (24U - 8U * i));
        timestamp[i + 4] = (uint8_t)(sequence >> (24U - 8U * i));
    }
    memset(query.packet, 0, 12U);
    query.packet[0] = (uint8_t)(dnsId >> 8);
    query.packet[1] = (uint8_t)dnsId;
    query.packet[2] = 1U; /* Recursion desired. */
    query.packet[5] = 1U;
    memcpy(query.packet + 12, question, sizeof(question) - 1U);
    return &query;
}

/** @brief Require a direct IN A answer for the echoed question. Never chase pointers. */
static bool ntpClient_Resolve(uint16_t size)
{
    const uint8_t *p = query.packet;
    if (size < query.size || size > sizeof(query.packet)
        || p[0] != (dnsId >> 8) || p[1] != (uint8_t)dnsId
        || (p[2] & 0xFAU) != 0x80U || (p[3] & 0x0FU)
        || p[4] || p[5] != 1U || !(p[6] || p[7])
        || memcmp(p + 12, question, sizeof(question) - 1U)) return false;

    p += query.size;
    size -= query.size;
    if (size >= 2U && p[0] == 0xC0U && p[1] == 12U) {
        p += 2;
        size -= 2U;
    } else {
        const unsigned nameSize = sizeof(question) - 5U;
        if (size < nameSize || memcmp(p, question, nameSize)) return false;
        p += nameSize;
        size -= nameSize;
    }
    if (size < 14U || ntpClient_Read(p) != 0x00010001U || p[8] || p[9] != 4U
        || !ntpClient_Unicast(p + 10)) return false;
    memcpy(query.address, p + 10, 4U);
    return true;
}

NtpQuery_TypeDef *NtpClient_Receive(uint16_t size)
{
    uint8_t *p = query.packet;
    if (query.port == 53U) {
        if (!ntpClient_Resolve(size)) return ntpClient_Fail();
        query.port = 123U;
        query.size = 48U;
        memset(p, 0, query.size);
        p[0] = 0x23U; /* NTPv4 client, opaque transmit timestamp for correlation. */
        memcpy(p + 40, timestamp, 8U);
        return &query;
    }

    if (size != 48U || (p[0] >> 6) == 3U || (p[0] & 0x3FU) != 0x24U
        || !p[1] || p[1] >= 16U || memcmp(p + 24, timestamp, 8U)
        || !(ntpClient_Read(p + 40) || ntpClient_Read(p + 44))) return ntpClient_Fail();

    /* Unsigned epoch subtraction unfolds the 2036 rollover into Unix 1970..2106. */
    uint32_t seconds = ntpClient_Read(p + 40) - UINT32_C(2208988800);
    if (seconds < UINT32_C(1704067200)) return ntpClient_Fail(); /* Before 2024. */
    clockUtc = (NtpClock_TypeDef){.unixTime = seconds, .synchronized = true};
    fractionMs = ((uint64_t)ntpClient_Read(p + 44) * 1000U) >> 32;
    remainingMs = 3600000U;
    return NULL;
}
