/* Host-only XMUP installation owner and disposable logical NOR gate.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_install_sim.h"
#include "../App/Src/show_bank_playback.h"
#include <assert.h>
#include <string.h>

enum { OPEN = 0x24, SAVE, CONFIRM, SECTOR = 4096, DONE = 4352, STEP = SHOW_BANK_CHUNK };
enum { LENGTH = 2, STATE = 3, SESSION = 6, COVERAGE = 11, UNSAFE = 14, MISMATCH };
static enum { IDLE, AUDIT, OFFER, BLACK, RECHECK, ERASE_META, CHECK_META,
              ERASE_IMAGE, CHECK_IMAGE, PROGRAM, HEADER, VERIFY, COMMIT,
              READBACK, RESCAN } phase;
static uint8_t (*library)[2][SHOW_BANK_SIZE];
static ScenarioPlayer_TypeDef *player;
static const ShowLibraryStatus_TypeDef *status;
static const uint32_t *epoch;
static uint32_t view, started, digest[2], check, generation;
static bool retainedChanged;
static uint8_t token[25], header[STEP], show, destination;
static unsigned offset;
/* A sealed header including its own CRC has a constant CRC residue. Keep
 * both raw headers as well as the running whole-bank digests. */
static uint8_t audited[2][STEP];
static bool paused, locked;

/* The simulated peripheral has no general address or arbitrary erase command.
 * It derives the inactive bank independently from the audited observations. */
static uint8_t *granted;
static unsigned nextErase, nextProgram, erases;
static bool verified;

/** @brief Issue one ordered schedule, never a grant to the selected show. */
static bool gate_Arm(void)
{
    ShowBankChoice_TypeDef choice = ShowBank_Select(show, status->banks, status->banks + 1);
    if (show == status->active.show || status->requested != show || locked || granted
        || player->state != SCENARIO_PLAYER_STATE_STOPPED || *epoch != view) return false;
    unsigned side;
    if (token[9] == 1 && choice == SHOW_BANK_EMPTY) side = 0;
    else if (!token[9] && (choice == SHOW_BANK_SELECT_A || choice == SHOW_BANK_SELECT_B))
        side = choice == SHOW_BANK_SELECT_A ? 1U : 0U;
    else return false;
    if (destination != side || (status->banks[side].state != SHOW_BANK_BLANK
        && status->banks[side].state != SHOW_BANK_COMMITTED)) return false;
    granted = library[show - 1][side];
    nextErase = status->banks[side].state == SHOW_BANK_BLANK ? 0 : 2;
    nextProgram = erases = 0;
    verified = false;
    return true;
}

/** @brief Consume the metadata or image erase grant before the atomic fake erase. */
static bool gate_Erase(unsigned sector)
{
    if (!granted || !nextErase || sector != nextErase - 1) return false;
    --nextErase;
    ++erases;
    memset(granted + sector * SECTOR, 0xff, SECTOR);
    return true;
}

/** @brief Test one small area, never a whole-sector polling loop. */
static bool gate_Blank(const uint8_t *bytes, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) if (bytes[i] != 0xff) return false;
    return true;
}

/** @brief Permit disjoint 32-byte slots, the header, then only verified DONE. */
static bool gate_Program(unsigned position, const uint8_t *bytes)
{
    if (!granted || nextErase || position != nextProgram || position > DONE) return false;
    if (position == DONE && (!verified || memcmp(bytes, "DONE", 4))) return false;
    unsigned size = position == DONE ? 4 : STEP;
    if (!gate_Blank(granted + position, size)) return false;
    nextProgram = position == SECTOR ? DONE : position + STEP;
    if (!gate_Blank(bytes, size)) memcpy(granted + position, bytes, size);
    return true;
}

void InstallSim_Init(uint8_t pairs[][2][SHOW_BANK_SIZE], ScenarioPlayer_TypeDef *playback,
                     const uint32_t *owner)
{
    library = pairs;
    player = playback;
    epoch = owner;
    status = ShowLibrary_GetStatus();
}

void InstallSim_Observe(unsigned side, unsigned position, const uint8_t *bytes)
{
    if (phase == AUDIT) {
        digest[side] = ScenarioImage_ExtendCrc32(digest[side], bytes, STEP);
        if (position == SECTOR) memcpy(audited[side], bytes, STEP);
    } else if (phase == RESCAN && side != destination) {
        if (position == SECTOR && memcmp(audited[side], bytes, STEP)) retainedChanged = true;
        check = ScenarioImage_ExtendCrc32(check, bytes, STEP);
    }
}

/** @brief Restart only the retained playback receipt, never the staged bytes. */
static bool install_Resume(void)
{
    if (!paused) return true;
    if (status->state == SHOW_LIBRARY_FAULT || player->state != SCENARIO_PLAYER_STATE_STOPPED)
        return false;
    if (status->active.show) {
        if (!ShowBank_Start(player->vm, status->entry)) return false;
    } else {
        const uint8_t *code;
        uint16_t length;
        if (!ScenarioImage_GetScenario(player->image, status->entry, &code, &length)
            || !ScenarioVm_Start(player->vm, code, length)) return false;
    }
    paused = false;
    player->state = SCENARIO_PLAYER_STATE_RUNNING;
    return true;
}

void InstallSim_Disconnect(void)
{
    if (granted) locked = true; /* Uncertain outcome: no further mutations. */
    granted = NULL;
    phase = IDLE;
    ShowTransfer_End();
    (void)install_Resume();
}

/** @brief Serialize an unaligned wire word. */
static void install_Write(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

/** @brief Await both full scans before allocating a transfer identity. */
static unsigned install_Open(const uint8_t *p, uint32_t now, uint8_t *out, uint16_t *size)
{
    if (phase != AUDIT) {
        if (locked || paused || !p[8] || p[8] > 8 || p[15] > 1
            || (!status->active.show && !player->image)
            || p[8] == status->active.show || !ShowLibrary_List(p[8])) return STATE;
        started = now;
        show = p[8];
        view = *epoch;
        digest[0] = digest[1] = 0;
        phase = AUDIT;
        return 0;
    }
    if (status->state == SHOW_LIBRARY_SCANNING && now - started < 10000U) return 0;
    phase = IDLE;
    if (status->state != SHOW_LIBRARY_LISTED || *epoch != view) return UNSAFE;
    uint8_t winner = 0xff;
    uint32_t old = 0, backup = 0;
    destination = 0;
    if (p[15]) {
        if (status->choice != SHOW_BANK_EMPTY) return UNSAFE;
    } else {
        if (status->choice != SHOW_BANK_SELECT_A && status->choice != SHOW_BANK_SELECT_B)
            return UNSAFE;
        winner = status->choice == SHOW_BANK_SELECT_B;
        destination = winner ^ 1U;
        ShowBankState_TypeDef peer = status->banks[destination].state;
        if (peer != SHOW_BANK_COMMITTED && peer != SHOW_BANK_BLANK) return UNSAFE;
        old = status->banks[winner].generation;
        backup = digest[winner];
    }
    unsigned error = ShowTransfer_Begin(p, 15, now, out);
    if (error) return error;
    memcpy(token, out + 8, 9);
    token[9] = p[15];
    token[10] = winner;
    install_Write(token + 11, old);
    install_Write(token + 15, backup);
    memcpy(token + 19, p + 9, 6);
    generation = old + 1U;
    memcpy(out + 8, token, sizeof(token));
    *size = 33;
    offset = 0;
    phase = OFFER;
    return 0;
}

/** @brief Construct the protected metadata from validated RAM and the audited pair. */
static void install_Header(const uint8_t *file)
{
    memcpy(header, "XBNK\1", 5);
    header[5] = show;
    header[6] = destination;
    header[7] = 2;
    install_Write(header + 8, generation);
    install_Write(header + 12, ~generation);
    memcpy(header + 16, file + 8, 2);
    memcpy(header + 18, file + 6, 2);
    memcpy(header + 20, token + 21, 4);
    memset(header + 24, 0xff, 4);
    install_Write(header + 28, ScenarioImage_CalculateCrc32(header, 28));
}

/** @brief Advance one mutation, blank check, recheck or readback per pass. */
static bool install_Step(const uint8_t *file, uint32_t now)
{
    switch (phase) {
    case BLACK:
        if (now - started >= SHOW_LIBRARY_TRANSITION_MS) return false;
        if (player->state == SCENARIO_PLAYER_STATE_STOPPED) {
            if (player->transport.isBusy(player->transport.context)) return false;
            offset = check = 0;
            phase = RECHECK;
        }
        break;
    case RECHECK: {
        unsigned side = offset / SHOW_BANK_SIZE;
        const uint8_t *p = library[show - 1][side] + offset % SHOW_BANK_SIZE;
        if (offset % SHOW_BANK_SIZE == SECTOR && memcmp(audited[side], p, STEP)) return false;
        if (status->banks[side].state == SHOW_BANK_BLANK && !gate_Blank(p, STEP)) return false;
        check = ScenarioImage_ExtendCrc32(check, p, STEP);
        offset += STEP;
        if (offset % SHOW_BANK_SIZE == 0) {
            if (check != digest[side]) return false;
            check = 0;
            if (side) {
                if (!gate_Arm()) return false;
                /* Probe the peripheral independently of the normal writer. */
                assert(!gate_Erase(0) && !gate_Erase(2));
                assert(!gate_Program(STEP, file) && !gate_Program(SECTOR, header));
                assert(!gate_Program(DONE, (const uint8_t *)"DONE"));
                install_Header(file);
                offset = 0;
                phase = nextErase ? ERASE_META : PROGRAM;
            }
        }
        break;
    }
    case ERASE_META:
    case ERASE_IMAGE:
        if (!gate_Erase(phase == ERASE_META)) return false;
        assert(!gate_Erase(phase == ERASE_META));
        offset = 0;
        phase = phase == ERASE_META ? CHECK_META : CHECK_IMAGE;
        break;
    case CHECK_META:
    case CHECK_IMAGE:
        if (!gate_Blank(granted + (phase == CHECK_META ? SECTOR : 0) + offset, STEP)) return false;
        offset += STEP;
        if (offset == SECTOR) {
            offset = 0;
            phase = phase == CHECK_META ? ERASE_IMAGE : PROGRAM;
        }
        break;
    case PROGRAM:
        if (!gate_Program(offset, file + offset)) return false;
        assert(!gate_Program(offset, file + offset));
        offset += STEP;
        if (offset == SECTOR) phase = HEADER;
        break;
    case HEADER:
        if (!gate_Program(SECTOR, header)) return false;
        assert(!gate_Program(DONE, (const uint8_t *)"DONE"));
        offset = 0;
        check = 0;
        phase = VERIFY;
        break;
    case VERIFY:
    case READBACK: {
        const uint8_t *actual = granted + offset;
        if (offset < SECTOR && phase == VERIFY)
            check = ScenarioImage_ExtendCrc32(check, actual, STEP);
        if (offset <= SECTOR) {
            if (memcmp(actual, offset == SECTOR ? header : file + offset, STEP)) return false;
        } else if (offset == DONE && phase == READBACK) {
            if (memcmp(actual, "DONE", 4) || !gate_Blank(actual + 4, STEP - 4)) return false;
        } else if (!gate_Blank(actual, STEP)) return false;
        offset += STEP;
        if (offset == SHOW_BANK_SIZE) {
            if (phase == VERIFY) {
                uint8_t crc[4];
                install_Write(crc, check);
                if (memcmp(crc, token + 21, 4)) return false;
                verified = true;
                phase = COMMIT;
            } else {
                ShowTransfer_End();
                if (!ShowLibrary_List(show)) return false;
                retainedChanged = false;
                check = 0;
                phase = RESCAN;
            }
        }
        break;
    }
    case COMMIT:
        assert(erases == (status->banks[destination].state == SHOW_BANK_BLANK ? 0U : 2U));
        if (!gate_Program(DONE, (const uint8_t *)"DONE")) return false;
        assert(!gate_Program(DONE, (const uint8_t *)"DONE"));
        offset = 0;
        phase = READBACK;
        break;
    default: return false;
    }
    return true;
}

/** @brief Require a complete matching backup before consuming the single confirmation. */
static unsigned install_Request(const UploadProtocolParser_TypeDef *frame, uint32_t now,
                                uint8_t *out, uint16_t *size)
{
    const uint8_t *p = frame->payload;
    if (frame->type == OPEN) {
        if (frame->payloadLength != 16) return LENGTH;
        return install_Open(p, now, out, size);
    }
    if (frame->payloadLength != (frame->type == SAVE ? 11 : 25)) return LENGTH;
    if (phase < OFFER || memcmp(p, token, 9)) return SESSION;
    const uint8_t *file = ShowTransfer_GetStage(token);
    if (phase == OFFER) {
        if (!file) return STATE;
        if (frame->type == SAVE) {
            if (token[9] || offset >= SHOW_BANK_SIZE || offset != p[9] + 256U * p[10])
                return COVERAGE;
            memcpy(out, p, 11);
            memcpy(out + 11, library[show - 1][token[10]] + offset, STEP);
            offset += STEP;
            *size = 11 + STEP;
            return 0;
        }
        if (memcmp(p, token, sizeof(token))) return MISMATCH;
        if (!token[9] && offset != SHOW_BANK_SIZE) return COVERAGE;
        started = now;
        paused = true;
        ScenarioPlayer_StopAfterBlack(player);
        phase = BLACK;
        return 0;
    }
    if (*epoch != view || now - started >= 15000U || status->state == SHOW_LIBRARY_FAULT)
        return UNSAFE;
    if (phase != RESCAN) return file && install_Step(file, now) ? 0 : UNSAFE;
    if (status->state == SHOW_LIBRARY_SCANNING) return 0;
    if (retainedChanged || check != digest[1U - destination]
        || status->state != SHOW_LIBRARY_LISTED || status->choice != (destination
        ? SHOW_BANK_SELECT_B : SHOW_BANK_SELECT_A)
        || status->banks[destination].generation != generation || !install_Resume()) return UNSAFE;
    granted = NULL;
    phase = IDLE;
    memcpy(out, token, sizeof(token));
    *size = sizeof(token);
    return 0;
}

size_t InstallSim_Process(uint32_t now, const UploadProtocolParser_TypeDef *frame, uint8_t *reply)
{
    if (phase == IDLE && paused) (void)install_Resume();
    if (!frame || (frame->type != UPLOAD_PROTOCOL_TYPE_GET_INFO
        && (frame->type < OPEN || frame->type > CONFIRM)))
        return ShowTransfer_Process(now, frame, reply);
    /* CONFIRM consumes the lease. The latched operation now owns the cache
     * until completion or the separate maintenance deadline. */
    if (phase < BLACK) (void)ShowTransfer_Process(now, NULL, reply);
    uint8_t out[43];
    uint16_t size = 0;
    unsigned error;
    if (frame->type == UPLOAD_PROTOCOL_TYPE_GET_INFO) {
        static const uint8_t info[] = {1, 0x18, 8, 2, 0, 2, 0, 0};
        memcpy(out, info, sizeof(info));
        size = sizeof(info);
        error = frame->payloadLength ? LENGTH : 0;
    } else {
        error = install_Request(frame, now, out, &size);
    }
    if (error) {
        if (phase >= BLACK) InstallSim_Disconnect();
        out[0] = (uint8_t)error;
        out[1] = frame->type;
        size = 2;
    }
    if (!size) return 0;
    return UploadProtocol_Encode(reply, UPLOAD_PROTOCOL_MAX_FRAME_SIZE,
        error ? UPLOAD_PROTOCOL_TYPE_ERROR : frame->type | 0x80U, frame->sequence, out, size);
}
