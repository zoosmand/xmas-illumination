/*
 * Portable single-producer/single-consumer byte queue.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "byte_queue.h"

#include <stddef.h>
#include <stdatomic.h>

bool ByteQueue_Init(ByteQueue_TypeDef *queue, uint8_t *buffer,
                    uint16_t bufferLength)
{
    if (queue == NULL) {
        return false;
    }
    *queue = (ByteQueue_TypeDef){0};
    if (buffer == NULL || bufferLength < 2U) {
        return false;
    }
    queue->buffer = buffer;
    queue->bufferLength = bufferLength;
    return true;
}

void ByteQueue_Clear(ByteQueue_TypeDef *queue)
{
    if (queue == NULL || queue->buffer == NULL) {
        return;
    }
    queue->head = 0U;
    queue->tail = 0U;
}

bool ByteQueue_Push(ByteQueue_TypeDef *queue, uint8_t byte)
{
    uint16_t next;
    uint16_t tail;

    if (queue == NULL || queue->buffer == NULL) {
        return false;
    }
    next = (uint16_t)(queue->head + 1U);
    if (next >= queue->bufferLength) {
        next = 0U;
    }
    tail = queue->tail;
    atomic_signal_fence(memory_order_acquire);
    if (next == tail) {
        return false;
    }
    queue->buffer[queue->head] = byte;
    atomic_signal_fence(memory_order_release);
    queue->head = next;
    return true;
}

bool ByteQueue_Pop(ByteQueue_TypeDef *queue, uint8_t *byte)
{
    uint16_t next;
    uint16_t head;

    if (queue == NULL || queue->buffer == NULL || byte == NULL) {
        return false;
    }
    head = queue->head;
    atomic_signal_fence(memory_order_acquire);
    if (queue->tail == head) {
        return false;
    }
    *byte = queue->buffer[queue->tail];
    atomic_signal_fence(memory_order_release);
    next = (uint16_t)(queue->tail + 1U);
    if (next >= queue->bufferLength) {
        next = 0U;
    }
    queue->tail = next;
    return true;
}

uint16_t ByteQueue_Count(const ByteQueue_TypeDef *queue)
{
    uint16_t head;
    uint16_t tail;

    if (queue == NULL || queue->buffer == NULL) {
        return 0U;
    }
    head = queue->head;
    tail = queue->tail;
    atomic_signal_fence(memory_order_acquire);
    return head >= tail ? (uint16_t)(head - tail)
                        : (uint16_t)(queue->bufferLength - tail + head);
}

uint16_t ByteQueue_Free(const ByteQueue_TypeDef *queue)
{
    if (queue == NULL || queue->buffer == NULL) {
        return 0U;
    }
    return (uint16_t)(queue->bufferLength - 1U - ByteQueue_Count(queue));
}
