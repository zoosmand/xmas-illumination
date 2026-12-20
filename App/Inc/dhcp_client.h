/*
 * Xmas Illumination DHCPv4.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_DHCP_CLIENT_H
#define XMAS_DHCP_CLIENT_H

#include <stdbool.h>
#include <stdint.h>

#define DHCP_PACKET_CAPACITY 548U
#define DHCP_REQUEST_SIZE 300U

typedef enum {
    DHCP_SELECTING, DHCP_REQUESTING, DHCP_BOUND, DHCP_RENEWING, DHCP_REBINDING
} DhcpState_TypeDef;

typedef enum {
    DHCP_IGNORE, DHCP_OFFER, DHCP_ACK, DHCP_NAK
} DhcpReply_TypeDef;

/** Network fields are in wire order. Times are elapsed seconds from REQUEST. */
typedef struct {
    uint8_t address[4];  /* Assigned IPv4 address. */
    uint8_t mask[4];     /* Subnet mask. */
    uint8_t router[4];   /* First router or zero. */
    uint8_t dns[4];      /* First resolver or zero. */
    uint8_t server[4];   /* Server identifier. */
    uint32_t lifetime;   /* Lease seconds; UINT32_MAX means infinite. */
    uint32_t renew;      /* T1. */
    uint32_t rebind;     /* T2. */
} DhcpLease_TypeDef;

/** One task owns this context. No retained packet references. */
typedef struct {
    DhcpLease_TypeDef lease; /* Offer until ACK; active thereafter. */
    DhcpState_TypeDef state; /* Current protocol phase. */
    uint8_t mac[6];          /* Station address. */
    uint32_t xid;            /* Current transaction identifier. */
    uint32_t started;        /* First request of this exchange, seconds. */
    uint32_t acquired;       /* Start of active lease, seconds. */
    uint32_t sent;           /* Last transmission time, seconds. */
    uint32_t delay;          /* Retransmission interval, seconds; zero if due. */
} DhcpClient_TypeDef;

/**
 * @brief Start acquisition. All calls are bounded and task-only.
 * @param client (DhcpClient_TypeDef*) Writable non-null context.
 * @param mac (const uint8_t*) Six readable station bytes, copied.
 * @param seed (uint32_t) Initial transaction identifier seed.
 */
void DhcpClient_Init(DhcpClient_TypeDef *client, const uint8_t *mac, uint32_t seed);

/**
 * @brief Check before using an assigned address, even during socket transfers.
 * @param client (const DhcpClient_TypeDef*) Initialized context.
 * @param seconds (uint32_t) Monotonic time in seconds, may wrap.
 * @retval (bool) True when the lease must be discarded immediately.
 */
bool DhcpClient_Expired(const DhcpClient_TypeDef *client, uint32_t seconds);

/**
 * @brief Advance timers and build a packet only when the socket can send.
 * @param client (DhcpClient_TypeDef*) Initialized context with no expired lease.
 * @param seconds (uint32_t) Monotonic time in seconds.
 * @param packet (uint8_t*) Caller-owned output of DHCP_REQUEST_SIZE bytes.
 * @retval (bool) True to send; unicast only in DHCP_RENEWING.
 */
bool DhcpClient_Prepare(DhcpClient_TypeDef *client, uint32_t seconds, uint8_t *packet);

/**
 * @brief Validate a server datagram and advance the exchange.
 * @param client (DhcpClient_TypeDef*) Initialized context.
 * @param packet (const uint8_t*) Caller-owned UDP payload from port 67.
 * @param length (uint16_t) Payload bytes, at most DHCP_PACKET_CAPACITY.
 * @retval (DhcpReply_TypeDef) On NAK discard the address and restart.
 */
DhcpReply_TypeDef DhcpClient_Receive(DhcpClient_TypeDef *client,
                                    const uint8_t *packet, uint16_t length);

#endif
