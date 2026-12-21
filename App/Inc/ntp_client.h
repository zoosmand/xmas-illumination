/*
 * Xmas Illumination network time.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_NTP_CLIENT_H
#define XMAS_NTP_CLIENT_H

#include <stdint.h>
#include <stdbool.h>

/** Application-task UTC snapshot. No persistent clock or interrupt access. */
typedef struct {
    uint32_t unixTime;      /* Seconds since 1970 UTC; uptime before first sync. */
    uint32_t lastSyncAgeMs; /* Zero before sync, saturates at UINT32_MAX. */
    uint16_t failures;      /* Consecutive unsuccessful attempts. */
    bool synchronized;     /* At least one successful sync this boot. */
} NtpClock_TypeDef;

/** Single outstanding UDP query. Borrowed by the transport until completion. */
typedef struct {
    uint8_t address[4];  /* Peer IPv4 address. */
    uint16_t port;       /* Peer port in host order. */
    uint16_t size;       /* Request payload bytes. */
    uint8_t packet[512]; /* Reuse for the reply, no EDNS. */
} NtpQuery_TypeDef;

/** @brief Advance clock and retry timer at the wrapping millisecond tick, even offline. */
void NtpClient_Process(uint32_t nowMs);

/** @brief Return current task-owned UTC snapshot by value without I/O. */
NtpClock_TypeDef NtpClient_GetClock(void);

/** @brief Start a due lookup using four lease DNS bytes. NULL if not due or unavailable. */
NtpQuery_TypeDef *NtpClient_Start(const uint8_t *dns);

/** @brief Consume size bytes from the current query, zero on failure. Return next query or NULL. */
NtpQuery_TypeDef *NtpClient_Receive(uint16_t size);

#endif
