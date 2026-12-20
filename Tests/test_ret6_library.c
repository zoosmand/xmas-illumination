/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
/* Real RET6 control, player, SPI byte engine and parser over fake peripherals. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "board_config.h"
#include "nor_loader.h"
#include "nor_spi1.h"
#include "scenario_ws2812.h"
#include "show_control.h"
#include "show_library.h"
#include "show_map.h"
#include "upload_protocol.h"
#include "upload_usart1.h"
#include "w5500_probe.h"
#include "ws2812.h"
#include "xmup_control.h"

struct TestSpi testSpi;
struct TestGpio testGpio;
struct TestRcc testRcc;

static const char *mode;
static uint8_t banks[16 * SHOW_BANK_SIZE], boot[8192], wire[36], rx[UPLOAD_PROTOCOL_MAX_FRAME_SIZE], tx[128];
static unsigned count, rxSize, rxPos, txSize, txWait, reads, frames, passes;
static uint32_t now = UINT32_MAX - 100U, errors;
static bool stalled;
static const RgbFramebuffer_TypeDef *dma;
static uint8_t held[60];
static UploadProtocolParser_TypeDef response;

/** @brief Check every production mapping and both ends of each input domain. */
static void test_Map(void)
{
    uint32_t expected = 0x780000U;
    uint32_t address = 0;
    for (unsigned show = 1; show <= 8; ++show) {
        for (unsigned side = 0; side < 2; ++side) {
            for (unsigned offset = 0; offset < 8192; offset += 32) {
                assert(ShowMap_GetReadAddress(show, side, offset, &address));
                assert(address == expected);
                expected += 32;
            }
        }
    }
    assert(expected == 0x7a0000U);
    assert(!ShowMap_GetReadAddress(0, SHOW_BANK_A, 0, &address));
    assert(!ShowMap_GetReadAddress(9, SHOW_BANK_B, 0, &address));
    assert(!ShowMap_GetReadAddress(1, (ShowBankSide_TypeDef)2, 0, &address));
    assert(!ShowMap_GetReadAddress(1, SHOW_BANK_A, 1, &address));
    assert(!ShowMap_GetReadAddress(8, SHOW_BANK_B, 8192, &address));
    assert(!ShowMap_GetReadAddress(8, SHOW_BANK_B, UINT16_MAX, &address));
    assert(!ShowMap_GetReadAddress(1, SHOW_BANK_A, 0, NULL));
    assert(address == 0x79ffe0U);
}

bool UploadUsart1_Init(void) { return true; }
uint32_t UploadUsart1_TakeErrors(void) { return 0; }
bool UploadUsart1_IsTxIdle(void) { return !txWait; }
bool UploadUsart1_ReadByte(uint8_t *byte)
{
    if (rxPos == rxSize) return false;
    *byte = rx[rxPos++];
    return true;
}
uint16_t UploadUsart1_Write(const uint8_t *bytes, uint16_t length)
{
    assert(!txSize && !txWait && length < sizeof(tx));
    memcpy(tx, bytes, length);
    txSize = length;
    txWait = (length * 10U + 114U) / 115U;
    return length;
}
WS2812_Status_TypeDef WS2812_Init(void) { return WS2812_STATUS_IDLE; }
void WS2812_Process(uint32_t ms) { assert(ms == now); ++passes; }
bool WS2812_IsBusy(void) { return dma != NULL; }
uint32_t WS2812_GetTransferErrorCount(void) { return errors; }
uint16_t WS2812_GetPixelCount(void) { return 20; }
WS2812_Result_TypeDef WS2812_StartFrame(const RgbFramebuffer_TypeDef *frame)
{
    assert(!dma);
    ++frames;
    dma = frame;
    memcpy(held, dma->pixels, sizeof(held));
    return WS2812_RESULT_OK;
}

#ifdef NOR_SHOW_PROVISION
#include "xmup_epoch.h"
static bool enabled;
static unsigned programs, enables;
void XmupEpoch_Start(void) {}
uint64_t XmupEpoch_Seed(uint32_t ms) { return (uint64_t)ms << 32; }

/** @brief Apply mutations only on deselect, checking every address and grant. */
static void test_Deselect(void)
{
    if (!count) return;
    if (wire[0] == 6) {
        assert(count == 1 && !enabled && reads >= 1024 && !dma);
        assert(ScenarioWs2812_GetPlayer()->state == SCENARIO_PLAYER_STATE_STOPPED);
        assert(!memcmp(held, (uint8_t[60]){0}, 60));
        ++enables;
        enabled = strcmp(mode, "no-wel") != 0;
    } else if (wire[0] == 2) {
        unsigned address = ((unsigned)wire[1] << 16) | ((unsigned)wire[2] << 8) | wire[3];
        assert(enabled && programs < 35 && count == (programs == 34 ? 8 : 36));
        assert(address == (programs < 33 ? 0x79c000U + programs * 32U
                           : programs == 33 ? 0x79d000U : 0x79d100U));
        if (programs == 34) assert(reads == 1536 + 34 && !memcmp(wire + 4, "DONE", 4));
        for (unsigned i = 4; i < count; ++i) {
            uint8_t *byte = &banks[address - 0x780000U + i - 4];
            assert(*byte == 255);
            *byte = wire[i];
        }
        enabled = false;
        ++programs;
        if (programs == 1 && !strcmp(mode, "dma")) ++errors;
        if (programs == 1 && !strcmp(mode, "ignored")) memset(banks + 0x1c000, 255, 32);
        if (programs == 34 && !strcmp(mode, "corrupt")) banks[0x1c000] ^= 1;
        if (programs == 34 && !strcmp(mode, "peer")) banks[sizeof(banks) - 1] = 0;
        if (programs == 35 && !strcmp(mode, "torn")) banks[0x1d103] = 255;
    }
}
#endif

/** @brief Decode actual wire traffic and reject every unexpected opcode. */
static void test_Spi(void)
{
    SPI1->SR = SPI_SR_TXE;
    if (GPIOA->BSRR == (1U << 4)) {
#ifdef NOR_SHOW_PROVISION
        test_Deselect();
#endif
        count = 0;
        return;
    }
    if (stalled) return;
    assert(GPIOA->BSRR == (1U << 20) && count < sizeof(wire));
    wire[count++] = (uint8_t)SPI1->DR;
    SPI1->SR |= SPI_SR_RXNE;
    SPI1->DR = 0;
    if (wire[0] == 0x9f) {
        static const uint8_t id[] = {0, 0xef, 0x40, 0x17};
        assert(count <= sizeof(id));
        if (strcmp(mode, "wrong-id")) SPI1->DR = id[count - 1];
    } else if (wire[0] == 5) {
        assert(count <= 2);
#ifdef NOR_SHOW_PROVISION
        if (enabled) SPI1->DR = 2;
        if (programs && !strcmp(mode, "busy")) SPI1->DR = 1;
    } else if (wire[0] == 0x35) {
        assert(count <= 2);
        if (!strcmp(mode, "protected")) SPI1->DR = 0x40;
    } else if (wire[0] == 6 || wire[0] == 2) {
        assert(!dma);
#endif
    } else {
        assert(wire[0] == 3);
        if (count <= 4) return;
        unsigned address = ((unsigned)wire[1] << 16) | ((unsigned)wire[2] << 8) | wire[3];
        unsigned index = address + count - 5;
        if (address >= SCENARIO_SLOT_A_BASE) {
            assert(index < W25Q64_CAPACITY && !ShowControl_IsReady());
            SPI1->DR = boot[index - SCENARIO_SLOT_A_BASE];
        } else {
            assert(ShowControl_IsReady() && address >= 0x780000U && index < 0x7a0000U);
            assert(!(address % 32));
            if (!strcmp(mode, "blank")) assert(address == 0x780000U + reads * 32U);
#ifdef NOR_SHOW_PROVISION
            if (reads == 512 && !strcmp(mode, "changed")) banks[sizeof(banks) - 1] = 0;
#endif
            SPI1->DR = banks[index - 0x780000U];
            if (count == 36) ++reads;
        }
    }
}

/** @brief Retain pixels across all same-tick SPI and serial continuations. */
static void test_Tick(void)
{
    ++now;
    if (txWait) --txWait;
    if (dma) assert(!memcmp(dma->pixels, held, sizeof(held)));
    dma = NULL;
    unsigned budget = 32;
    bool again;
    do {
        assert(budget--);
        unsigned before = passes;
        again = XmupControl_ServiceBoard(now, true);
#ifndef NOR_SHOW_PROVISION
        W5500Probe_Process(now);
#endif
        assert(passes == before + 1);
        test_Spi();
    } while (again);
}

/** @brief Round trip through XMUP framing and the bounded board service. */
static void test_Command(uint8_t type, uint8_t show, uint8_t entry, unsigned size, uint8_t reply)
{
    uint8_t data[] = {show, entry};
    assert(rxPos == rxSize && size <= sizeof(data));
    rxPos = 0;
    rxSize = UploadProtocol_Encode(rx, sizeof(rx), type, 77, data, size);
    for (unsigned i = 0; i < 20 && !txSize; ++i) test_Tick();
    UploadProtocolParser_Init(&response);
    for (unsigned i = 0; i < txSize; ++i) {
        bool ready = UploadProtocolParser_Consume(&response, tx[i]) == UPLOAD_PROTOCOL_PARSE_FRAME_READY;
        assert(ready == (i + 1 == txSize));
    }
    assert(txSize && response.type == reply && response.sequence == 77);
    txSize = 0;
}

/** @brief Poll under sustained serial load, enforcing a simulated latency ceiling. */
static void test_Wait(uint8_t state)
{
    uint32_t start = now;
    do {
        test_Command(0x32, 0, 0, 0, 0xb2);
        assert(response.payloadLength == 43 && now - start < 6000);
    } while (response.payload[0] != state);
}

/** @brief Store one little-endian fixture CRC. */
static void test_Put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

/** @brief Boot v1, exercise selection, recovery and fail-closed hardware gates. */
#ifdef NOR_SHOW_PROVISION
/** @brief Carry real XMUP frames to/from the host client over length-delimited pipes. */
static int test_Transport(void)
{
    int low;
    while ((low = getchar()) != EOF) {
        int high = getchar();
        assert(high >= 0);
        rxSize = (unsigned)(low + 256 * high);
        assert(rxSize && rxSize <= sizeof(rx) && fread(rx, 1, rxSize, stdin) == rxSize);
        rxPos = rxSize;
        if (!strcmp(mode, "expired") && rx[5] == 0x26)
            for (unsigned i = 0; i < 10001; ++i) test_Tick();
        rxPos = txSize = 0;
        for (unsigned i = 0; i < 16000 && !txSize; ++i) test_Tick();
        assert(txSize && txSize < 256);
        putchar((int)txSize);
        assert(fwrite(tx, 1, txSize, stdout) == txSize);
        fflush(stdout);
        for (unsigned i = 0; i < 20; ++i) test_Tick();
    }
    assert(!count && enables == programs + (!strcmp(mode, "no-wel") ? 1U : 0U));
    assert(fwrite(banks, 1, sizeof(banks), stdout) == sizeof(banks));
    return 0;
}
#endif

int main(int argc, char **argv)
{
    assert(argc == 2);
    mode = argv[1];
    test_Map();
    assert(fread(banks, 1, sizeof(banks), stdin) == sizeof(banks));
    uint8_t skip[2 * SHOW_BANK_SIZE];
    assert(fread(skip, 1, sizeof(skip), stdin) == sizeof(skip));
    memset(boot, 255, sizeof(boot));
    memcpy(boot, "XNOR\1\0\0\2", 8);
    memset(boot + 8, 0, 4);
    assert(fread(boot + 256, 1, 512, stdin) == 512);
    test_Put32(boot + 16, ScenarioImage_CalculateCrc32(boot + 256, 512));
    test_Put32(boot + 20, ScenarioImage_CalculateCrc32(boot, 20));
    if (strcmp(mode, "fallback")) memcpy(boot + 768, "DONE", 4);
    NorSpi1_Init();
#ifndef NOR_SHOW_PROVISION
    W5500Probe_Init(now);
#endif
    SPI1->SR = SPI_SR_TXE;
    ScenarioWs2812_InitPlayback();
    NorLoader_Init(now, 20);
    assert(XmupControl_Init());
    for (unsigned i = 0; i < 300; ++i) test_Tick();
#ifdef NOR_SHOW_PROVISION
    return test_Transport();
#endif
    test_Command(1, 0, 0, 0, 0x81);
    assert(!reads && frames);
    if (!strcmp(mode, "fallback")) {
        assert(!NorLoader_GetImage() && response.payload[1] == 0x22);
        test_Command(8, 0, 0, 0, 0x85);
        test_Wait(SHOW_LIBRARY_PAUSED);
        test_Command(8, 0, 0, 0, 0x85);
        test_Wait(SHOW_LIBRARY_STARTED);
        assert(!reads && ScenarioWs2812_GetPlayer()->usingFallback);
        return 0;
    }
    if (!strcmp(mode, "blank")) {
        assert(response.payload[1] == 0x22);
        for (uint8_t show = 1; show <= 8; ++show) {
            test_Command(0x30, show, 0, 1, 0x85);
            test_Wait(SHOW_LIBRARY_LISTED);
            const uint8_t *p = response.payload;
            assert(p[1] == show && p[2] == SHOW_BANK_EMPTY && !p[30]);
            assert(p[4] == SHOW_BANK_BLANK && p[17] == SHOW_BANK_BLANK);
            assert(reads == show * 512U);
        }
        return 0;
    }
    if (strcmp(mode, "normal")) {
        assert(response.payload[1] == 2);
        test_Command(0x30, 1, 0, 1, 0xff);
        assert(!reads);
        return 0;
    }
    assert(NorLoader_GetImage() && response.payload[1] == 0x22);
    /* Even an unexpected caller cannot start a mutation on the read-only engine. */
    for (unsigned op = 0; op < 256; ++op) {
        if (op == 3 || op == 5 || op == 0x9f) continue;
        W25Q64Frame_TypeDef request = {.bytes = {(uint8_t)op}, .length = 1};
        for (unsigned length = 1; length <= sizeof(request.bytes); ++length) {
            request.length = (uint8_t)length;
            assert(NorSpi1_Transfer(&request) == W25Q64_IO_ERROR);
            assert(GPIOA->BSRR == (1U << 4));
        }
    }
    test_Command(0x20, 0, 0, 0, 0xff);
    test_Command(3, 0, 0, 0, 0xff);
    test_Command(0x31, 1, 0, 1, 0xff);
    test_Command(0x30, 9, 0, 1, 0xff);
    ++errors;
    assert(!ShowLibrary_Next(now));
    for (unsigned i = 0; i < 140; ++i) test_Tick();
    assert(ScenarioWs2812_GetPlayer()->state == SCENARIO_PLAYER_STATE_RUNNING);
    /* Idle boot recovery during a read must also release CS and discard the scan. */
    test_Command(0x30, 2, 0, 1, 0x85);
    assert(count);
    ++errors;
    test_Wait(SHOW_LIBRARY_REJECTED);
    assert(!count && !reads);
    for (unsigned i = 0; i < 140; ++i) test_Tick();
    uint32_t start = now;
    test_Command(0x31, 1, 2, 2, 0x85);
    test_Command(8, 0, 0, 0, 0xff);
    test_Wait(SHOW_LIBRARY_STARTED);
    printf("RET6 library: selection under STATUS polling %u simulated ms, %u reads\n",
           (unsigned)(now - start), reads);
    uint8_t *p = response.payload;
    assert(reads == 768 && p[30] == 1 && p[35] == 42 && p[3] == 2);
    unsigned before = frames;
    test_Command(0x30, 4, 0, 1, 0x85);
    test_Wait(SHOW_LIBRARY_LISTED);
    assert(reads == 1280 && p[2] == SHOW_BANK_AMBIGUOUS_A && frames > before);
    test_Command(0x31, 3, 0, 2, 0x85);
    test_Wait(SHOW_LIBRARY_REJECTED);
    assert(p[30] == 1 && p[2] == SHOW_BANK_EMPTY && reads == 1792);
    stalled = true;
    test_Command(0x30, 8, 0, 1, 0x85);
    test_Wait(SHOW_LIBRARY_REJECTED);
    assert(!count && p[4] == SHOW_BANK_UNKNOWN && p[30] == 1);
    stalled = false;
    test_Command(8, 0, 0, 0, 0x85);
    test_Wait(SHOW_LIBRARY_STARTED);
    assert(p[3] == 3 && reads == 1792);
    test_Command(0x30, 8, 0, 1, 0x85);
    test_Wait(SHOW_LIBRARY_LISTED);
    assert(p[2] == SHOW_BANK_SELECT_B && p[17] == SHOW_BANK_COMMITTED && reads == 2304);
    test_Command(0x31, 7, 0, 2, 0x85);
    test_Wait(SHOW_LIBRARY_STARTED);
    assert(p[30] == 7 && p[33] == 0 && p[34] == 16 && reads == 3072);
    test_Command(0x31, 0, 0, 2, 0x85);
    test_Wait(SHOW_LIBRARY_STARTED);
    assert(!p[30] && !p[3] && reads == 3072);
    test_Command(8, 0, 0, 0, 0x85);
    ++errors;
    test_Wait(SHOW_LIBRARY_FAULT);
    test_Command(0x30, 1, 0, 1, 0xff);
    return 0;
}
