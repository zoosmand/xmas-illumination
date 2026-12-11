/*
 * Portable single-producer/single-consumer byte queue.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_BYTE_QUEUE_H
#define XMAS_BYTE_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Caller-owned bounded byte queue state.
 *
 * One context owns Push and one context owns Pop. The backing buffer is retained
 * for the complete queue lifetime. One slot remains unused to distinguish full
 * from empty, so usable capacity is bufferLength - 1.
 */
typedef struct
{
    uint8_t *buffer;
    uint16_t bufferLength;
    volatile uint16_t head;
    volatile uint16_t tail;
} ByteQueue_TypeDef;

/**
 * @brief Initialize or invalidate a queue without allocation.
 * @param queue (ByteQueue_TypeDef*) Caller-owned queue state.
 * @param buffer (uint8_t*) Caller-owned retained byte storage.
 * @param bufferLength (uint16_t) Storage length, at least two bytes.
 * @retval (bool) true when the queue is valid and empty.
 */
bool ByteQueue_Init(ByteQueue_TypeDef *queue, uint8_t *buffer,
                    uint16_t bufferLength);

/** @brief Remove all queued bytes. Producer and consumer must be stopped. */
void ByteQueue_Clear(ByteQueue_TypeDef *queue);

/** @brief Append one byte without waiting; false means full or invalid. */
bool ByteQueue_Push(ByteQueue_TypeDef *queue, uint8_t byte);

/** @brief Remove one byte without waiting; false means empty or invalid. */
bool ByteQueue_Pop(ByteQueue_TypeDef *queue, uint8_t *byte);

/** @brief Return a bounded snapshot of the number of queued bytes. */
uint16_t ByteQueue_Count(const ByteQueue_TypeDef *queue);

/** @brief Return a bounded snapshot of immediately writable byte slots. */
uint16_t ByteQueue_Free(const ByteQueue_TypeDef *queue);

#endif
