/*
 * Xmas Illumination network time.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w5500_ntp.h"
#include "ntp_client.h"
#include "http_api.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t dns[] = {192, 0, 2, 1};
static uint8_t peer[6];
static uint8_t reply[64];
static uint16_t length;
static uint32_t nowMs;
static bool wrongPeer;
static bool stalled;
static unsigned sends;

const uint8_t *W5500Dhcp_GetDns(void)
{
    return dns;
}

/** @brief Construct a compressed DNS answer or a v4 server response. */
static void test_Reply(uint8_t *packet, uint16_t size)
{
    ++sends;
    if (peer[5] == 53U) {
        const uint8_t answer[] = {0xC0,12,0,1,0,1,0,0,0,60,0,4,192,0,2,2};
        assert(!memcmp(peer, dns, 4) && size == 30U);
        assert(!memcmp(packet + 12, "\004pool\003ntp\003org\000\000\001\000\001", 18));
        memcpy(reply, packet, size);
        reply[2] = 0x81;
        reply[3] = 0x80;
        reply[7] = 1;
        memcpy(reply + size, answer, sizeof(answer));
        length = size + sizeof(answer);
    } else {
        assert(peer[5] == 123 && peer[3] == 2 && size == 48 && packet[0] == 0x23);
        memset(reply, 0, 48);
        reply[0] = 0x24;
        reply[1] = 2;
        memcpy(reply + 24, packet + 40, 8);
        /* 2024-02-29 00:00:00.500 UTC */
        uint32_t seconds = UINT32_C(2208988800) + UINT32_C(1709164800);
        for (unsigned i = 0; i < 4; ++i) reply[40 + i] = seconds >> (24 - 8 * i);
        reply[44] = 128;
        length = 48;
    }
}

/** @brief Simulate fresh socket rings with wrapping read and write pointers. */
static bool test_Exchange(uint16_t address, uint8_t control, uint8_t *data, uint16_t size)
{
    if (control == 0x4C) {
        if (address == 12) memcpy(peer, data, 6);
        if (address == 0x24) assert(!data[0] && data[1] == (peer[5] == 53 ? 26 : 44));
    } else if (control == 0x48) {
        memset(data, 0, size);
        switch (address) {
        case 1: data[0] = stalled; break;
        case 2: data[0] = 0x10; break;
        case 3: data[0] = 0x22; break;
        case 0x24:
        case 0x28: data[0] = 255; data[1] = 252; break;
        case 0x26: data[1] = length + 8; break;
        default: assert(false);
        }
    } else if (control == 0x54) {
        assert(address == 65532);
        test_Reply(data, size);
    } else {
        assert(control == 0x58);
        if (address == 65532) {
            assert(size == 8);
            memcpy(data, peer, 6);
            if (wrongPeer) ++data[3];
            data[6] = 0;
            data[7] = length;
        } else {
            assert(address == 4 && size == length);
            memcpy(data, reply, size);
        }
    }
    return true;
}

/** @brief Drive the task until success or a counted failure. */
static void test_Run(void)
{
    uint16_t failures = NtpClient_GetClock().failures;
    for (unsigned i = 0; i < 5100; ++i) {
        NtpClient_Process(++nowMs);
        if (W5500Ntp_IsDue(nowMs)) W5500Ntp_Process(nowMs, test_Exchange);
        NtpClock_TypeDef clock = NtpClient_GetClock();
        if (clock.failures != failures || (clock.synchronized && !clock.lastSyncAgeMs)) return;
    }
    assert(false);
}

/** @brief Check representation, method handling and GET/HEAD length agreement. */
static void test_Http(const char *expected)
{
    char buffer[HTTP_API_LIMIT + 1] = "GET /api/v1/rtc HTTP/1.0\r\n\r\n";
    uint16_t size = HttpApi_Process(buffer, strlen(buffer), nowMs, true);
    assert(strstr(buffer, "200 OK") && !strcmp(strstr(buffer, "\r\n\r\n") + 4, expected));
    assert(atoi(strstr(buffer, "Content-Length: ") + 16) == (int)strlen(expected));
    strcpy(buffer, "HEAD /api/v1/rtc HTTP/1.0\r\n\r\n");
    assert(HttpApi_Process(buffer, strlen(buffer), nowMs, true) == size - strlen(expected));
    assert(!strstr(buffer, "\r\n\r\n")[4]);
    strcpy(buffer, "POST /api/v1/rtc HTTP/1.0\r\n\r\n");
    assert(HttpApi_Process(buffer, strlen(buffer), nowMs, true) && strstr(buffer, "405 "));
}

int main(void)
{
    test_Http("{\"unix_time\":0,\"iso8601\":\"1970-01-01T00:00:00Z\","
              "\"synchronized\":false,\"last_sync_age_ms\":0,\"sync_failures\":0}");
    nowMs = UINT32_MAX - 100U;
    wrongPeer = true;
    test_Run();
    assert(sends == 1 && NtpClient_GetClock().failures == 1);
    wrongPeer = false;
    nowMs += 59999;
    NtpClient_Process(nowMs);
    assert(!W5500Ntp_IsDue(nowMs));
    test_Run();
    assert(sends == 3);
    test_Http("{\"unix_time\":1709164800,\"iso8601\":\"2024-02-29T00:00:00Z\","
              "\"synchronized\":true,\"last_sync_age_ms\":0,\"sync_failures\":0}");
    nowMs += 500;
    NtpClient_Process(nowMs);
    assert(NtpClient_GetClock().unixTime == 1709164801U);
    nowMs += 3599499;
    NtpClient_Process(nowMs);
    assert(!W5500Ntp_IsDue(nowMs));
    stalled = true;
    test_Run();
    assert(NtpClient_GetClock().failures == 1 && NtpClient_GetClock().synchronized);
    assert(NtpClient_GetClock().lastSyncAgeMs == 3605000U);

    /* Reject mismatched DNS ID, truncated answer and bad NTP headers/origins. */
    for (unsigned i = 0; i < 8; ++i) {
        nowMs += 60000;
        NtpClient_Process(nowMs);
        NtpQuery_TypeDef *query = NtpClient_Start(dns);
        assert(query);
        memcpy(peer, dns, 4);
        peer[5] = 53;
        test_Reply(query->packet, query->size);
        memcpy(query->packet, reply, length);
        if (i == 0) query->packet[0] ^= 1;
        if (i == 1) --length;
        query = NtpClient_Receive(length);
        if (i < 2) {
            assert(!query);
            continue;
        }
        assert(query);
        peer[5] = 123;
        peer[3] = 2;
        test_Reply(query->packet, query->size);
        memcpy(query->packet, reply, length);
        if (i == 2) query->packet[24] ^= 1;
        if (i == 3) query->packet[0] |= 0xC0;
        if (i == 4) query->packet[1] = 0;
        if (i == 5) query->packet[0] = 0x23;
        if (i == 6) --length;
        if (i == 7) memset(query->packet + 40, 0, 8);
        assert(!NtpClient_Receive(length));
    }
    assert(NtpClient_GetClock().failures == 9);

    /* Seconds field wraps in February 2036; a nonzero fraction is valid. */
    nowMs += 60000;
    NtpClient_Process(nowMs);
    NtpQuery_TypeDef *query = NtpClient_Start(dns);
    memcpy(peer, dns, 4);
    peer[5] = 53;
    test_Reply(query->packet, query->size);
    memcpy(query->packet, reply, length);
    query = NtpClient_Receive(length);
    assert(query);
    peer[5] = 123;
    peer[3] = 2;
    test_Reply(query->packet, query->size);
    memcpy(query->packet, reply, length);
    memset(query->packet + 40, 0, 4);
    assert(!NtpClient_Receive(length));
    test_Http("{\"unix_time\":2085978496,\"iso8601\":\"2036-02-07T06:28:16Z\","
              "\"synchronized\":true,\"last_sync_age_ms\":0,\"sync_failures\":0}");
    return 0;
}
