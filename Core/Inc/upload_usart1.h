/*
 * Non-blocking USART1 byte transport for scenario upload.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_UPLOAD_USART1_H
#define XMAS_UPLOAD_USART1_H

#include <stdbool.h>
#include <stdint.h>

#define UPLOAD_USART1_RX_BUFFER_SIZE 1024U
#define UPLOAD_USART1_TX_BUFFER_SIZE 128U

typedef enum
{
    UPLOAD_USART1_ERROR_NONE = 0U,
    UPLOAD_USART1_ERROR_PARITY = 1U << 0,
    UPLOAD_USART1_ERROR_FRAMING = 1U << 1,
    UPLOAD_USART1_ERROR_NOISE = 1U << 2,
    UPLOAD_USART1_ERROR_OVERRUN = 1U << 3,
    UPLOAD_USART1_ERROR_RX_OVERFLOW = 1U << 4,
    UPLOAD_USART1_ERROR_TX_OVERFLOW = 1U << 5
} UploadUsart1Error_TypeDef;

/** @brief Initialize PA9/PA10 and interrupt-driven USART1. */
bool UploadUsart1_Init(void);

/**
 * @brief Disable USART1, its interrupt, and restore PA9/PA10 as floating inputs.
 * Call only after UploadUsart1_IsTxIdle() when final-byte completion matters.
 */
void UploadUsart1_Deinit(void);

/** @brief Remove one received byte without waiting. */
bool UploadUsart1_ReadByte(uint8_t *byte);

/**
 * @brief Queue as many bytes as currently fit without waiting.
 * @return Number of bytes accepted; a short result latches TX_OVERFLOW.
 */
uint16_t UploadUsart1_Write(const uint8_t *bytes, uint16_t length);

/** @brief Return true only when the queue and hardware shifter are empty. */
bool UploadUsart1_IsTxIdle(void);

/** @brief Return and atomically clear sticky transport error flags. */
uint32_t UploadUsart1_TakeErrors(void);

/** @brief Bounded USART1 interrupt service entry point. */
void UploadUsart1_IRQHandler(void);

#endif
