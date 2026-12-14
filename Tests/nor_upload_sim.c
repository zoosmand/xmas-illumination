/*
 * POSIX XMUP simulator: real loader, VM, player, update service and writer.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nor_upload.h"
#include "nor_repair.h"
#include "nor_loader.h"
#include "scenario_fallback.h"

static uint8_t media[8192];
static FILE *file;
static const char *fault;
static uint32_t tick = UINT32_MAX - 100U;
static uint32_t blackMs;
static uint32_t confirmedMs;
static uint32_t errors;
static uint32_t busy;
static uint32_t target;
static unsigned int programs;
static unsigned int remaining;
static bool repair;
static bool erased;
static bool enabled;
static bool black;
static bool confirmed;
static bool tracePlayback;
static bool committed;
static bool booting = true;
static bool dropped;
static ScenarioPlayer_TypeDef player;
static ScenarioVm_TypeDef vm;
static RgbFramebuffer_TypeDef framebuffer;
static UploadProtocolParser_TypeDef parser;
static UploadCommandResponse_TypeDef response;
static uint8_t wire[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];

/** @brief Select one deterministic fault for this simulated boot. */
static bool sim_Fault(const char *name)
{
    return strcmp(fault, name) == 0;
}

/** @brief Persist each modeled operation so a fresh process can reboot from it. */
static void sim_Save(void)
{
    rewind(file);
    assert(fwrite(media, 1, sizeof(media), file) == sizeof(media));
    assert(fflush(file) == 0);
}

/** @brief Require a complete 20-pixel black frame at maintenance entry. */
static ScenarioFrameResult_TypeDef sim_Show(void *context, const RgbFramebuffer_TypeDef *frame)
{
    (void)context;
    assert(frame->pixelCount == 20 && NorUpload_GetPhase() != NOR_UPLOAD_UPDATING);
    if (NorUpload_GetPhase() == NOR_UPLOAD_STOPPING_PLAYER) {
        for (unsigned int i = 0; i < 20; ++i) {
            assert(!frame->pixels[i].red && !frame->pixels[i].green && !frame->pixels[i].blue);
        }
        if (sim_Fault("black-unavailable")) {
            return SCENARIO_FRAME_RESULT_CLOCK_ERROR;
        }
        if (sim_Fault("black-error")) {
            ++errors;
        }
        black = true;
        blackMs = tick;
    } else if (tracePlayback && NorUpload_GetPhase() == NOR_UPLOAD_NORMAL
               && frame->pixels[0].red != 0U) {
        tracePlayback = false;
        printf("playback %u\n", (unsigned int)frame->pixels[0].red);
        fflush(stdout);
    }
    return SCENARIO_FRAME_RESULT_OK;
}

/** @brief Hold the output busy for the maintenance timeout case. */
static bool sim_Busy(void *context)
{
    (void)context;
    return sim_Fault("black-timeout") && NorUpload_GetPhase() == NOR_UPLOAD_STOPPING_PLAYER;
}

/** @brief Model one byte per pass, one-to-zero programming and persistent power cuts. */
static W25Q64Result_TypeDef sim_Transfer(W25Q64Frame_TypeDef *frame)
{
    if (!frame) {
        remaining = 0;
        return W25Q64_IO_ERROR;
    }
    if (!remaining) {
        remaining = frame->length;
        return W25Q64_PENDING;
    }
    if (--remaining) {
        return W25Q64_PENDING;
    }
    uint8_t *p = frame->bytes;
    uint8_t op = p[0];
    assert(!busy || op == 0x05);
    assert(NorUpload_GetPhase() != NOR_UPLOAD_STOPPING_PLAYER);
    assert(NorUpload_GetPhase() != NOR_UPLOAD_LOCKED);
    if (NorUpload_GetPhase() == NOR_UPLOAD_RELOADING) {
        assert(!busy && !enabled);
    }
    if (op == 0x05) {
        p[1] = (uint8_t)((enabled ? 2 : 0) | (busy ? 1 : 0));
        if (repair && confirmed && sim_Fault("protected")) {
            p[1] |= 0x04U;
        }
        if (busy) {
            --busy;
        }
    } else if (op == 0x9F) {
        if (NorUpload_GetPhase() == NOR_UPLOAD_UPDATING) {
            assert(confirmed && black && tick - blackMs >= 100U);
        }
        memcpy(p + 1, "\xEF\x40\x17", 3);
    } else if (op == 0x35) {
        assert(frame->length == 2);
        p[1] = 0x02; /* Fitted FV: QE set, CMP and SUS clear. */
    } else if (op == 0x06 || op == 0x04) {
        assert(confirmed && black && tick - blackMs >= 100U);
        assert(NorUpload_GetPhase() == NOR_UPLOAD_UPDATING);
        assert(player.state == SCENARIO_PLAYER_STATE_STOPPED);
        if (repair && op == 0x06) {
            assert(!sim_Fault("changed") && !sim_Fault("changed-peer") && !sim_Fault("protected"));
        }
        enabled = op == 0x06;
    } else {
        assert(op == 0x03 || op == 0x02 || op == 0x20);
        assert(frame->length >= 4);
        uint32_t addr = ((uint32_t)p[1] << 16U) | ((uint32_t)p[2] << 8U) | p[3];
        unsigned int size = frame->length - 4U;
        assert(addr >= 0x7FE000U && addr < 0x800000U && addr + size <= 0x800000U);
        uint8_t *bytes = media + (addr - 0x7FE000U);
        unsigned int pos = addr % 4096U;
        if (op == 0x03) {
            memcpy(p + 4, bytes, size);
            if (!booting && confirmed && NorUpload_GetPhase() == NOR_UPLOAD_UPDATING
                && addr == 0x7FE000U && size == 32 && !programs && sim_Fault("changed")) {
                /* A different but internally consistent header during the second audit. */
                p[12] ^= 1U;
                p[16] ^= 1U;
                uint32_t crc = ScenarioImage_CalculateCrc32(p + 4, 20);
                for (unsigned int i = 0; i < 4; ++i) {
                    p[24 + i] = (uint8_t)(crc >> (8U * i));
                }
            }
            if (repair && erased && addr == SCENARIO_SLOT_A_BASE && target == SCENARIO_SLOT_B_BASE
                && NorUpload_GetPhase() == NOR_UPLOAD_UPDATING && sim_Fault("verify-active-change")) {
                p[4] ^= 1U; /* Corrupt only the final audit's retained header sample. */
            }
            if (repair && confirmed && addr == target + SCENARIO_SLOT_COMMIT_OFFSET
                && sim_Fault("changed-peer")) {
                p[4] = 0xFF; /* A different but still repairable marker. */
            }
            if (programs == 17 && !committed && pos == 0 && sim_Fault("bad-stage")) {
                p[4] ^= 1U;
            }
            return W25Q64_DONE;
        }
        if (repair) {
            assert(op == 0x20 && !erased);
            erased = true;
        }
        assert(enabled && addr - pos == target && !committed);
        assert(NorUpload_GetPhase() == NOR_UPLOAD_UPDATING);
        enabled = false;
        busy = 1;
        if (op == 0x20) {
            assert(pos == 0 && size == 0 && programs == 0);
            memset(bytes, 0xFF, 4096);
            if (sim_Fault("erase-residue")) {
                bytes[4095] = 0;
            }
        } else {
            assert(op == 0x02 && size && addr % 256U + size <= 256U);
            if (programs == 0) {
                assert(pos == 0 && size == 24);
            } else if (programs <= 16) {
                assert(pos == 256 + (programs - 1) * 32 && size == 32);
            } else {
                assert(programs == 17 && pos == 768 && size == 4 && !memcmp(p + 4, "DONE", 4));
                if (sim_Fault("before-commit")) {
                    _exit(70);
                }
                committed = true;
            }
            ++programs;
            for (unsigned int i = 0; i < size; ++i) {
                assert(bytes[i] == 0xFF);
                bytes[i] &= p[4 + i];
                if (committed && i == 1 && sim_Fault("torn-commit")) {
                    sim_Save();
                    _exit(71);
                }
            }
        }
        sim_Save();
        if (committed && sim_Fault("after-commit")) {
            _exit(72);
        }
        if (sim_Fault("busy")) {
            busy = UINT32_MAX;
        }
        if (sim_Fault("lost-write") || (committed && sim_Fault("lost-commit"))) {
            return W25Q64_IO_ERROR;
        }
    }
    return W25Q64_DONE;
}

/** @brief Encode one response; separately model a dropped backup or confirmation ACK. */
static void sim_Send(int fd)
{
    if (!dropped && ((sim_Fault("drop-backup") && response.type == UPLOAD_PROTOCOL_TYPE_BACKUP_READY)
        || (sim_Fault("drop-ack") && response.type == UPLOAD_PROTOCOL_TYPE_ACK
            && (response.payload[0] == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP
                || response.payload[0] == NOR_REPAIR_CONFIRM)))) {
        dropped = true;
        return;
    }
    size_t n = UploadProtocol_Encode(wire, sizeof(wire), response.type, response.sequence,
                                     response.payload, response.payloadLength);
    assert(n);
    ssize_t sent = write(fd, wire, n);
    assert(sent == (ssize_t)n || (sent < 0 && errno == EIO));
    if (sim_Fault("expire") && (response.type == UPLOAD_PROTOCOL_TYPE_BACKUP_READY
        || response.type == NOR_REPAIR_READY)) {
        tick += 60000U;
    }
}

/** @brief Start with a two-sector file and a caller-supplied test boot seed. */
int main(int argc, char **argv)
{
    assert(argc == 6);
    int fd = atoi(argv[1]);
    file = fopen(argv[2], "r+b");
    assert(file && fread(media, 1, sizeof(media), file) == sizeof(media) && fgetc(file) == EOF);
    fault = argv[3];
    assert(fcntl(fd, F_SETFL, O_NONBLOCK) == 0);
    NorLoader_Init(tick, 20);
    while (!NorLoader_Process(++tick, sim_Transfer)) {
        assert(tick - (UINT32_MAX - 100U) <= 4000U);
    }
    booting = false;
    static const ScenarioFrameTransport_TypeDef strip = {NULL, sim_Show, sim_Busy};
    RgbFramebuffer_Init(&framebuffer, 20);
    ScenarioVm_Init(&vm, &framebuffer, &strip);
    ScenarioPlayer_Init(&player, &vm, &strip, 20, ScenarioFallback_GetBytecode(), ScenarioFallback_GetLength());
    if (NorLoader_GetImage()) {
        ScenarioPlayer_SetImage(&player, NorLoader_GetImage());
    } else {
        ScenarioPlayer_UseFallback(&player);
    }
    assert(NorUpload_Init(&player, sim_Transfer, strtoull(argv[4], NULL, 10), atoi(argv[5]) != 0, 0));
    UploadProtocolParser_Init(&parser);
    tracePlayback = sim_Fault("trace-start");
    puts("ready");
    fflush(stdout);
    for (;;) {
        uint8_t input[128];
        ssize_t count = read(fd, input, sizeof(input));
        assert(count >= 0 || errno == EAGAIN || errno == EWOULDBLOCK || errno == EIO || errno == EINTR);
        for (ssize_t i = 0; i < count; ++i) {
            if (UploadProtocolParser_Consume(&parser, input[i]) == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
                if ((parser.type == UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE || parser.type == NOR_REPAIR_BEGIN)
                    && sim_Fault("reload-media")) {
                    /* Refresh only the chip model; the boot cache must stay unchanged. */
                    assert(pread(fileno(file), media, sizeof(media), 0) == (ssize_t)sizeof(media));
                }
                bool confirm = parser.type == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP
                               || parser.type == NOR_REPAIR_CONFIRM;
                if (NorUpload_Handle(&parser, tick, errors, &response)) {
                    if (response.type == UPLOAD_PROTOCOL_TYPE_ACK && confirm) {
                        repair = parser.type == NOR_REPAIR_CONFIRM;
                        erased = false;
                        target = NorLoader_GetChoice() == SCENARIO_SLOT_A ? 0x7FF000U : 0x7FE000U;
                        confirmed = true;
                        confirmedMs = tick;
                        black = committed = false;
                        programs = 0;
                    }
                    sim_Send(fd);
                }
                assert(UploadProtocolParser_Release(&parser));
            }
        }
        for (unsigned int i = 0; i < 32; ++i) {
            NorUploadPhase_TypeDef previous = NorUpload_GetPhase();
            if (NorUpload_Process(++tick, errors, &response)) {
                sim_Send(fd);
            }
            if (previous == NOR_UPLOAD_STOPPING_PLAYER && NorUpload_GetPhase() == NOR_UPLOAD_RELOADING) {
                tracePlayback = true;
                printf("cancel %lu\n", (unsigned long)(tick - confirmedMs));
                fflush(stdout);
            }
            if (previous == NOR_UPLOAD_STOPPING_PLAYER
                && NorUpload_GetPhase() == NOR_UPLOAD_UPDATING) {
                assert(black && tick - blackMs >= SCENARIO_PLAYER_BLACK_HOLD_MS);
                assert(player.state == SCENARIO_PLAYER_STATE_STOPPED);
            }
        }
        usleep(1000);
    }
}
