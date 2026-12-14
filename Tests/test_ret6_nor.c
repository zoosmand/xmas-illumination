/*
 * Exercise the RET6 XMUP scheduler pass through byte-level SPI and UART fakes.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <string.h>
#include "board_config.h"
#include "nor_loader.h"
#ifdef NOR_REPAIR_PROFILE
#include "nor_repair.h"
#endif
#include "nor_spi1.h"
#include "nor_upload.h"
#include "scenario_ws2812.h"
#include "upload_usart1.h"
#include "ws2812.h"
#include "xmup_control.h"
#include "xmup_epoch.h"

struct TestSpi testSpi;
struct TestGpio testGpio;
struct TestRcc testRcc;
struct TestDebug testDebug;
struct TestDwt testDwt;
uint32_t testUid[3] = {1, 2, 3};

static uint32_t now = UINT32_MAX - 100U;
static uint8_t media[8192], wire[36], rx[1024], tx[1024];
static unsigned count, rxSize, rxPos, txSize, txWait, programs, erases, passes;
static bool wel, stalled, stoppedBlack;
#ifdef NOR_REPAIR_PROFILE
static bool failEnableCheck;
static unsigned disables;
#endif
static uint32_t blackMs;
static UploadProtocolParser_TypeDef response;

bool UploadUsart1_Init(void) { return true; }
uint32_t UploadUsart1_TakeErrors(void) { return 0; }
bool UploadUsart1_IsTxIdle(void) { return !stalled && !txWait; }
bool UploadUsart1_ReadByte(uint8_t *byte)
{
    if (rxPos == rxSize) return false;
    *byte = rx[rxPos++];
    return true;
}
uint16_t UploadUsart1_Write(const uint8_t *bytes, uint16_t length)
{
    assert(UploadUsart1_IsTxIdle() && length && length < UPLOAD_USART1_TX_BUFFER_SIZE);
    assert(txSize + length <= sizeof(tx));
    memcpy(tx + txSize, bytes, length);
    txSize += length;
    txWait = (length * 10U + 114U) / 115U;
    return length;
}
WS2812_Status_TypeDef WS2812_Init(void) { return WS2812_STATUS_IDLE; }
void WS2812_Process(uint32_t ms) { assert(ms == now); ++passes; }
bool WS2812_IsBusy(void) { return false; }
uint32_t WS2812_GetTransferErrorCount(void) { return 0; }
uint16_t WS2812_GetPixelCount(void) { return 20; }
WS2812_Result_TypeDef WS2812_StartFrame(const RgbFramebuffer_TypeDef *frame)
{
    assert(NorUpload_GetPhase() != NOR_UPLOAD_UPDATING);
    if (NorUpload_GetPhase() == NOR_UPLOAD_STOPPING_PLAYER) {
        static const uint8_t black[60] = {0};
        assert(!memcmp(frame->pixels, black, sizeof(black)));
        stoppedBlack = true;
        blackMs = now;
    }
    return WS2812_RESULT_OK;
}

/** @brief Supply one RX byte for every DR write. CS release ends the frame. */
static void test_Spi(void)
{
    SPI1->SR = SPI_SR_TXE;
    if (GPIOA->BSRR == (1U << 4)) {
        count = 0;
        return;
    }
    assert(GPIOA->BSRR == (1U << 20) && count < sizeof(wire));
    wire[count++] = (uint8_t)SPI1->DR;
    SPI1->SR |= SPI_SR_RXNE;
    SPI1->DR = 0;
    static const uint8_t id[] = {0, 0xEF, 0x40, 0x17};
    uint8_t op = wire[0];
    if (op == 0x9F) {
        assert(count <= sizeof(id));
        SPI1->DR = id[count - 1];
    } else if (op == 0x05 || op == 0x35) {
        SPI1->DR = (op == 0x35 || wel) ? 2 : 0;
#ifdef NOR_REPAIR_PROFILE
        if (failEnableCheck && wel && op == 0x05 && count == 2) {
            SPI1->DR = 0; /* Lost WEL sample; the actual latch remains set. */
            failEnableCheck = false;
        }
    } else if (op == 4) {
        assert(wel && NorRepair_IsCleaningUp());
        wel = false;
        ++disables;
#endif
    } else if (op == 0x06) {
        assert(!wel && stoppedBlack && now - blackMs >= 100U);
        assert(NorUpload_GetPhase() == NOR_UPLOAD_UPDATING);
        wel = true;
    } else {
        assert(op == 3 || op == 2 || op == 0x20);
        if (count < 4) return;
        unsigned addr = ((unsigned)wire[1] << 16) | ((unsigned)wire[2] << 8) | wire[3];
        assert(addr >= 0x7FE000U && addr < 0x800000U);
        unsigned base = addr - 0x7FE000U;
        if (op != 3) {
            assert(wel && NorUpload_GetPhase() == NOR_UPLOAD_UPDATING);
#ifdef NOR_REPAIR_PROFILE
            if (NorUpload_RepairSession()) {
                assert(op == 0x20 && NorRepair_EraseTarget() == addr);
            }
#endif
            assert(base / 4096 == (NorLoader_GetChoice() == SCENARIO_SLOT_A ? 1U : 0U));
        }
        if (op == 0x20) {
            assert(count == 4 && base % 4096 == 0 && NorLoader_GetImage());
            memset(media + base, 255, 4096);
            ++erases;
            wel = false;
        } else if (count > 4) {
            unsigned index = base + count - 5;
            assert(index < sizeof(media));
            if (op == 3) {
                SPI1->DR = media[index];
            } else {
                assert(media[index] == 255);
                media[index] = wire[count - 1];
                unsigned n = programs % 18U;
                if (count == (n == 0 ? 28U : n == 17 ? 8U : 36U)) {
                    ++programs;
                    wel = false;
                }
            }
        }
    }
}

/** @brief Simulate one millisecond including bounded same-tick continuations. */
static void test_Tick(void)
{
    ++now;
    if (txWait) --txWait;
    unsigned budget = 32;
    bool again;
    do {
        assert(budget--);
        DWT->CYCCNT += 1024;
        unsigned before = passes;
        again = XmupControl_ServiceBoard(now, true);
        assert(passes == before + 1);
        test_Spi();
    } while (again);
}

/** @brief Queue one complete host frame, including maximum-length STAGE. */
static void test_Send(uint8_t type, const uint8_t *data, uint16_t length)
{
    assert(rxPos == rxSize);
    rxPos = 0;
    rxSize = (unsigned)UploadProtocol_Encode(rx, sizeof(rx), type, type, data, length);
    assert(rxSize);
}

/** @brief Check reply framing and correlation, retaining any second response. */
static void test_Receive(uint8_t request, uint8_t type)
{
    UploadProtocolParser_Init(&response);
    for (unsigned ms = 0; ms < 3000; ++ms) {
        test_Tick();
        for (unsigned i = 0; i < txSize; ++i) {
            if (UploadProtocolParser_Consume(&response, tx[i]) == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
                assert(response.type == type && response.sequence == request);
                txSize -= i + 1;
                memmove(tx, tx + i + 1, txSize);
                return;
            }
        }
        txSize = 0;
    }
    assert(false);
}

static void test_Write32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

/** @brief Build an END image with distinctive padding and a nonzero nonce. */
static void test_Image(uint8_t *stage, uint8_t pad)
{
    const uint8_t covered[] = {'X','M','A','S',1,1,1,20,21,0,4,0xA5,20,0,1,0,0};
    memset(stage, pad, 520);
    memcpy(stage + 8, covered, 12);
    test_Write32(stage + 20, ScenarioImage_CalculateCrc32(covered, sizeof(covered)));
    memcpy(stage + 24, covered + 12, 5);
}

/** @brief Keep the UART stalled throughout maintenance: no host progress needed. */
static void test_Install(uint8_t pad)
{
    uint8_t stage[520], confirm[12], previous[512];
    const ScenarioImage_TypeDef *active = NorLoader_GetImage();
    if (active) memcpy(previous, active->bytes, 512);
    else memset(previous, 255, 512);
    test_Image(stage, pad);
    test_Send(3, stage, sizeof(stage));
    /* Hold a STATUS response just as the last audit frame completes. */
    unsigned limit = 2500;
    while (!(count >= 4 && wire[0] == 3 && wire[1] == 0x7F
             && wire[2] == 0xFF && wire[3] == 0xE0)) {
        assert(limit--);
        test_Tick();
    }
    stalled = true;
    test_Send(5, NULL, 0);
    for (unsigned i = 0; i < 6; ++i) test_Tick();
    stalled = false;
    test_Receive(5, 0x84);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_BACKING_UP);
    test_Receive(3, 0x83);
    assert(response.payloadLength == 520 && !memcmp(previous, response.payload + 8, 512));
    assert(response.payload[0] == pad);
    memcpy(confirm, response.payload, 8);
    test_Write32(confirm + 8, ScenarioImage_CalculateCrc32(previous, sizeof(previous)));
    stoppedBlack = false;
    test_Send(4, confirm, sizeof(confirm));
    stalled = true;
    test_Tick();
    assert(NorUpload_GetPhase() == NOR_UPLOAD_STOPPING_PLAYER);
    for (unsigned n = 0; n < 5000 && NorUpload_GetPhase() != NOR_UPLOAD_NORMAL; ++n) test_Tick();
    stalled = false;
    assert(NorUpload_GetPhase() == NOR_UPLOAD_NORMAL && !txSize);
    test_Send(5, NULL, 0);
    test_Receive(5, 0x84);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_COMPLETE);
    test_Send(6, NULL, 0);
    test_Receive(6, 0x85);
    test_Send(2, NULL, 0);
    test_Receive(2, 0x82);
    assert(response.payloadLength == 512 && !memcmp(response.payload, stage + 8, 512));
}

#ifdef NOR_REPAIR_PROFILE
/** @brief Prepare a complete XNOR record, optionally interrupted halfway through DONE. */
static void test_Record(unsigned base, uint32_t generation, bool torn)
{
    uint8_t stage[520];
    test_Image(stage, (uint8_t)(generation + 10U));
    uint8_t *sector = media + base;
    memset(sector, 255, 4096);
    memcpy(sector, "XNOR\x01\x00\x00\x02", 8);
    test_Write32(sector + 8, generation);
    test_Write32(sector + 12, ~generation);
    memcpy(sector + 256, stage + 8, 512);
    test_Write32(sector + 16, ScenarioImage_CalculateCrc32(sector + 256, 512));
    test_Write32(sector + 20, ScenarioImage_CalculateCrc32(sector, 20));
    memcpy(sector + 768, "DONE", torn ? 2U : 4U);
}

/** @brief Exercise a full backup across the short TX queue, then lose the confirmation ACK. */
static void test_Repair(unsigned target, bool fail)
{
    unsigned keep = 4096U - target;
    failEnableCheck = fail;
    unsigned beforePrograms = programs, beforeErases = erases;
    uint8_t retained[4096], request[13] = {1};
    memcpy(retained, media + keep, sizeof(retained));
    request[8] = target ? 'B' : 'A';
    test_Send(NOR_REPAIR_BEGIN, request, 9);
    test_Tick();
    test_Send(5, NULL, 0);
    test_Receive(5, 0x84);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_BACKING_UP);
    test_Receive(NOR_REPAIR_BEGIN, NOR_REPAIR_READY);
    assert(response.payloadLength == 9 && response.payload[8] == request[8]);
    memcpy(request, response.payload, 8);
    for (unsigned page = 0; page < 16; ++page) {
        request[9] = (uint8_t)page;
        test_Send(NOR_REPAIR_READ, request, 10);
        test_Receive(NOR_REPAIR_READ, NOR_REPAIR_PAGE);
        assert(response.payloadLength == 266 && !memcmp(response.payload, request, 10));
        assert(!memcmp(response.payload + 10, media + target + page * 256, 256));
    }
    assert(programs == beforePrograms && erases == beforeErases);
    test_Write32(request + 9, ScenarioImage_CalculateCrc32(media + target, 4096));
    stoppedBlack = false;
    stalled = true;
    test_Send(NOR_REPAIR_CONFIRM, request, 13);
    test_Tick();
    assert(NorUpload_GetPhase() == NOR_UPLOAD_STOPPING_PLAYER);
    for (unsigned n = 0; n < 5000 && NorUpload_GetPhase() != NOR_UPLOAD_NORMAL; ++n) test_Tick();
    stalled = false;
    assert(NorUpload_GetPhase() == NOR_UPLOAD_NORMAL && !txSize && !wel);
    if (fail) {
        assert(stoppedBlack && disables == 1 && erases == beforeErases && programs == beforePrograms);
        assert(!memcmp(retained, media + keep, 4096));
        test_Send(5, NULL, 0);
        test_Receive(5, 0x84);
        assert(response.payload[0] == UPLOAD_COMMAND_STATE_ERROR);
        test_Send(6, NULL, 0);
        test_Receive(6, 0x85);
        test_Send(1, NULL, 0);
        test_Receive(1, 0x81);
        assert(response.payload[1] == 2);
        return;
    }
    assert(stoppedBlack && erases == beforeErases + 1U && programs == beforePrograms);
    assert(!memcmp(retained, media + keep, 4096));
    for (unsigned i = 0; i < 4096; ++i) assert(media[target + i] == 255);
    assert(NorLoader_GetChoice() == (target ? SCENARIO_SLOT_A : SCENARIO_SLOT_B));
    test_Send(5, NULL, 0);
    test_Receive(5, 0x84);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_COMPLETE);
    assert(!memcmp(response.payload + 8, request, 8));
    test_Send(6, NULL, 0);
    test_Receive(6, 0x85);
    assert(!NorUpload_RepairSession());
    test_Send(2, NULL, 0);
    test_Receive(2, 0x82);
    assert(response.payloadLength == 512 && !memcmp(response.payload, retained + 256, 512));
}
#endif

int main(void)
{
    memset(media, 255, sizeof(media));
#ifdef NOR_REPAIR_PROFILE
    test_Record(0, 2, false);
    test_Record(4096, 3, true);
#endif
    XmupEpoch_Start();
    assert(!XmupEpoch_Seed(now));
    ++DWT->CYCCNT;
    uint64_t seed = XmupEpoch_Seed(now);
    assert(seed && !(uint32_t)seed && XmupEpoch_Seed(now + 1U) != seed);
    NorSpi1_Init();
    SPI1->SR = SPI_SR_TXE;
    ScenarioWs2812_InitPlayback();
    NorLoader_Init(now, 20);
    assert(XmupControl_Init());
    test_Send(1, NULL, 0);
    test_Receive(1, 0x81);
    assert(response.payload[1] == 2);
    for (unsigned i = 0; i < 200; ++i) test_Tick();
    test_Send(1, NULL, 0);
    test_Receive(1, 0x81);
#ifdef NOR_REPAIR_PROFILE
    assert(response.payload[1] == 7);
    test_Repair(4096, false);
    test_Install(2);
    test_Record(0, 4, true);
    test_Repair(0, false);
    test_Install(4);
    assert(programs == 36 && erases == 4 && NorLoader_GetChoice() == SCENARIO_SLOT_A);
    test_Record(4096, 5, true);
    test_Repair(4096, true);
#else
    assert(response.payload[1] == 3);
    test_Install(1);
    assert(programs == 18 && !erases && NorLoader_GetChoice() == SCENARIO_SLOT_A);
    test_Install(2);
    assert(programs == 36 && erases == 1 && NorLoader_GetChoice() == SCENARIO_SLOT_B);
    test_Install(3);
    assert(programs == 54 && erases == 2 && NorLoader_GetChoice() == SCENARIO_SLOT_A);
#endif
    /* A failed cycle source leaves control/playback operational but cannot
     * attach a writable session, even if timing later resumes. */
    NorSpi1_Init();
    NorLoader_Init(now, 20);
    ScenarioWs2812_InitPlayback();
    assert(XmupControl_Init());
    DWT->CTRL |= DWT_CTRL_NOCYCCNT_Msk;
    for (unsigned i = 0; i < 500; ++i) test_Tick();
    assert(NorLoader_GetChoice() == SCENARIO_SLOT_A);
    test_Send(1, NULL, 0);
    test_Receive(1, 0x81);
    assert(response.payload[1] == 2);
    DWT->CTRL = DWT_CTRL_CYCCNTENA_Msk;
    uint8_t stage[520];
    test_Image(stage, 4);
    test_Send(3, stage, sizeof(stage));
    test_Receive(3, 0xFF);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);

    /* USART unavailable: discovery and local playback must not depend on RX. */
    NorSpi1_Init();
    NorLoader_Init(now, 20);
    ScenarioWs2812_InitPlayback();
    assert(XmupControl_Init());
    for (unsigned i = 0; i < 2500; ++i) {
        ++now;
        (void)XmupControl_ServiceBoard(now, false);
        test_Spi();
    }
    assert(NorLoader_GetChoice() == SCENARIO_SLOT_A);
    assert(ScenarioWs2812_GetPlayer()->image == NorLoader_GetImage());
    return 0;
}
