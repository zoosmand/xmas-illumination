/*
 * W5500 SPI2 link probe.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w5500_probe.h"
#include "board_config.h"
#ifdef W5500_HTTP
#include "w5500_http.h"
#include "w5500_ntp.h"
#include "ntp_client.h"
static enum { DHCP_TURN, HTTP_TURN, NTP_TURN } turn;
#endif
#ifdef W5500_DHCP
#include "w5500_dhcp.h"
#define EXTRA_PASSES 8U
static uint8_t extraPasses;
static bool socketFrame;
static uint32_t socketStartedMs;
#endif

#define CS_BIT (1UL << BOARD_W5500_CS_PIN)
#define RESET_BIT (1UL << BOARD_W5500_RESET_PIN)
#define VERSION_REGISTER 0x39U
#define PHY_REGISTER 0x2EU
#define FRAME_TIMEOUT_MS 20U
#define RETRY_LIMIT_MS 60000U

typedef enum {
    PROBE_RESET, PROBE_RECOVERY, PROBE_VERSION, PROBE_PHY,
    PROBE_CONFIRM, PROBE_IDLE, PROBE_BACKOFF
} ProbeState_TypeDef;

typedef enum {
    PROBE_NONE, PROBE_SPI_ERROR, PROBE_TIMEOUT, PROBE_WRONG_ID
} ProbeFault_TypeDef;

/** Debugger snapshot owned by the application task. */
static volatile struct {
    ProbeState_TypeDef state;    /* Current probe step. */
    ProbeFault_TypeDef lastFault; /* Most recent failure, retained on recovery. */
    uint32_t retries;            /* Resets requested after failures. */
    uint32_t timeouts;           /* Frames exceeding the deadline. */
    uint32_t sampleMs;           /* Tick of last confirmed link sample. */
    uint8_t version;             /* Last VERSIONR response. */
    uint8_t phy;                 /* Last confirmed PHYCFGR; bit 0 is link. */
    bool valid;                  /* False until confirmed or after failure. */
} w5500Probe;

static uint32_t lastMs;
static uint32_t startedMs;
static uint32_t retryMs;
static uint16_t sent;
static uint8_t received;
static bool pending;
static uint8_t candidatePhy;

/** @brief Assert hardware reset and isolate SPI2 from previous transfer state. */
static void w5500Probe_Reset(uint32_t nowMs)
{
    GPIOB->BSRR = CS_BIT;
#ifdef W5500_DHCP
    W5500Dhcp_Stop();
#ifdef W5500_HTTP
    W5500Ntp_Reset();
    W5500Http_Reset();
    turn = DHCP_TURN;
#endif
    socketFrame = false;
    w5500Probe.valid = false;
#endif
    GPIOC->BSRR = RESET_BIT << 16U;
    RCC->APB1RSTR |= RCC_APB1RSTR_SPI2RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_SPI2RST;
    /* Mode 0, software NSS high, PCLK1 / 32 on either clock tree. */
    SPI2->CR1 = SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_MSTR | SPI_CR1_BR_2;
    SPI2->CR1 |= SPI_CR1_SPE;
    startedMs = nowMs;
    w5500Probe.state = PROBE_RESET;
}

uint8_t W5500Probe_GetLink(void)
{
    return w5500Probe.valid ? w5500Probe.phy & 7U : 0U;
}

void W5500Probe_Init(uint32_t nowMs)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN;
    RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;
    GPIOB->BSRR = CS_BIT;
    GPIOC->BSRR = RESET_BIT << 16U;
    /* PB12 push-pull, PB13/15 AF push-pull, PB14 floating input.
     * PC7 push-pull, PC6 floating input. Preserve PB11 heartbeat. */
    GPIOB->CRH = (GPIOB->CRH & 0x0000FFFFU) | 0x94920000U;
    GPIOC->CRL = (GPIOC->CRL & 0x00FFFFFFU) | 0x24000000U;
    w5500Probe.valid = false;
    lastMs = nowMs;
    retryMs = 0U;
    w5500Probe_Reset(nowMs);
}

/** @brief Abort only the Ethernet bus and space repeated failures exponentially. */
static void w5500Probe_Fail(ProbeFault_TypeDef fault, uint32_t nowMs)
{
    GPIOB->BSRR = CS_BIT;
    SPI2->CR1 = 0U;
#ifdef W5500_DHCP
    GPIOC->BSRR = RESET_BIT << 16U;
    W5500Dhcp_Stop();
    socketFrame = false;
#endif
    w5500Probe.valid = false;
    w5500Probe.lastFault = fault;
    ++w5500Probe.retries;
    if (fault == PROBE_TIMEOUT) {
        ++w5500Probe.timeouts;
    }
    retryMs = retryMs == 0U ? 1000U : retryMs * 2U;
    if (retryMs > RETRY_LIMIT_MS) {
        retryMs = RETRY_LIMIT_MS;
    }
    startedMs = nowMs;
    w5500Probe.state = PROBE_BACKOFF;
}

/** @brief Start a common-register read; CS stays high until the first byte. */
static void w5500Probe_Begin(ProbeState_TypeDef state, uint32_t nowMs)
{
    sent = 0U;
    pending = false;
    startedMs = nowMs;
    w5500Probe.state = state;
}

/** @brief Confirm identity after PHY read so a removed module cannot report link. */
static void w5500Probe_Complete(uint32_t nowMs)
{
    if (w5500Probe.state == PROBE_PHY) {
        candidatePhy = received;
        w5500Probe_Begin(PROBE_CONFIRM, nowMs);
        return;
    }
    w5500Probe.version = received;
    if (received != 0x04U) {
        w5500Probe_Fail(PROBE_WRONG_ID, nowMs);
    } else if (w5500Probe.state == PROBE_VERSION) {
        w5500Probe_Begin(PROBE_PHY, nowMs);
    } else {
#ifdef W5500_DHCP
        const bool wasUp = w5500Probe.valid && (w5500Probe.phy & 1U);
        if (wasUp && !(candidatePhy & 1U)) {
            /* Invalidate SIPR even if the next cable belongs to another LAN. */
            w5500Probe_Reset(nowMs);
            return;
        }
        if (!wasUp && (candidatePhy & 1U)) {
            W5500Dhcp_Start((const uint32_t *)UID_BASE, nowMs);
        }
#endif
        w5500Probe.phy = candidatePhy;
        w5500Probe.sampleMs = nowMs;
        w5500Probe.valid = true;
        retryMs = 0U;
        startedMs = nowMs;
        w5500Probe.state = PROBE_IDLE;
    }
}

/** @brief Drain the previous byte before issuing the next; never poll in a loop. */
static bool w5500Probe_Frame(uint32_t start, uint32_t timeout, uint16_t address,
                             uint8_t control, uint8_t *bytes, uint16_t size)
{
    const uint32_t status = SPI2->SR;
    if (lastMs - start >= timeout) {
        w5500Probe_Fail(PROBE_TIMEOUT, lastMs);
        return false;
    }
    if ((status & (SPI_SR_MODF | SPI_SR_OVR | SPI_SR_CRCERR)) != 0U) {
        w5500Probe_Fail(PROBE_SPI_ERROR, lastMs);
        return false;
    }
    if (pending) {
        if ((status & SPI_SR_RXNE) == 0U) return false;
        const uint8_t input = (uint8_t)SPI2->DR;
        if (sent > 3U && !(control & 4U)) bytes[sent - 4U] = input;
        pending = false;
    }
    if ((status & (SPI_SR_TXE | SPI_SR_BSY)) != SPI_SR_TXE) return false;
    if (sent == size + 3U) {
        GPIOB->BSRR = CS_BIT;
        return true;
    }
    if (sent == 0U) {
        GPIOB->BSRR = CS_BIT << 16U;
        SPI2->DR = address >> 8;
    } else if (sent == 1U) {
        SPI2->DR = (uint8_t)address;
    } else if (sent == 2U) {
        SPI2->DR = control;
    } else {
        SPI2->DR = (control & 4U) ? bytes[sent - 3U] : 0U;
    }
    ++sent;
    pending = true;
    return false;
}

#ifdef W5500_DHCP
/** @brief Keep a socket frame indivisible but yield after each byte attempt. */
static bool w5500Probe_Exchange(uint16_t address, uint8_t control, uint8_t *bytes, uint16_t size)
{
    if (!socketFrame) {
        sent = 0U;
        pending = false;
        socketStartedMs = lastMs;
        socketFrame = true;
    }
    if (!w5500Probe_Frame(socketStartedMs, FRAME_TIMEOUT_MS + 2U * size,
                          address, control, bytes, size)) return false;
    socketFrame = false;
    return true;
}
#endif

bool W5500Probe_Process(uint32_t nowMs)
{
#ifdef W5500_DHCP
    if (lastMs != nowMs) {
        extraPasses = 0U;
    } else if (socketFrame && extraPasses < EXTRA_PASSES) {
        ++extraPasses;
    } else {
        return false;
    }
#ifdef W5500_HTTP
    if (lastMs != nowMs) NtpClient_Process(nowMs);
#endif
    if (W5500Dhcp_ResetRequired(nowMs)) {
        w5500Probe_Reset(nowMs);
    }
#else
    if (lastMs == nowMs) return false;
#endif
    lastMs = nowMs;
    const uint32_t elapsedMs = nowMs - startedMs;
    switch (w5500Probe.state) {
    case PROBE_RESET:
        /* Allow tick quantization beyond the 500 us minimum reset pulse. */
        if (elapsedMs >= 3U) {
            GPIOC->BSRR = RESET_BIT;
            startedMs = nowMs;
            w5500Probe.state = PROBE_RECOVERY;
        }
        break;
    case PROBE_RECOVERY:
        if (elapsedMs >= 100U) {
            w5500Probe_Begin(PROBE_VERSION, nowMs);
        }
        break;
    case PROBE_IDLE:
#ifdef W5500_DHCP
        if (socketFrame || (elapsedMs < 1000U && (w5500Probe.phy & 1U))) {
#ifdef W5500_HTTP
            /* Alternate complete frames only. Lease and PHY checks still take priority. */
            if (!socketFrame) {
                if (!W5500Dhcp_IsReady()) {
                    W5500Http_Reset();
                    W5500Ntp_Reset();
                    turn = DHCP_TURN;
                } else if (turn == DHCP_TURN) {
                    turn = HTTP_TURN;
                } else if (turn == HTTP_TURN && W5500Ntp_IsDue(nowMs)) {
                    turn = NTP_TURN;
                } else {
                    turn = DHCP_TURN;
                }
            }
            if (turn == NTP_TURN) {
                W5500Ntp_Process(nowMs, w5500Probe_Exchange);
            } else if (turn == HTTP_TURN) {
                W5500Http_Process(nowMs, w5500Probe_Exchange, socketFrame);
            } else
#endif
            {
                W5500Dhcp_Process(nowMs, w5500Probe_Exchange);
            }
            return socketFrame && extraPasses < EXTRA_PASSES;
        }
#endif
        if (elapsedMs >= 1000U) {
            w5500Probe_Begin(PROBE_PHY, nowMs);
        }
        break;
    case PROBE_BACKOFF:
        if (elapsedMs >= retryMs) {
            w5500Probe_Reset(nowMs);
        }
        break;
    default:
        if (w5500Probe_Frame(startedMs, FRAME_TIMEOUT_MS,
                              w5500Probe.state == PROBE_PHY ? PHY_REGISTER : VERSION_REGISTER,
                              0U, &received, 1U)) {
            w5500Probe_Complete(nowMs);
        }
        break;
    }
    return false;
}
