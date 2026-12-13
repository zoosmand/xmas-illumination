/*
 * W25Q64 read-only host regressions.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "w25q64.h"

#include <assert.h>
#include <stddef.h>
#include <string.h>

static unsigned int calls;
static unsigned int aborts;
static bool busy;
static bool wrongId;
static W25Q64_ResultTypeDef outcome;

/**
 * @brief Check every transmitted byte before replacing it with a fake reply.
 * @param request In-place frame or NULL for timeout cleanup.
 * @retval Selected transport outcome.
 */
static W25Q64_ResultTypeDef test_Transfer(W25Q64_FrameTypeDef *request)
{
    static const uint8_t expected[][4] = {
        {0x05, 0xFF}, {0x9F, 0xFF, 0xFF, 0xFF},
        {0x03, 0x00, 0x00, 0xF0}, {0x03, 0x00, 0x0F, 0xF0},
        {0x03, 0x7F, 0xFF, 0xFF}
    };
    static const uint8_t lengths[] = {2, 4, 36, 36, 5};
    if (request == NULL) {
        ++aborts;
        return W25Q64_IO_ERROR;
    }
    assert(calls < sizeof(lengths));
    assert(request->length == lengths[calls]);
    for (unsigned int i = 0; i < request->length; ++i) {
        assert(request->bytes[i] == (i < 4U ? expected[calls][i] : 0xFFU));
    }
    if (outcome != W25Q64_DONE) {
        return outcome;
    }
    memset(request->bytes, 0xA5, request->length);
    if (calls == 0U) {
        request->bytes[1] = busy ? 1U : 0U;
        if (busy) {
            return outcome;
        }
    } else if (calls == 1U) {
        request->bytes[1] = 0xEFU;
        request->bytes[2] = 0x40U;
        request->bytes[3] = wrongId ? 0x18U : 0x17U;
    }
    ++calls;
    return outcome;
}

/** @brief Any call here means the state machine violated its service bound. */
static W25Q64_ResultTypeDef test_Unexpected(W25Q64_FrameTypeDef *request)
{
    (void)request;
    assert(false);
    return W25Q64_IO_ERROR;
}

/** @brief Verify address encoding, bounds, terminal results and tick wrap. */
int main(void)
{
    W25Q64_FrameTypeDef request = {0};
    assert(!W25Q64_PrepareRead(NULL, 0, 1));
    assert(!W25Q64_PrepareRead(&request, 0, 0));
    assert(!W25Q64_PrepareRead(&request, 0, 33));
    assert(!W25Q64_PrepareRead(&request, 1, UINT32_MAX));
    assert(!W25Q64_PrepareRead(&request, UINT32_MAX, 2));
    assert(!W25Q64_PrepareRead(&request, 0x800000, 1));
    assert(!W25Q64_PrepareRead(&request, 0x7FFFFF, 2));
    assert(request.length == 0);
    assert(W25Q64_PrepareRead(&request, 0, 32));
    assert(W25Q64_PrepareRead(&request, 0x7FFFE0, 32));
    assert(W25Q64_PrepareRead(&request, 0x123456, 1));
    const uint8_t encoded[] = {3, 0x12, 0x34, 0x56, 0xFF};
    assert(request.length == sizeof(encoded));
    assert(memcmp(request.bytes, encoded, sizeof(encoded)) == 0);

    W25Q64_InitProbe(0);
    outcome = W25Q64_DONE;
    busy = true;
    assert(W25Q64_ProcessProbe(0, test_Transfer) == W25Q64_PENDING);
    assert(W25Q64_ProcessProbe(0, test_Unexpected) == W25Q64_PENDING);
    busy = false;
    for (unsigned int i = 1; i < 5; ++i) {
        assert(W25Q64_ProcessProbe(i, test_Transfer) == W25Q64_PENDING);
        assert(calls == i);
    }
    assert(W25Q64_ProcessProbe(5, test_Transfer) == W25Q64_DONE);
    assert(W25Q64_ProcessProbe(600, test_Unexpected) == W25Q64_DONE);
    assert(calls == 5 && aborts == 0);

    calls = 0;
    wrongId = true;
    W25Q64_InitProbe(0);
    assert(W25Q64_ProcessProbe(0, test_Transfer) == W25Q64_PENDING);
    assert(W25Q64_ProcessProbe(1, test_Transfer) == W25Q64_WRONG_ID);
    assert(W25Q64_ProcessProbe(2, test_Unexpected) == W25Q64_WRONG_ID);

    calls = 0;
    busy = true;
    W25Q64_InitProbe(UINT32_MAX - 100U);
    assert(W25Q64_ProcessProbe(398, test_Transfer) == W25Q64_PENDING);
    assert(W25Q64_ProcessProbe(399, test_Transfer) == W25Q64_TIMEOUT);
    assert(W25Q64_ProcessProbe(400, test_Unexpected) == W25Q64_TIMEOUT);
    assert(aborts == 1);

    W25Q64_InitProbe(0);
    outcome = W25Q64_PENDING;
    assert(W25Q64_ProcessProbe(499, test_Transfer) == W25Q64_PENDING);
    assert(W25Q64_ProcessProbe(500, test_Transfer) == W25Q64_TIMEOUT);
    assert(aborts == 2);

    W25Q64_InitProbe(0);
    outcome = W25Q64_IO_ERROR;
    assert(W25Q64_ProcessProbe(0, test_Transfer) == W25Q64_IO_ERROR);
    assert(W25Q64_ProcessProbe(1, test_Unexpected) == W25Q64_IO_ERROR);
    return 0;
}
