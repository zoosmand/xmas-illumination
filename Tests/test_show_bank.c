/*
 * Disposable host-only bank media and interruption model. No peripheral I/O.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_bank.h"
#include "show_image.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define SECTOR 4096U
#define HEADER SECTOR
#define MARKER (SECTOR + 256U)

typedef uint8_t TestBank_TypeDef[8192];
static TestBank_TypeDef library[8][2];
static TestBank_TypeDef snapshot[8][2];
static TestBank_TypeDef sample;
static TestBank_TypeDef replacement;
static unsigned eraseCuts;
static unsigned programCuts;

/** @brief Supply one snapshot as a sequence of borrowed chunks across tick wrap. */
static uint32_t test_Feed(uint8_t show, ShowBankSide_TypeDef side, const uint8_t *data)
{
    const uint32_t start = UINT32_MAX - 100U;
    uint32_t ticket = ShowBank_Begin(show, side, start);
    assert(ticket != 0U);
    for (unsigned pos = 0; pos < 8192; pos += 32) {
        uint8_t chunk[32];
        memcpy(chunk, data + pos, sizeof(chunk));
        assert(ShowBank_Feed(ticket, pos, chunk, sizeof(chunk), start + pos / 32));
    }
    return ticket;
}

/** @brief Reclassify from cold scan state, never from a cached descriptor. */
static ShowBankRecord_TypeDef test_Scan(uint8_t show, ShowBankSide_TypeDef side, const uint8_t *data)
{
    uint32_t id = test_Feed(show, side, data);
    ShowBankRecord_TypeDef result;
    for (unsigned i = 0; i < 500; ++i) {
        if (ShowBank_Process(id, 155U + i, &result)) {
            assert(result.show == show && result.side == side);
            return result;
        }
        assert(result.state == SHOW_BANK_UNKNOWN);
    }
    assert(false);
    return (ShowBankRecord_TypeDef){0};
}

/** @brief Reseal a deliberately altered header to test checks beyond the CRC. */
static void test_Seal(uint8_t *data)
{
    uint32_t crc = ScenarioImage_CalculateCrc32(data + HEADER, 28);
    for (unsigned i = 0; i < 4; ++i) data[HEADER + 28 + i] = (uint8_t)(crc >> (8 * i));
}

/** @brief Check all IDs, protected fields, reserved space and commit predicates. */
static void test_Records(void)
{
    for (uint8_t show = 1; show <= 8; ++show) {
        const uint8_t *a = library[show - 1][0];
        const uint8_t *b = library[show - 1][1];
        ShowBankRecord_TypeDef left = test_Scan(show, SHOW_BANK_A, a);
        ShowBankRecord_TypeDef right = test_Scan(show, SHOW_BANK_B, b);
        assert(left.generation == 42 && right.generation == 41);
        assert(left.imageCrc == 0x2F8B34E4U && right.imageCrc == left.imageCrc);
        assert(ShowBank_Select(show, &left, &right) == SHOW_BANK_SELECT_A);
        assert(ShowBank_Select(show, &right, &left) == SHOW_BANK_UNRESOLVED);
        assert(test_Scan(show, SHOW_BANK_A, b).state == SHOW_BANK_INVALID);
        uint8_t other = (uint8_t)(show % 8 + 1);
        assert(test_Scan(other, SHOW_BANK_A, a).state == SHOW_BANK_INVALID);
        assert(ShowBank_Select(other, &left, &right) == SHOW_BANK_UNRESOLVED);
    }
    const uint8_t *base = library[0][0];
    for (unsigned i = 0; i < 32; ++i) {
        memcpy(sample, base, sizeof(sample));
        sample[HEADER + i] ^= 1U;
        if (i < 28) test_Seal(sample);
        assert(test_Scan(1, SHOW_BANK_A, sample).state == SHOW_BANK_INVALID);
    }
    const unsigned dirty[] = {HEADER + 32, MARKER - 1, MARKER + 4, 8191, 0, 4095};
    for (unsigned i = 0; i < sizeof(dirty) / sizeof(*dirty); ++i) {
        memcpy(sample, base, sizeof(sample));
        sample[dirty[i]] ^= 1U;
        assert(test_Scan(1, SHOW_BANK_A, sample).state == SHOW_BANK_INVALID);
    }
    for (unsigned i = 0; i < 32; ++i) {
        memcpy(sample, base, sizeof(sample));
        sample[MARKER + i / 8] ^= (uint8_t)(1U << (i % 8));
        bool torn = sample[MARKER + i / 8] > base[MARKER + i / 8];
        assert(test_Scan(1, SHOW_BANK_A, sample).state ==
               (torn ? SHOW_BANK_INCOMPLETE : SHOW_BANK_INVALID));
    }
    memset(sample, 0xFF, sizeof(sample));
    assert(test_Scan(1, SHOW_BANK_A, sample).state == SHOW_BANK_BLANK);
    sample[4095] = 0;
    assert(test_Scan(1, SHOW_BANK_A, sample).state == SHOW_BANK_ORPHAN);
    sample[4095] = 0xFF;
    sample[8191] = 0;
    assert(test_Scan(1, SHOW_BANK_A, sample).state == SHOW_BANK_INVALID);
}

/** @brief Separate ambiguity and incomplete observations from exhausted candidates. */
static void test_Order(void)
{
    ShowBankRecord_TypeDef a = test_Scan(1, SHOW_BANK_A, library[0][0]);
    ShowBankRecord_TypeDef b = test_Scan(1, SHOW_BANK_B, library[0][1]);
    b.generation = a.generation;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_AMBIGUOUS_A);
    b.generation += 0x80000000U;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_AMBIGUOUS_A);
    --b.generation;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_SELECT_B);
    b.generation += 2U;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_SELECT_A);
    assert(ShowBank_Select(1, &a, NULL) == SHOW_BANK_UNRESOLVED);
    b.state = SHOW_BANK_UNKNOWN;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_UNRESOLVED);
    a.state = SHOW_BANK_INCOMPLETE;
    b.state = SHOW_BANK_INVALID;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_NO_VALID);
    a.state = b.state = SHOW_BANK_BLANK;
    assert(ShowBank_Select(1, &a, &b) == SHOW_BANK_EMPTY);
}

/** @brief Truncation, transposed chunks, cancellation and timeouts are not media verdicts. */
static void test_Failures(void)
{
    ShowBankRecord_TypeDef record = {.state = SHOW_BANK_COMMITTED};
    assert(!ShowBank_Begin(0, SHOW_BANK_A, 0) && !ShowBank_Begin(9, SHOW_BANK_A, 0));
    assert(!ShowBank_Begin(1, (ShowBankSide_TypeDef)2, 0));
    uint32_t old = ShowBank_Begin(1, SHOW_BANK_A, 0);
    assert(!ShowBank_Begin(2, SHOW_BANK_B, 0));
    assert(ShowBank_Feed(old, 0, sample, 32, 0));
    assert(!ShowBank_Feed(old, 0, sample, 32, 0));
    uint32_t id = ShowBank_Begin(1, SHOW_BANK_A, 0);
    assert(id && id != old);
    ShowBank_Cancel(old);
    assert(!ShowBank_Feed(old, 0, sample, 32, 0));
    assert(ShowBank_Process(old, 0, &record) && record.state == SHOW_BANK_UNKNOWN);
    assert(ShowBank_Feed(id, 0, sample, 32, 1));
    assert(ShowBank_Process(id, 2, &record) && record.state == SHOW_BANK_UNKNOWN);
    id = ShowBank_Begin(1, SHOW_BANK_A, 0);
    assert(!ShowBank_Feed(id, 32, sample, 32, 0));
    id = ShowBank_Begin(1, SHOW_BANK_A, 0);
    assert(!ShowBank_Feed(id, 0, sample, 31, 0));
    id = ShowBank_Begin(1, SHOW_BANK_A, 0);
    assert(!ShowBank_Feed(id, 0, sample, 32, SHOW_BANK_TIMEOUT_MS));
    id = test_Feed(1, SHOW_BANK_A, library[0][0]);
    assert(ShowBank_Process(id, SHOW_BANK_TIMEOUT_MS - 101U, &record));
    assert(record.state == SHOW_BANK_UNKNOWN);
    id = test_Feed(1, SHOW_BANK_A, library[0][0]);
    assert(!ShowBank_Process(id, 155, &record));
    assert(ShowBank_Process(id, 155 + SHOW_IMAGE_TIMEOUT_MS, &record));
    assert(record.state == SHOW_BANK_UNKNOWN);
    id = test_Feed(1, SHOW_BANK_A, library[0][0]);
    assert(!ShowBank_Process(id, 155, &record));
    ShowBank_Cancel(id);
    uint32_t held = ShowImage_Begin(1, sample, 4096, 0);
    assert(held && test_Scan(1, SHOW_BANK_A, library[0][0]).state == SHOW_BANK_UNKNOWN);
    assert(ShowImage_Release(held));
    assert(test_Scan(1, SHOW_BANK_A, library[0][0]).state == SHOW_BANK_COMMITTED);
}

/** @brief Reboot classification at a cut. The retained peer is immutable throughout. */
static void test_Cut(ShowBankSide_TypeDef target, ShowBankRecord_TypeDef keep, bool complete)
{
    ShowBankRecord_TypeDef changed = test_Scan(5, target, library[4][target]);
    ShowBankChoice_TypeDef choice = target == SHOW_BANK_A ? ShowBank_Select(5, &changed, &keep)
                                                        : ShowBank_Select(5, &keep, &changed);
    assert(choice == ((target == SHOW_BANK_A) == complete ? SHOW_BANK_SELECT_A : SHOW_BANK_SELECT_B));
    if (complete) {
        assert(changed.state == SHOW_BANK_COMMITTED && changed.generation == 0);
    } else {
        assert(changed.state != SHOW_BANK_COMMITTED);
    }
}

/** @brief Model one disjoint program; reset after every actual one-to-zero transition. */
static void test_Program(ShowBankSide_TypeDef target, ShowBankRecord_TypeDef keep,
                         unsigned offset, unsigned length)
{
    uint8_t *media = library[4][target];
    assert(length <= 32 && offset % 32 == 0 && offset + length <= 8192);
    for (unsigned i = offset; i < offset + length; ++i) {
        assert(media[i] == 0xFF);
        for (unsigned bit = 1; bit <= 128; bit <<= 1) {
            if ((replacement[i] & bit) == 0) {
                media[i] &= (uint8_t)~bit;
                ++programCuts;
                test_Cut(target, keep, offset == MARKER && !memcmp(media + MARKER, "DONE", 4));
            }
        }
    }
}

/** @brief Erase metadata before image, program image before metadata, commit once last. */
static void test_Replace(ShowBankSide_TypeDef target)
{
    ShowBankSide_TypeDef peer = target == SHOW_BANK_A ? SHOW_BANK_B : SHOW_BANK_A;
    uint8_t *media = library[4][target];
    assert(fread(media, 1, 8192, stdin) == 8192);
    assert(fread(library[4][peer], 1, 8192, stdin) == 8192);
    assert(fread(replacement, 1, 8192, stdin) == 8192);
    memcpy(snapshot, library, sizeof(library));
    ShowBankRecord_TypeDef keep = test_Scan(5, peer, library[4][peer]);
    assert(keep.state == SHOW_BANK_COMMITTED && keep.generation == UINT32_MAX);
    assert(test_Scan(5, target, media).generation == UINT32_MAX - 1U);
    for (unsigned sector = 0; sector < 2; ++sector) {
        unsigned start = sector == 0 ? HEADER : 0;
        for (unsigned i = 0; i < SECTOR; ++i) {
            media[start + i] = 0xFF;
            ++eraseCuts;
            test_Cut(target, keep, false);
        }
    }
    for (unsigned i = 0; i < SECTOR; i += 32) test_Program(target, keep, i, 32);
    test_Program(target, keep, HEADER, 32);
    assert(test_Scan(5, target, media).state == SHOW_BANK_INCOMPLETE);
    test_Program(target, keep, MARKER, 4);
    assert(!memcmp(media, replacement, 8192));
    memcpy(snapshot[4][target], replacement, 8192);
    assert(!memcmp(library, snapshot, sizeof(library)));
}

/** @brief Consume independent Python records, including inner failures with valid outer CRCs. */
int main(void)
{
    assert(fread(library, 1, sizeof(library), stdin) == sizeof(library));
    test_Records();
    test_Order();
    test_Failures();
    test_Replace(SHOW_BANK_A);
    test_Replace(SHOW_BANK_B);
    unsigned count = 0;
    int valid;
    while ((valid = getchar()) != EOF) {
        assert(fread(sample, 1, sizeof(sample), stdin) == sizeof(sample));
        assert(test_Scan(1, SHOW_BANK_A, sample).state ==
               (valid ? SHOW_BANK_COMMITTED : SHOW_BANK_INVALID));
        ++count;
    }
    assert(!ferror(stdin) && count == 40);
    printf("banks: %u inner fixtures, %u erase-byte and %u program-bit cuts passed\n",
           count, eraseCuts, programCuts);
    return 0;
}
