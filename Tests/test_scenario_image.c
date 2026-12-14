/*
 * Host tests for portable scenario image validation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "scenario_image.h"

#define TARGET_PIXELS 16U

static const uint8_t documentedImage[] = {
    0x58U, 0x4DU, 0x41U, 0x53U, 0x01U, 0x01U, 0x02U, 0x10U,
    0x2AU, 0x00U, 0x04U, 0xA5U, 0xE0U, 0x83U, 0xADU, 0xADU,
    0x18U, 0x00U, 0x0CU, 0x00U, 0x24U, 0x00U, 0x06U, 0x00U,
    0x07U, 0x00U, 0x02U, 0xFFU, 0x00U, 0x00U, 0x04U, 0x05U,
    0xE8U, 0x03U, 0x08U, 0x00U, 0x02U, 0x00U, 0xFFU, 0x00U,
    0x04U, 0x00U
};

static void writeU16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void writeU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static void refreshCrc(uint8_t *image)
{
    uint8_t covered[SCENARIO_IMAGE_CAPACITY - 4U];
    uint16_t imageLength = (uint16_t)((uint16_t)image[8]
                           | ((uint16_t)image[9] << 8U));
    uint16_t secondLength = (uint16_t)(imageLength - SCENARIO_IMAGE_HEADER_SIZE);
    uint32_t crc;

    memcpy(covered, image, 12U);
    memcpy(&covered[12], &image[SCENARIO_IMAGE_HEADER_SIZE], secondLength);
    crc = ScenarioImage_CalculateCrc32(covered,
                                       (uint16_t)(12U + secondLength));
    writeU32(&image[12], crc);
}

static uint16_t buildSingleScenario(uint8_t *image,
                                    const uint8_t *bytecode,
                                    uint16_t bytecodeLength)
{
    uint16_t imageLength = (uint16_t)(SCENARIO_IMAGE_HEADER_SIZE
                           + SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE
                           + bytecodeLength);

    memset(image, 0xFF, SCENARIO_IMAGE_CAPACITY);
    image[0] = 0x58U;
    image[1] = 0x4DU;
    image[2] = 0x41U;
    image[3] = 0x53U;
    image[4] = SCENARIO_IMAGE_STORAGE_VERSION;
    image[5] = SCENARIO_IMAGE_INSTRUCTION_VERSION;
    image[6] = 1U;
    image[7] = TARGET_PIXELS;
    writeU16(&image[8], imageLength);
    image[10] = SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE;
    image[11] = SCENARIO_IMAGE_VALID_MARKER;
    writeU16(&image[16], 20U);
    writeU16(&image[18], bytecodeLength);
    memcpy(&image[20], bytecode, bytecodeLength);
    refreshCrc(image);
    return imageLength;
}

static ScenarioImageStatus_TypeDef validateSingleScenario(
    const uint8_t *bytecode, uint16_t bytecodeLength)
{
    uint8_t imageBytes[SCENARIO_IMAGE_CAPACITY];
    ScenarioImage_TypeDef image;
    uint16_t imageLength = buildSingleScenario(imageBytes, bytecode,
                                                bytecodeLength);

    return ScenarioImage_Validate(&image, imageBytes, imageLength,
                                  TARGET_PIXELS);
}

static void testCrc32(void)
{
    static const uint8_t check[] = "123456789";

    assert(ScenarioImage_CalculateCrc32(check, 9U) == 0xCBF43926UL);
    assert(ScenarioImage_CalculateCrc32(NULL, 0U) == 0U);
    assert(ScenarioImage_CalculateCrc32(NULL, 1U) == 0U);
    for (uint16_t split = 0U; split <= 9U; ++split) {
        uint32_t first = ScenarioImage_ExtendCrc32(0U, check, split);
        assert(first == ScenarioImage_CalculateCrc32(check, split));
        assert(ScenarioImage_ExtendCrc32(first, NULL, 0U) == first);
        assert(ScenarioImage_ExtendCrc32(first, check + split, (uint16_t)(9U - split))
               == 0xCBF43926UL);
    }
    assert(ScenarioImage_ExtendCrc32(123U, NULL, 1U) == 0U);
}

static void testDocumentedImage(void)
{
    ScenarioImage_TypeDef image;
    const uint8_t *bytecode;
    uint16_t bytecodeLength;

    assert(sizeof(documentedImage) == 42U);
    assert(ScenarioImage_Validate(&image, documentedImage,
                                  (uint16_t)sizeof(documentedImage),
                                  TARGET_PIXELS) == SCENARIO_IMAGE_STATUS_OK);
    assert(image.bytes == documentedImage);
    assert(image.imageLength == 42U);
    assert(image.scenarioCount == 2U);
    assert(image.pixelCount == TARGET_PIXELS);

    assert(ScenarioImage_GetScenario(&image, 0U, &bytecode,
                                     &bytecodeLength));
    assert(bytecode == &documentedImage[0x18]);
    assert(bytecodeLength == 12U);
    assert(ScenarioImage_GetScenario(&image, 1U, &bytecode,
                                     &bytecodeLength));
    assert(bytecode == &documentedImage[0x24]);
    assert(bytecodeLength == 6U);
    assert(!ScenarioImage_GetScenario(&image, 2U, &bytecode,
                                      &bytecodeLength));
}

static void testHeaderFailuresAndClearedOutput(void)
{
    uint8_t bytes[sizeof(documentedImage)];
    uint8_t oversized[SCENARIO_IMAGE_CAPACITY + 1U];
    ScenarioImage_TypeDef image = { documentedImage, 42U, 2U, TARGET_PIXELS };

    assert(ScenarioImage_Validate(NULL, documentedImage, 42U,
                                  TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT);
    assert(ScenarioImage_Validate(&image, NULL, 42U, TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT);
    assert(image.bytes == NULL && image.imageLength == 0U
           && image.scenarioCount == 0U && image.pixelCount == 0U);
    assert(ScenarioImage_Validate(&image, documentedImage, 15U, TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_TRUNCATED_HEADER);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[0] ^= 1U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_MAGIC);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[4] = 2U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_UNSUPPORTED_STORAGE_VERSION);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[5] = 2U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_UNSUPPORTED_INSTRUCTION_VERSION);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[6] = 0U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_SCENARIO_COUNT);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[6] = SCENARIO_IMAGE_MAX_SCENARIOS + 1U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_SCENARIO_COUNT);

    assert(ScenarioImage_Validate(&image, documentedImage, sizeof(bytes), 15U)
           == SCENARIO_IMAGE_STATUS_INVALID_PIXEL_COUNT);

    memcpy(bytes, documentedImage, sizeof(bytes));
    writeU16(&bytes[8], 20U);
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH);

    memset(oversized, 0, sizeof(oversized));
    memcpy(oversized, documentedImage, sizeof(documentedImage));
    writeU16(&oversized[8], SCENARIO_IMAGE_CAPACITY + 1U);
    assert(ScenarioImage_Validate(&image, oversized, sizeof(oversized),
                                  TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[10] = 5U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY_ENTRY_SIZE);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[11] = 0U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_VALID_MARKER);

    memcpy(bytes, documentedImage, sizeof(bytes));
    bytes[12] ^= 1U;
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_CRC_MISMATCH);
}

static void testDocumentedNegativeBytecodeVectors(void)
{
    static const uint8_t argumentNotEnd[] = { 0x09U, 0x00U };
    static const uint8_t depthFive[] = {
        0x07U, 0x01U, 0x07U, 0x01U, 0x07U, 0x01U, 0x07U, 0x01U,
        0x07U, 0x01U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x00U
    };
    static const uint8_t earlyEnd[] = { 0x00U, 0x00U };
    static const uint8_t invalidShift[] = { 0x06U, 0x02U, 0x00U };

    assert(validateSingleScenario(argumentNotEnd, sizeof(argumentNotEnd))
           == SCENARIO_IMAGE_STATUS_MISSING_END);
    assert(validateSingleScenario(depthFive, sizeof(depthFive))
           == SCENARIO_IMAGE_STATUS_LOOP_DEPTH_EXCEEDED);
    assert(validateSingleScenario(earlyEnd, sizeof(earlyEnd))
           == SCENARIO_IMAGE_STATUS_INVALID_END);
    assert(validateSingleScenario(invalidShift, sizeof(invalidShift))
           == SCENARIO_IMAGE_STATUS_INVALID_SHIFT_DIRECTION);
}

static void testAdditionalBytecodeFailures(void)
{
    static const uint8_t invalidOpcode[] = { 0x0AU, 0x00U };
    static const uint8_t truncatedFill[] = { 0x02U, 0x00U };
    static const uint8_t invalidPixel[] = {
        0x03U, TARGET_PIXELS, 0U, 0U, 0U, 0x00U
    };
    static const uint8_t unmatchedEndLoop[] = { 0x08U, 0x00U };
    static const uint8_t endInsideLoop[] = { 0x07U, 0x01U, 0x00U };

    assert(validateSingleScenario(invalidOpcode, sizeof(invalidOpcode))
           == SCENARIO_IMAGE_STATUS_INVALID_OPCODE);
    assert(validateSingleScenario(truncatedFill, sizeof(truncatedFill))
           == SCENARIO_IMAGE_STATUS_TRUNCATED_INSTRUCTION);
    assert(validateSingleScenario(invalidPixel, sizeof(invalidPixel))
           == SCENARIO_IMAGE_STATUS_INVALID_PIXEL_INDEX);
    assert(validateSingleScenario(unmatchedEndLoop, sizeof(unmatchedEndLoop))
           == SCENARIO_IMAGE_STATUS_UNMATCHED_END_LOOP);
    assert(validateSingleScenario(endInsideLoop, sizeof(endInsideLoop))
           == SCENARIO_IMAGE_STATUS_INVALID_END);
}

static void testDirectoryFailures(void)
{
    uint8_t bytes[sizeof(documentedImage)];
    ScenarioImage_TypeDef image;

    memcpy(bytes, documentedImage, sizeof(bytes));
    writeU16(&bytes[16], 25U);
    refreshCrc(bytes);
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY);

    memcpy(bytes, documentedImage, sizeof(bytes));
    writeU16(&bytes[18], 0U);
    refreshCrc(bytes);
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY);

    memcpy(bytes, documentedImage, sizeof(bytes));
    writeU16(&bytes[20], 37U);
    refreshCrc(bytes);
    assert(ScenarioImage_Validate(&image, bytes, sizeof(bytes), TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY);

    assert(ScenarioImage_Validate(&image, documentedImage,
                                  (uint16_t)(sizeof(documentedImage) - 1U),
                                  TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH);
}

static void testBoundaryImages(void)
{
    uint8_t bytes[SCENARIO_IMAGE_CAPACITY];
    uint8_t maximumBytecode[492U];
    ScenarioImage_TypeDef image;
    static const uint8_t endOnly[] = { 0x00U };
    uint16_t length;
    uint16_t index;

    length = buildSingleScenario(bytes, endOnly, sizeof(endOnly));
    assert(length == 21U);
    assert(ScenarioImage_Validate(&image, bytes, length, TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_OK);

    memset(maximumBytecode, 0x01, sizeof(maximumBytecode));
    maximumBytecode[sizeof(maximumBytecode) - 1U] = 0x00U;
    length = buildSingleScenario(bytes, maximumBytecode,
                                 sizeof(maximumBytecode));
    assert(length == SCENARIO_IMAGE_CAPACITY);
    assert(ScenarioImage_Validate(&image, bytes, length, TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_OK);

    memset(bytes, 0xFF, sizeof(bytes));
    bytes[0] = 0x58U;
    bytes[1] = 0x4DU;
    bytes[2] = 0x41U;
    bytes[3] = 0x53U;
    bytes[4] = 1U;
    bytes[5] = 1U;
    bytes[6] = 16U;
    bytes[7] = TARGET_PIXELS;
    writeU16(&bytes[8], 96U);
    bytes[10] = 4U;
    bytes[11] = 0xA5U;
    for (index = 0U; index < 16U; index++) {
        writeU16(&bytes[16U + index * 4U], (uint16_t)(80U + index));
        writeU16(&bytes[18U + index * 4U], 1U);
        bytes[80U + index] = 0x00U;
    }
    refreshCrc(bytes);
    assert(ScenarioImage_Validate(&image, bytes, 96U, TARGET_PIXELS)
           == SCENARIO_IMAGE_STATUS_OK);
    assert(image.scenarioCount == 16U);
}

static void testLoopDepthFour(void)
{
    static const uint8_t depthFour[] = {
        0x07U, 0x01U, 0x07U, 0x01U, 0x07U, 0x01U, 0x07U, 0x01U,
        0x08U, 0x08U, 0x08U, 0x08U, 0x00U
    };

    assert(validateSingleScenario(depthFour, sizeof(depthFour))
           == SCENARIO_IMAGE_STATUS_OK);
}

int main(void)
{
    testCrc32();
    testDocumentedImage();
    testHeaderFailuresAndClearedOutput();
    testDocumentedNegativeBytecodeVectors();
    testAdditionalBytecodeFailures();
    testDirectoryFailures();
    testBoundaryImages();
    testLoopDepthFour();
    return 0;
}
