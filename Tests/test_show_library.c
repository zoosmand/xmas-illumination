/* Host model: stable logical storage, asynchronous LED ownership and real VM.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_library.h"
#include "show_install_sim.h"
#include "byte_queue.h"
#include "show_image.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t media[9][2][SHOW_BANK_SIZE];
static uint8_t boot[512];
static ByteQueue_TypeDef rx;
static uint8_t serialBuffer[32];
static uint8_t sent, consumed;
static ScenarioImage_TypeDef image;
static ScenarioPlayer_TypeDef player;
static ScenarioVm_TypeDef vm;
static RgbFramebuffer_TypeDef framebuffer;
static const ShowLibraryStatus_TypeDef *status;
static const RgbFramebuffer_TypeDef *dma;
static RgbFramebuffer_TypeDef snapshot;
static uint32_t now = UINT32_MAX - 600U;
static uint32_t epoch = 1U, errors, reads, frames, blacks;
static bool hold, failRead, clockFault;
static unsigned replacement;

/** @brief Supply one simulated ownership epoch. */
static uint32_t test_View(void *context)
{
    (void)context;
    return epoch;
}

/** @brief Supply the terminal DMA error count. */
static uint32_t test_Errors(void *context)
{
    (void)context;
    return errors;
}

/** @brief Read one chunk, optionally violating stability on the winner reread. */
static ShowReadResult_TypeDef test_Read(void *context, uint32_t view, uint8_t show, ShowBankSide_TypeDef side,
                      uint16_t offset, uint8_t *bytes)
{
    (void)context;
    assert(view == epoch && view && show >= 1 && show <= 8 && side <= SHOW_BANK_B);
    assert(offset < SHOW_BANK_SIZE && offset % SHOW_BANK_CHUNK == 0);
    ++reads;
    if (failRead && side == SHOW_BANK_B) return SHOW_READ_ERROR;
    const uint8_t *bank = media[show - 1][side];
    if (replacement && status->state == SHOW_LIBRARY_VERIFYING) bank = media[8][replacement - 1];
    memcpy(bytes, bank + offset, SHOW_BANK_CHUNK);
    InstallSim_Observe(side, offset, bytes);
    return SHOW_READ_DONE;
}

/** @brief Retain the actual framebuffer until simulated DMA completion. */
static ScenarioFrameResult_TypeDef test_Frame(void *context, const RgbFramebuffer_TypeDef *frame)
{
    (void)context;
    assert(!dma && frame->pixelCount == 20);
    if (clockFault) return SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    if (frame == &player.blackFramebuffer) {
        ++blacks;
        for (unsigned i = 0; i < 20; ++i) {
            assert(!(frame->pixels[i].red | frame->pixels[i].green | frame->pixels[i].blue));
        }
    } else {
        ++frames;
    }
    dma = frame;
    snapshot = *frame;
    return SCENARIO_FRAME_RESULT_OK;
}

/** @brief Expose transport ownership. */
static bool test_Busy(void *context)
{
    (void)context;
    return dma != NULL;
}

/** @brief Advance one millisecond, checking work and retained frame integrity. */
static void test_Pass(void)
{
    uint32_t before = reads;
    if (dma && !hold) dma = NULL;
    /* Simulate a serial burst every pass and service a bounded RX budget.
     * A queued control request must not interrupt a scan or handoff. */
    for (unsigned i = 0; i < 12; ++i) assert(ByteQueue_Push(&rx, sent++));
    ShowLibrary_Process(++now);
    for (unsigned i = 0; i < 12; ++i) {
        uint8_t byte;
        assert(ByteQueue_Pop(&rx, &byte) && byte == consumed++);
        if (byte == 0 && (status->state == SHOW_LIBRARY_SCANNING
                          || status->state == SHOW_LIBRARY_VERIFYING
                          || status->state == SHOW_LIBRARY_SWITCHING)) {
            assert(!ShowLibrary_Next(now) && !ShowLibrary_CanMaintain());
        }
    }
    assert(reads - before <= 1);
    assert(!dma || memcmp(dma, &snapshot, sizeof(snapshot)) == 0);
}

/** @brief Require a bounded path to a particular request state. */
static void test_Until(ShowLibraryState_TypeDef state)
{
    for (unsigned i = 0; i < 4000 && status->state != state; ++i) test_Pass();
    assert(status->state == state);
}

/** @brief Start the unmodified boot player before attaching the library. */
static void test_Boot(bool fallback)
{
    static const uint8_t code[] = {7, 0, 4, 8, 0};
    ScenarioFrameTransport_TypeDef transport = {NULL, test_Frame, test_Busy};
    ShowLibraryAdapter_TypeDef adapter = {NULL, test_View, test_Read, test_Errors};
    assert(ByteQueue_Init(&rx, serialBuffer, sizeof(serialBuffer)));
    assert(fread(media, 1, sizeof(media), stdin) == sizeof(media));
    assert(fread(boot, 1, sizeof(boot), stdin) == sizeof(boot));
    assert(ScenarioImage_Validate(&image, boot, sizeof(boot), 20) == SCENARIO_IMAGE_STATUS_OK);
    RgbFramebuffer_Init(&framebuffer, 20);
    ScenarioVm_Init(&vm, &framebuffer, &transport);
    ScenarioPlayer_Init(&player, &vm, &transport, 20, code, sizeof(code));
    if (fallback) ScenarioPlayer_UseFallback(&player);
    else ScenarioPlayer_SetImage(&player, &image);
    for (unsigned i = 0; i < 150 && player.state != SCENARIO_PLAYER_STATE_RUNNING; ++i) {
        dma = NULL;
        ScenarioPlayer_Process(&player, false, ++now);
    }
    assert(player.state == SCENARIO_PLAYER_STATE_RUNNING);
    assert(ShowLibrary_Init(&player, &adapter) && !ShowLibrary_Init(&player, &adapter));
    status = ShowLibrary_GetStatus();
    assert(!status->active.show && !reads && ShowLibrary_CanMaintain());
}

/** @brief Gate the first switch behind both transport releases and the entire hold. */
static void test_FirstSwitch(const char *mode)
{
    assert(!ShowLibrary_List(0) && !ShowLibrary_List(9) && !ShowLibrary_Select(1, 16, now));
    epoch = 0;
    assert(!ShowLibrary_Select(1, 0, now) && !ShowLibrary_List(1) && !ShowLibrary_Next(now));
    ++epoch;
    assert(ShowLibrary_Select(1, 15, now));
    assert(!ShowLibrary_CanMaintain() && !ShowLibrary_List(2) && !ShowLibrary_Next(now));
    assert(!ShowLibrary_Select(0, 0, now));
    hold = true;
    test_Until(SHOW_LIBRARY_SWITCHING);
    assert(reads == 3 * SHOW_BANK_SIZE / SHOW_BANK_CHUNK && dma && !status->active.show);
    assert(status->choice == SHOW_BANK_SELECT_A && status->banks[0].count == 16);
    uint32_t before = blacks;
    for (unsigned i = 0; i < 12; ++i) test_Pass();
    assert(blacks == before && !status->active.show);
    if (!strcmp(mode, "timeout")) {
        now += SHOW_LIBRARY_TRANSITION_MS;
        test_Pass();
        return;
    }
    hold = false;
    clockFault = !strcmp(mode, "clock");
    test_Pass();
    test_Pass();
    if (clockFault) return;
    assert(dma == &player.blackFramebuffer && blacks == before + 1);
    hold = true;
    for (unsigned i = 0; i < 120; ++i) test_Pass();
    assert(!status->active.show && !ShowLibrary_Next(now));
    hold = false;
    if (!strcmp(mode, "dma-error")) ++errors;
    test_Pass();
    if (errors) return;
    now += SCENARIO_PLAYER_BLACK_HOLD_MS - 2;
    test_Pass();
    assert(!status->active.show);
    test_Pass();
    assert(status->state == SHOW_LIBRARY_STARTED && status->active.show == 1);
    assert(status->entry == 15 && status->active.generation == 42 && !ShowLibrary_CanMaintain());
    test_Pass();
    assert(dma && dma->pixels[0].red == 16);
}

/** @brief Failed scans must leave VM, LED stream and playing bytes intact. */
static void test_Discovery(void)
{
    const uint8_t *program = vm.bytecode;
    uint32_t before = frames, transitions = blacks;
    for (unsigned show = 1; show <= 8; ++show) {
        uint32_t start = reads;
        assert(ShowLibrary_List(show));
        test_Until(SHOW_LIBRARY_LISTED);
        assert(reads - start == 512 && status->requested == show);
        if (show == 3) assert(status->choice == SHOW_BANK_EMPTY);
        if (show == 4) assert(status->choice == SHOW_BANK_AMBIGUOUS_A);
        if (show == 6) assert(status->choice == SHOW_BANK_NO_VALID);
        if (show == 7) assert(status->banks[0].length == 4096);
        if (show == 8) assert(status->banks[1].count == 2 && status->banks[1].length == 40);
    }
    assert(ShowLibrary_Select(3, 0, now));
    test_Until(SHOW_LIBRARY_REJECTED);
    assert(ShowLibrary_Select(6, 0, now));
    test_Until(SHOW_LIBRARY_REJECTED);
    assert(ShowLibrary_Select(8, 2, now));
    test_Until(SHOW_LIBRARY_REJECTED);
    failRead = true;
    assert(ShowLibrary_Select(1, 0, now));
    test_Until(SHOW_LIBRARY_REJECTED);
    assert(status->choice == SHOW_BANK_UNRESOLVED && !status->banks[0].state);
    failRead = false;
    assert(ShowLibrary_Select(1, 0, now));
    test_Until(SHOW_LIBRARY_VERIFYING);
    ++epoch;
    test_Pass();
    assert(status->state == SHOW_LIBRARY_REJECTED);
    assert(ShowLibrary_List(1));
    for (unsigned i = 0; i < 260; ++i) test_Pass();
    now += SHOW_IMAGE_TIMEOUT_MS;
    test_Pass();
    assert(status->state == SHOW_LIBRARY_REJECTED && !status->banks[0].state);
    for (replacement = 1; replacement <= 2; ++replacement) {
        assert(ShowLibrary_Select(1, 0, now));
        test_Until(SHOW_LIBRARY_REJECTED);
        assert(status->choice == SHOW_BANK_UNRESOLVED);
    }
    replacement = 0;
    assert(status->active.show == 1 && status->entry == 15 && vm.bytecode == program);
    assert(frames > before + 1000 && blacks == transitions && snapshot.pixels[0].red == 16);
}

/** @brief Alternate private caches, wrap entries and return explicitly to boot. */
static void test_Switches(void)
{
    const uint8_t *first = vm.bytecode;
    uint32_t before = reads;
    assert(ShowLibrary_Next(now));
    test_Until(SHOW_LIBRARY_STARTED);
    assert(!status->entry && status->active.show == 1 && reads == before);
    assert(ShowLibrary_Select(2, 15, now));
    test_Until(SHOW_LIBRARY_STARTED);
    assert(status->active.side == SHOW_BANK_B && status->active.generation == 0);
    assert(vm.bytecode != first);
    assert(ShowLibrary_Select(4, 15, now));
    test_Until(SHOW_LIBRARY_STARTED);
    assert(vm.bytecode == first && status->choice == SHOW_BANK_AMBIGUOUS_A);
    assert(status->active.side == SHOW_BANK_A && status->active.show == 4);
    assert(ShowLibrary_Select(7, 0, now));
    test_Until(SHOW_LIBRARY_STARTED);
    for (unsigned i = 0; i < 600; ++i) test_Pass();
    assert(player.state == SCENARIO_PLAYER_STATE_STOPPED && ShowLibrary_Next(now));
    test_Until(SHOW_LIBRARY_STARTED);
    assert(status->active.show == 7 && !status->entry);
}

/** @brief Drive a virtual UART with scripted idle ticks and connection events.
 *         The five-byte test envelope is outside XMUP and never sent on wire.
 * @param fromBoot Keep the boot selection instead of starting library show 1.
 */
static void test_Transfer(bool fromBoot)
{
    static UploadProtocolParser_TypeDef parser;
    static uint8_t reply[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    uint32_t connection = 2;
    InstallSim_Init(media, &player, &epoch);
    assert(ShowTransfer_Connect(connection));
    if (!fromBoot) {
        assert(ShowLibrary_Select(1, 0, now));
        test_Until(SHOW_LIBRARY_STARTED);
    }
    const uint8_t loop[] = {7, 0, 2, 1, 0, 0, 4, 8, 0};
    const uint8_t *program = vm.bytecode;
    uint16_t length = vm.bytecodeLength;
    uint32_t initialFrames = frames;
    uint32_t lastByte = now;
    UploadProtocolParser_Init(&parser);
    uint8_t command[5];
    while (fread(command, 1, 5, stdin) == 5) {
        unsigned ticks = command[0] + 256U * command[1];
        unsigned count = command[2] + 256U * command[3];
        switch (command[4]) {
        case 1:
            InstallSim_Disconnect();
            assert(!ShowTransfer_Connect(connection));
            assert(ShowTransfer_Connect(++connection));
            UploadProtocolParser_Init(&parser);
            break;
        case 2: ++epoch; break;
        case 3:
            assert(!ShowLibrary_List(1) && !ShowLibrary_Select(0, 0, now));
            assert(!ShowLibrary_Select(1, 0, now) && !ShowLibrary_Next(now));
            assert(!ShowLibrary_CanMaintain() && !ShowBank_Begin(1, SHOW_BANK_A, now));
            break;
        case 4: assert(ShowLibrary_List(1)); break;
        case 5: /* Out-of-band full fixture observation, not an XMUP command. */
            putchar(0);
            putchar(0);
            assert(fwrite(media, 1, sizeof(media), stdout) == sizeof(media));
            fflush(stdout);
            continue;
        case 6: media[7][1][8191] ^= 1; break;
        case 7: hold = true; break;
        case 8: hold = false; break;
        case 10: /* Substitute a different valid generation without changing the image. */
            {
                uint8_t *header = media[7][0] + 4096;
                header[8] ^= 1;
                header[12] ^= 1;
                uint32_t crc = ScenarioImage_CalculateCrc32(header, 28);
                for (unsigned i = 0; i < 4; ++i) header[28 + i] = (uint8_t)(crc >> (8 * i));
            }
            break;
        case 9: break; /* Stop simulated time at the delayed reply. */
        default: assert(!command[4]); break;
        }
        size_t size = 0;
        while (ticks || count) {
            test_Pass();
            bool latched = parser.state == UPLOAD_PROTOCOL_STATE_FRAME_READY;
            if (!latched && now - lastByte >= 20U) UploadProtocolParser_Init(&parser);
            if (ticks) {
                --ticks;
            } else {
                assert(!latched);
                for (unsigned i = 0; i < 12 && count; ++i) {
                    int byte = getchar();
                    assert(byte != EOF);
                    --count;
                    lastByte = now;
                    if (UploadProtocolParser_Consume(&parser, (uint8_t)byte)
                        == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
                        latched = true;
                        assert(!count);
                        break;
                    }
                }
            }
            if (!size) {
                size = InstallSim_Process(now, latched ? &parser : NULL, reply);
                if (size) assert(UploadProtocolParser_Release(&parser));
            } else {
                assert(!InstallSim_Process(now, NULL, reply));
            }
            assert(status->active.show == (fromBoot ? 0 : 1));
            assert(vm.bytecode == program && vm.bytecodeLength == length);
            if (!fromBoot) assert(length == sizeof(loop) && !memcmp(program, loop, length));
            if (size && command[4] == 9) break;
        }
        putchar((int)(size & 255U));
        putchar((int)(size >> 8));
        assert(fwrite(reply, 1, size, stdout) == size);
        fflush(stdout);
    }
    InstallSim_Disconnect();
    assert(!ShowTransfer_Connect(0));
    for (unsigned i = 0; i < 100; ++i) test_Pass();
    assert(frames > initialFrames);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    bool fallback = !strcmp(argv[1], "fallback");
    test_Boot(fallback);
    if (!strcmp(argv[1], "transfer") || !strcmp(argv[1], "transfer-boot")) {
        test_Transfer(!strcmp(argv[1], "transfer-boot"));
        return 0;
    }
    if (!strcmp(argv[1], "lost-binding")) {
        assert(ShowLibrary_Select(1, 0, now));
        for (unsigned i = 0; i < 260; ++i) test_Pass();
        /* Fault injection: preempt the first private validator in a cold process. */
        assert(ShowImage_Release(1));
        test_Pass();
        assert(status->state == SHOW_LIBRARY_REJECTED && !status->active.show);
        assert(status->banks[0].state == SHOW_BANK_UNKNOWN && ShowLibrary_CanMaintain());
        assert(ShowLibrary_List(1));
        test_Until(SHOW_LIBRARY_LISTED);
        puts("show library: lost-binding passed");
        return 0;
    }
    test_FirstSwitch(argv[1]);
    if (!strcmp(argv[1], "normal") || fallback) {
        test_Discovery();
        test_Switches();
        assert(ShowLibrary_PlayUpload(&image, now));
        assert(!ShowLibrary_PlayUpload(&image, now));
        test_Until(SHOW_LIBRARY_STARTED);
        assert(!status->active.show && !status->entry && !ShowLibrary_CanMaintain());
        assert(player.image != &image && player.image->bytes != boot);
        assert(!memcmp(player.image->bytes, boot, image.imageLength));
        assert(ShowLibrary_PlayUpload(&image, now));
        test_Until(SHOW_LIBRARY_STARTED);
        assert(ShowLibrary_Select(0, 0, now));
        test_Until(SHOW_LIBRARY_STARTED);
        assert(!status->active.show && ShowLibrary_CanMaintain());
        assert(player.usingFallback == fallback && player.image == (fallback ? NULL : &image));
        assert(ShowLibrary_Next(now));
        for (unsigned i = 0; i < 120; ++i) test_Pass();
        assert(fallback ? player.fallbackPaused : status->entry == 1);
        assert(status->state == (fallback ? SHOW_LIBRARY_PAUSED : SHOW_LIBRARY_STARTED));
    } else {
        assert(status->state == SHOW_LIBRARY_FAULT && !status->active.show);
        assert(!ShowLibrary_Select(1, 0, now) && !ShowLibrary_CanMaintain());
        assert(player.state == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE);
    }
    printf("show library: %s passed\n", argv[1]);
    return 0;
}
