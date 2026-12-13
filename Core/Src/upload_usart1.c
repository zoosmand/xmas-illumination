/*
 * Non-blocking USART1 byte transport for scenario upload.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "upload_usart1.h"

#include <stddef.h>
#include "board_config.h"
#include "byte_queue.h"
#include "scheduler.h"
#include "system_clock.h"
#include "uart_baud.h"

static ByteQueue_TypeDef uploadUsart1RxQueue;
static ByteQueue_TypeDef uploadUsart1TxQueue;
static uint8_t uploadUsart1RxBuffer[UPLOAD_USART1_RX_BUFFER_SIZE];
static uint8_t uploadUsart1TxBuffer[UPLOAD_USART1_TX_BUFFER_SIZE];
static volatile uint32_t uploadUsart1Errors;
static volatile uint16_t uploadUsart1RxPeak;
static volatile bool uploadUsart1Initialized;

static uint32_t uploadUsart1_EnterCritical(void)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    return primask;
}

static void uploadUsart1_ExitCritical(uint32_t primask)
{
    if (primask == 0U) {
        __enable_irq();
    }
}

static void uploadUsart1_LatchMainError(uint32_t error)
{
    uint32_t primask = uploadUsart1_EnterCritical();

    uploadUsart1Errors |= error;
    uploadUsart1_ExitCritical(primask);
}

bool UploadUsart1_Init(void)
{
    uint16_t brr;
    uint32_t crh;
    uint32_t primask;

    if (uploadUsart1Initialized) {
        return true;
    }
    if (!UartBaud_CalculateBrr(SystemClock_GetPclk2Hz(),
                               BOARD_UPLOAD_USART_BAUD, &brr)
        || !ByteQueue_Init(&uploadUsart1RxQueue, uploadUsart1RxBuffer,
                           sizeof(uploadUsart1RxBuffer))
        || !ByteQueue_Init(&uploadUsart1TxQueue, uploadUsart1TxBuffer,
                           sizeof(uploadUsart1TxBuffer))) {
        return false;
    }

    NVIC_DisableIRQ(USART1_IRQn);
    RCC->APB2ENR |= BOARD_UPLOAD_USART_GPIO_CLOCK | RCC_APB2ENR_AFIOEN
        | BOARD_UPLOAD_USART_CLOCK;
    (void)RCC->APB2ENR;
    AFIO->MAPR &= ~AFIO_MAPR_USART1_REMAP;

    primask = uploadUsart1_EnterCritical();
    BOARD_UPLOAD_USART_GPIO->BSRR =
        (1UL << BOARD_UPLOAD_USART_TX_PIN)
        | (1UL << BOARD_UPLOAD_USART_RX_PIN);
    crh = BOARD_UPLOAD_USART_GPIO->CRH;
    crh &= ~((0xFUL << ((BOARD_UPLOAD_USART_TX_PIN - 8U) * 4U))
             | (0xFUL << ((BOARD_UPLOAD_USART_RX_PIN - 8U) * 4U)));
    crh |= (0x2UL << ((BOARD_UPLOAD_USART_TX_PIN - 8U) * 4U))
        | (0x8UL << ((BOARD_UPLOAD_USART_RX_PIN - 8U) * 4U));
    BOARD_UPLOAD_USART_GPIO->CRH = crh;
    uploadUsart1_ExitCritical(primask);

    BOARD_UPLOAD_USART->CR1 = 0U;
    BOARD_UPLOAD_USART->CR2 = 0U;
    BOARD_UPLOAD_USART->CR3 = USART_CR3_EIE;
    BOARD_UPLOAD_USART->BRR = brr;
    (void)BOARD_UPLOAD_USART->SR;
    (void)BOARD_UPLOAD_USART->DR;
    uploadUsart1Errors = UPLOAD_USART1_ERROR_NONE;
    uploadUsart1RxPeak = 0U;
    uploadUsart1Initialized = true;

    NVIC_ClearPendingIRQ(USART1_IRQn);
    NVIC_SetPriority(USART1_IRQn, BOARD_IRQ_PRIORITY_USART1);
    BOARD_UPLOAD_USART->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE
        | USART_CR1_RXNEIE | USART_CR1_PEIE;
    primask = uploadUsart1_EnterCritical();
    crh = BOARD_UPLOAD_USART_GPIO->CRH;
    crh &= ~(0xFUL << ((BOARD_UPLOAD_USART_TX_PIN - 8U) * 4U));
    crh |= 0xAUL << ((BOARD_UPLOAD_USART_TX_PIN - 8U) * 4U);
    BOARD_UPLOAD_USART_GPIO->CRH = crh;
    uploadUsart1_ExitCritical(primask);
    NVIC_EnableIRQ(USART1_IRQn);
    return true;
}

void UploadUsart1_Deinit(void)
{
    uint32_t crh;
    uint32_t primask;

    if (!uploadUsart1Initialized) {
        return;
    }
    NVIC_DisableIRQ(USART1_IRQn);
    BOARD_UPLOAD_USART->CR1 = 0U;
    BOARD_UPLOAD_USART->CR2 = 0U;
    BOARD_UPLOAD_USART->CR3 = 0U;
    RCC->APB2ENR &= ~BOARD_UPLOAD_USART_CLOCK;

    primask = uploadUsart1_EnterCritical();
    crh = BOARD_UPLOAD_USART_GPIO->CRH;
    crh &= ~((0xFUL << ((BOARD_UPLOAD_USART_TX_PIN - 8U) * 4U))
             | (0xFUL << ((BOARD_UPLOAD_USART_RX_PIN - 8U) * 4U)));
    crh |= (0x4UL << ((BOARD_UPLOAD_USART_TX_PIN - 8U) * 4U))
        | (0x4UL << ((BOARD_UPLOAD_USART_RX_PIN - 8U) * 4U));
    BOARD_UPLOAD_USART_GPIO->CRH = crh;
    uploadUsart1_ExitCritical(primask);
    ByteQueue_Clear(&uploadUsart1RxQueue);
    ByteQueue_Clear(&uploadUsart1TxQueue);
    uploadUsart1Errors = UPLOAD_USART1_ERROR_NONE;
    uploadUsart1Initialized = false;
}

bool UploadUsart1_ReadByte(uint8_t *byte)
{
    if (!uploadUsart1Initialized) {
        return false;
    }
    return ByteQueue_Pop(&uploadUsart1RxQueue, byte);
}

uint16_t UploadUsart1_Write(const uint8_t *bytes, uint16_t length)
{
    uint16_t accepted = 0U;

    if (!uploadUsart1Initialized || (bytes == NULL && length != 0U)) {
        return 0U;
    }
    while (accepted < length
           && ByteQueue_Push(&uploadUsart1TxQueue, bytes[accepted])) {
        ++accepted;
    }
    if (accepted != length) {
        uploadUsart1_LatchMainError(UPLOAD_USART1_ERROR_TX_OVERFLOW);
    }
    if (accepted != 0U) {
        BOARD_UPLOAD_USART->CR1 |= USART_CR1_TXEIE;
    }
    return accepted;
}

bool UploadUsart1_IsTxIdle(void)
{
    return uploadUsart1Initialized
        && ByteQueue_Count(&uploadUsart1TxQueue) == 0U
        && (BOARD_UPLOAD_USART->SR & USART_SR_TC) != 0U;
}

uint32_t UploadUsart1_TakeErrors(void)
{
    uint32_t errors;
    uint32_t primask = uploadUsart1_EnterCritical();

    errors = uploadUsart1Errors;
    uploadUsart1Errors = UPLOAD_USART1_ERROR_NONE;
    uploadUsart1_ExitCritical(primask);
    return errors;
}

void UploadUsart1_IRQHandler(void)
{
    uint32_t status;
    uint32_t errors = UPLOAD_USART1_ERROR_NONE;
    uint8_t byte;

    if (!uploadUsart1Initialized) {
        return;
    }
    status = BOARD_UPLOAD_USART->SR;
    if ((status & (USART_SR_RXNE | USART_SR_PE | USART_SR_FE | USART_SR_NE
                   | USART_SR_ORE)) != 0U) {
        byte = (uint8_t)BOARD_UPLOAD_USART->DR;
        if ((status & USART_SR_PE) != 0U) {
            errors |= UPLOAD_USART1_ERROR_PARITY;
        }
        if ((status & USART_SR_FE) != 0U) {
            errors |= UPLOAD_USART1_ERROR_FRAMING;
        }
        if ((status & USART_SR_NE) != 0U) {
            errors |= UPLOAD_USART1_ERROR_NOISE;
        }
        if ((status & USART_SR_ORE) != 0U) {
            errors |= UPLOAD_USART1_ERROR_OVERRUN;
        }
        if (errors == UPLOAD_USART1_ERROR_NONE
            && !ByteQueue_Push(&uploadUsart1RxQueue, byte)) {
            errors |= UPLOAD_USART1_ERROR_RX_OVERFLOW;
        }
        uploadUsart1Errors |= errors;
        uint16_t queued = ByteQueue_Count(&uploadUsart1RxQueue);
        if (queued > uploadUsart1RxPeak) {
            uploadUsart1RxPeak = queued;
        }
        /* Coalesce arrivals while the task already has work queued. */
        if (queued == 1U || errors != UPLOAD_USART1_ERROR_NONE) {
            Scheduler_NotifyFromIsr();
        }
    }

    if ((status & USART_SR_TXE) != 0U
        && (BOARD_UPLOAD_USART->CR1 & USART_CR1_TXEIE) != 0U) {
        if (ByteQueue_Pop(&uploadUsart1TxQueue, &byte)) {
            BOARD_UPLOAD_USART->DR = byte;
        } else {
            BOARD_UPLOAD_USART->CR1 &= ~USART_CR1_TXEIE;
        }
    }
}
