#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "byte_queue.h"
#include "uart_baud.h"

static void testInvalidQueue(void)
{
    ByteQueue_TypeDef queue;
    uint8_t byte;
    uint8_t buffer[2];

    assert(!ByteQueue_Init(NULL, buffer, sizeof(buffer)));
    assert(!ByteQueue_Init(&queue, NULL, sizeof(buffer)));
    assert(!ByteQueue_Init(&queue, buffer, 1U));
    assert(!ByteQueue_Push(&queue, 1U));
    assert(!ByteQueue_Pop(&queue, &byte));
    assert(ByteQueue_Count(&queue) == 0U);
    assert(ByteQueue_Free(&queue) == 0U);
}

static void testQueueWrapAndBounds(void)
{
    ByteQueue_TypeDef queue;
    uint8_t buffer[8];
    uint8_t byte;
    uint16_t cycle;

    assert(ByteQueue_Init(&queue, buffer, sizeof(buffer)));
    assert(ByteQueue_Count(&queue) == 0U);
    assert(ByteQueue_Free(&queue) == 7U);
    for (byte = 0U; byte < 7U; ++byte) {
        assert(ByteQueue_Push(&queue, byte));
    }
    assert(!ByteQueue_Push(&queue, 7U));
    assert(ByteQueue_Count(&queue) == 7U);
    assert(ByteQueue_Free(&queue) == 0U);
    for (byte = 0U; byte < 3U; ++byte) {
        uint8_t actual;
        assert(ByteQueue_Pop(&queue, &actual));
        assert(actual == byte);
    }
    for (byte = 7U; byte < 10U; ++byte) {
        assert(ByteQueue_Push(&queue, byte));
    }
    for (byte = 3U; byte < 10U; ++byte) {
        uint8_t actual;
        assert(ByteQueue_Pop(&queue, &actual));
        assert(actual == byte);
    }
    assert(!ByteQueue_Pop(&queue, &byte));

    for (cycle = 0U; cycle < 1000U; ++cycle) {
        assert(ByteQueue_Push(&queue, (uint8_t)cycle));
        assert(ByteQueue_Pop(&queue, &byte));
        assert(byte == (uint8_t)cycle);
    }
    ByteQueue_Clear(&queue);
    assert(ByteQueue_Count(&queue) == 0U);
}

static void testBaudDivisors(void)
{
    uint16_t brr = 0U;

    assert(UartBaud_CalculateBrr(72000000U, 115200U, &brr));
    assert(brr == 0x0271U);
    assert(UartBaud_CalculateBrr(8000000U, 115200U, &brr));
    assert(brr == 0x0045U);
    assert(UartBaud_CalculateBrr(16000000U, 1000000U, &brr));
    assert(brr == 16U);
    assert(!UartBaud_CalculateBrr(0U, 115200U, &brr));
    assert(!UartBaud_CalculateBrr(72000000U, 0U, &brr));
    assert(!UartBaud_CalculateBrr(1000000U, 1000000U, &brr));
    assert(!UartBaud_CalculateBrr(UINT32_MAX, 1U, &brr));
    assert(!UartBaud_CalculateBrr(72000000U, 115200U, NULL));
}

int main(void)
{
    testInvalidQueue();
    testQueueWrapAndBounds();
    testBaudDivisors();
    return 0;
}
