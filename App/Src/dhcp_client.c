/*
 * Xmas Illumination DHCPv4.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "dhcp_client.h"
#include <string.h>

static const uint8_t cookie[] = {99U, 130U, 83U, 99U};

/** @brief Decode an unaligned network-order word. */
static uint32_t dhcp_Read(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
           | ((uint32_t)p[2] << 8) | p[3];
}

void DhcpClient_Init(DhcpClient_TypeDef *client, const uint8_t *mac, uint32_t seed)
{
    memset(client, 0, sizeof(*client));
    memcpy(client->mac, mac, 6U);
    client->xid = seed;
}

bool DhcpClient_Expired(const DhcpClient_TypeDef *client, uint32_t seconds)
{
    return client->state >= DHCP_BOUND && client->lease.lifetime != UINT32_MAX
           && seconds - client->acquired >= client->lease.lifetime;
}

/** @brief Advance T1/T2 independently of reply and retransmission timers. */
static void dhcp_Advance(DhcpClient_TypeDef *client, uint32_t seconds)
{
    const uint32_t age = seconds - client->acquired;
    if (client->state == DHCP_BOUND && client->lease.lifetime != UINT32_MAX
        && age >= client->lease.renew) {
        client->state = DHCP_RENEWING;
        client->delay = 0U;
        client->started = seconds;
        ++client->xid;
    }
    if (client->state == DHCP_RENEWING && age >= client->lease.rebind) {
        client->state = DHCP_REBINDING;
        client->delay = 0U;
    }
    if (client->state == DHCP_REQUESTING && seconds - client->started >= 60U) {
        client->state = DHCP_SELECTING;
        client->delay = 0U;
        ++client->xid;
    }
}

bool DhcpClient_Prepare(DhcpClient_TypeDef *client, uint32_t seconds, uint8_t *packet)
{
    dhcp_Advance(client, seconds);
    if (client->state == DHCP_BOUND || seconds - client->sent < client->delay) {
        return false;
    }
    if (client->delay == 0U && client->state <= DHCP_REQUESTING) {
        client->started = seconds;
    }
    client->delay = client->delay == 0U ? 4U : client->delay * 2U;
    if (client->delay > 64U) {
        client->delay = 64U;
    }
    client->sent = seconds;
    memset(packet, 0, DHCP_REQUEST_SIZE);
    packet[0] = 1U; /* BOOTREQUEST, Ethernet, six address bytes. */
    packet[1] = 1U;
    packet[2] = 6U;
    for (unsigned i = 0U; i < 4U; ++i) {
        packet[4U + i] = (uint8_t)(client->xid >> (24U - 8U * i));
    }
    uint32_t elapsed = seconds - client->started;
    if (elapsed > UINT16_MAX) {
        elapsed = UINT16_MAX;
    }
    packet[8] = (uint8_t)(elapsed >> 8);
    packet[9] = (uint8_t)elapsed;
    if (client->state >= DHCP_RENEWING) {
        memcpy(packet + 12, client->lease.address, 4U);
    } else {
        packet[10] = 0x80U; /* Cannot receive unicast until SIPR is assigned. */
    }
    memcpy(packet + 28, client->mac, 6U);
    memcpy(packet + 236, cookie, sizeof(cookie));
    uint8_t *option = packet + 240;
    *option++ = 53U;
    *option++ = 1U;
    *option++ = client->state == DHCP_SELECTING ? 1U : 3U;
    if (client->state == DHCP_REQUESTING) {
        *option++ = 50U;
        *option++ = 4U;
        memcpy(option, client->lease.address, 4U);
        option += 4;
        *option++ = 54U;
        *option++ = 4U;
        memcpy(option, client->lease.server, 4U);
        option += 4;
    }
    static const uint8_t parameters[] = {55U, 6U, 1U, 3U, 6U, 51U, 58U, 59U, 255U};
    memcpy(option, parameters, sizeof(parameters));
    return true;
}

/** @brief Parse bounded TLVs into a candidate, never mutate an active lease. */
static uint8_t dhcp_Options(const uint8_t *p, const uint8_t *end, DhcpLease_TypeDef *lease)
{
    uint8_t type = 0U;
    while (p < end) {
        const uint8_t code = *p++;
        if (code == 255U) return type;
        if (code == 0U) continue;
        if (p == end) return 0U;
        const uint8_t size = *p++;
        if (end - p < size) return 0U;
        switch (code) {
        case 53:
            if (size != 1U || type != 0U) return 0U;
            type = p[0];
            break;
        case 54:
            if (size != 4U || dhcp_Read(lease->server)) return 0U;
            memcpy(lease->server, p, 4U);
            break;
        case 1:
            if (size != 4U) return 0U;
            memcpy(lease->mask, p, 4U);
            break;
        case 3:
        case 6:
            if (!size || size % 4U) return 0U;
            memcpy(code == 3U ? lease->router : lease->dns, p, 4U);
            break;
        case 51:
        case 58:
        case 59:
            if (size != 4U) return 0U;
            if (code == 51U) lease->lifetime = dhcp_Read(p);
            if (code == 58U) lease->renew = dhcp_Read(p);
            if (code == 59U) lease->rebind = dhcp_Read(p);
            break;
        default:
            break;
        }
        p += size;
    }
    return 0U;
}

/** @brief Limit this Ethernet client to usable unicast addresses. */
static bool dhcp_Unicast(const uint8_t *ip)
{
    return ip[0] != 0U && ip[0] != 127U && ip[0] < 224U;
}

DhcpReply_TypeDef DhcpClient_Receive(DhcpClient_TypeDef *client,
                                    const uint8_t *packet, uint16_t length)
{
    if (length < 241U || length > DHCP_PACKET_CAPACITY || !client->delay
        || packet[0] != 2U || packet[1] != 1U || packet[2] != 6U
        || dhcp_Read(packet + 4) != client->xid
        || memcmp(packet + 28, client->mac, 6U)
        || memcmp(packet + 236, cookie, sizeof(cookie))) {
        return DHCP_IGNORE;
    }
    DhcpLease_TypeDef lease = {0};
    const uint8_t type = dhcp_Options(packet + 240, packet + length, &lease);
    if (!dhcp_Unicast(lease.server)) return DHCP_IGNORE;
    memcpy(lease.address, packet + 16, 4U);
    if (client->state == DHCP_SELECTING) {
        if (type != 2U || !dhcp_Unicast(lease.address)) return DHCP_IGNORE;
        client->lease = lease;
        client->state = DHCP_REQUESTING;
        client->delay = 0U;
        return DHCP_OFFER;
    }
    if (client->state != DHCP_REBINDING && memcmp(client->lease.server, lease.server, 4U)) {
        return DHCP_IGNORE;
    }
    if (type == 6U) return DHCP_NAK;
    const uint32_t hostMask = ~dhcp_Read(lease.mask);
    const uint32_t host = dhcp_Read(lease.address) & hostMask;
    if (type != 5U || memcmp(client->lease.address, lease.address, 4U)
        || !host || host == hostMask || hostMask == UINT32_MAX
        || (hostMask & (hostMask + 1U)) || lease.lifetime < 4U) {
        return DHCP_IGNORE;
    }
    if (!lease.renew || lease.renew >= lease.rebind || lease.rebind >= lease.lifetime) {
        lease.renew = lease.lifetime / 2U;
        lease.rebind = lease.lifetime - (lease.lifetime + 7ULL) / 8U;
    }
    client->lease = lease;
    client->acquired = client->started;
    client->state = DHCP_BOUND;
    client->delay = 0U;
    return DHCP_ACK;
}
