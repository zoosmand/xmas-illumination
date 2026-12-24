/*
 * Xmas Illumination DHCPv4.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdio.h>
#include "../Core/Src/w5500_dhcp.c"
#include "../Core/Src/w5500_probe.c"

/* Emulate W5500 socket 0 at the SPI byte boundary, including ring wrap. */
static uint8_t common[64], socket0[64], tx[2048], rx[2048];
static uint8_t request[300];
static uint32_t now = UINT32_MAX - 500U;
static unsigned sends;
static uint8_t command;
static bool stuckCommand;
static bool sendTimeout;
static uint8_t offeredHost = 55U;
static const uint8_t mac[] = {0x0E, 0x43, 0x81, 0xEB, 3, 0x95};
static uint8_t ip[] = {10, 121, 10, 55};
static const uint8_t server[] = {10, 121, 10, 1};

/** @brief Read one simulated socket word. */
static uint16_t test_Word(unsigned offset)
{
    return socket0[offset] * 256U + socket0[offset + 1U];
}

/** @brief Write one simulated socket word. */
static void test_Set(unsigned offset, uint16_t value)
{
    socket0[offset] = value >> 8;
    socket0[offset + 1U] = (uint8_t)value;
}

/** @brief Handle commands at the socket command register, not the client API. */
static void test_Command(uint8_t value)
{
    if (stuckCommand) {
        socket0[1] = value;
        return;
    }
    switch (value) {
    case 1:
        assert(socket0[0] == 2U && test_Word(4) == 68U);
        assert(!memcmp(common + 9, mac, 6U));
        socket0[3] = 0x22U;
        test_Set(0x20, 2048U);
        test_Set(0x24, 65500U);
        test_Set(0x28, 65500U);
        break;
    case 0x20:
    case 0x21:
        assert(test_Word(0x10) == 67U);
        for (unsigned i = 0; i < sizeof(request); ++i) {
            request[i] = tx[(test_Word(0x24) - sizeof(request) + i) & 2047U];
        }
        assert(request[0] == 1U && !memcmp(request + 28, mac, 6U));
        assert(request[240] == 53U && request[241] == 1U);
        command = value;
        ++sends;
        socket0[2] |= sendTimeout ? 8U : 0x10U;
        break;
    case 0x10:
        socket0[3] = 0U;
        break;
    case 0x40:
        test_Set(0x26, 0U);
        break;
    default:
        assert(false);
    }
}

/** @brief Shift one VDM byte; reads and writes must use the correct block. */
static uint8_t test_Shift(uint8_t value)
{
    static uint16_t address;
    static uint8_t control;
    assert(GPIOB->BSRR == (1UL << 28));
    if (sent == 1U) address = (uint16_t)value << 8;
    else if (sent == 2U) address |= value;
    else if (sent == 3U) control = value;
    else {
        const uint16_t offset = address++;
        if (control == 0x14U) tx[offset & 2047U] = value;
        else if (control == 0x18U) return rx[offset & 2047U];
        else {
            assert(offset < 64U);
            switch (control) {
            case 0: return common[offset];
            case 4: common[offset] = value; break;
            case 8: return socket0[offset];
            case 12:
                if (offset == 1U) test_Command(value);
                else if (offset == 2U) socket0[2] &= ~value;
                else socket0[offset] = value;
                break;
            default: assert(false);
            }
        }
    }
    return 0U;
}

/** @brief Give the SPI fake one ready byte per pass, enforcing the pass cap. */
static void test_Tick(void)
{
    ++now;
    unsigned passes = 0U;
    bool again;
    do {
        assert(++passes <= 9U);
        again = W5500Probe_Process(now);
        SPI2->SR = SPI_SR_TXE;
        if (pending && GPIOB->BSRR == (1UL << 28)) {
            SPI2->DR = test_Shift((uint8_t)SPI2->DR);
            SPI2->SR |= SPI_SR_RXNE;
        }
    } while (again);
}

/** @brief Bound all simulated waits. */
#define WAIT_FOR(condition, limit) do { \
    unsigned remaining = (limit); \
    while (!(condition)) { assert(remaining--); test_Tick(); } \
} while (0)

/** @brief Queue one BOOTREPLY with configurable options and source port. */
static void test_Reply(uint8_t type, uint8_t port, uint16_t size)
{
    uint8_t reply[8 + 600] = {10, 121, 10, 1, 0, port, (uint8_t)(size >> 8), (uint8_t)size};
    uint8_t *p = reply + 8;
    memcpy(p, request, 240U);
    p[0] = 2U;
    memcpy(p + 16, ip, 4U);
    p[19] = offeredHost;
    const uint8_t options[] = {
        53, 1, type, 54, 4, 10, 121, 10, 1, 1, 4, 255, 255, 255, 0,
        3, 4, 10, 121, 10, 1, 6, 4, 10, 121, 10, 1,
        51, 4, 0, 0, 0, 16, 58, 4, 0, 0, 0, 6, 59, 4, 0, 0, 0, 12, 255
    };
    memcpy(p + 240, options, sizeof(options));
    assert(!test_Word(0x26) && size <= 600U);
    for (unsigned i = 0; i < size + 8U; ++i) {
        rx[(test_Word(0x28) + i) & 2047U] = reply[i];
    }
    test_Set(0x26, size + 8U);
}

/** @brief Verify broadcast selection, ACK and register readback. */
static void test_Bind(void)
{
    assert(command == 0x21 && request[242] == 1U && request[10] == 0x80);
    for (unsigned i = 6; i < 16; ++i) assert(socket0[i] == 255U);
    unsigned before = sends;
    test_Reply(2, 67, 300);
    WAIT_FOR(sends > before, 1000U);
    assert(request[242] == 3U && request[243] == 50U && request[249] == 54U);
    assert(!memcmp(request + 245, ip, 4U) && !memcmp(request + 251, server, 4U));
    assert(!ipv4Ready);
    test_Reply(5, 67, 548);
    WAIT_FOR(ipv4Ready, 1000U);
    assert(!memcmp(common + 1, server, 4U) && !memcmp(common + 15, ip, 4U));
    assert(!memcmp(common + 5, "\xff\xff\xff\0", 4U));
    assert(!memcmp(client.lease.dns, server, 4U));
    assert(!memcmp(W5500Dhcp_GetAddress(), ip, 4U));
    assert(W5500Probe_GetLink() & 1U);
    assert(client.lease.renew == 6U && client.lease.rebind == 12U);
}

/** @brief Reject unrelated, truncated and malformed replies without changing state. */
static void test_Invalid(void)
{
    const uint16_t sizes[] = {300, 600, 242, 260, 300, 300, 300};
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i) {
        test_Reply(2, i ? 67U : 68U, sizes[i]);
        if (i >= 4U) {
            const unsigned offsets[] = {4, 28, 236};
            rx[(test_Word(0x28) + 8U + offsets[i - 4U]) & 2047U] ^= 1U;
        }
        WAIT_FOR(!test_Word(0x26) && step == IDLE, 500U);
        assert(client.state == DHCP_SELECTING && !ipv4Ready);
    }
}

/** @brief Exercise DORA, renew, rebind, expiry, link loss, NAK and a stuck socket. */
int main(void)
{
    common[0x39] = 4;
    common[0x2E] = 0xBF;
    SPI2->SR = SPI_SR_TXE;
    W5500Probe_Init(now);
    WAIT_FOR(sends == 1U, 1000U);
    test_Invalid();
    WAIT_FOR(sends == 2U, 5000U); /* No server: retry, not a static fallback. */
    test_Bind();
    WAIT_FOR(client.state == DHCP_RENEWING && command == 0x20, 7000U);
    assert(ipv4Ready && !memcmp(request + 12, ip, 4U) && !request[10]);
    assert(!memcmp(socket0 + 12, server, 4U));
    offeredHost = 56U;
    test_Reply(5, 67, 300);
    WAIT_FOR(!test_Word(0x26) && step == IDLE, 500U);
    assert(ipv4Ready && client.state == DHCP_RENEWING && client.lease.address[3] == 55U);
    offeredHost = 55U;
    test_Reply(5, 67, 300);
    WAIT_FOR(client.state == DHCP_BOUND && ipv4Ready, 1000U);
    sendTimeout = true;
    WAIT_FOR(step == CLOSE, 7000U);
    assert(ipv4Ready);
    sendTimeout = false;
    WAIT_FOR(client.state == DHCP_REBINDING && command == 0x21, 13000U);
    assert(ipv4Ready && !memcmp(request + 12, ip, 4U));
    WAIT_FOR(!ipv4Ready, 5000U);
    assert(w5500Probe.state == PROBE_RESET && step == STOPPED);
    assert(!W5500Dhcp_GetAddress() && !W5500Probe_GetLink());
    unsigned before = sends;
    WAIT_FOR(sends > before, 1000U);
    test_Bind();
    common[0x2E] = 0xBA;
    WAIT_FOR(!ipv4Ready, 1300U);
    WAIT_FOR(w5500Probe.valid && !(w5500Probe.phy & 1U), 500U);
    before = sends;
    common[0x2E] = 0xBF;
    ip[3] = offeredHost = 66U;
    WAIT_FOR(sends > before, 1500U);
    test_Bind();
    WAIT_FOR(client.state == DHCP_RENEWING && command == 0x20, 7000U);
    test_Reply(6, 67, 300);
    WAIT_FOR(step == STOPPED, 1000U);
    assert(!ipv4Ready);
    before = sends;
    WAIT_FOR(sends > before, 1500U);
    test_Bind();
    common[15] = 0U; /* Module lost its IP despite link remaining up. */
    WAIT_FOR(step == STOPPED, 1500U);
    assert(!ipv4Ready);
    stuckCommand = true;
    WAIT_FOR(step == COMMAND_WAIT, 500U);
    WAIT_FOR(step == STOPPED, 5100U);
    assert(!ipv4Ready);
    assert(dhcpRestarts == 4U);
    puts("W5500 DHCP passed");
    return 0;
}
