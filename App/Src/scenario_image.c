/*
 * Portable scenario image validation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_image.h"
#include <stddef.h>

#define SCENARIO_IMAGE_MAGIC_0             0x58U
#define SCENARIO_IMAGE_MAGIC_1             0x4DU
#define SCENARIO_IMAGE_MAGIC_2             0x41U
#define SCENARIO_IMAGE_MAGIC_3             0x53U
#define SCENARIO_IMAGE_CRC_INITIAL         0xFFFFFFFFUL
#define SCENARIO_IMAGE_CRC_FINAL_XOR       0xFFFFFFFFUL
#define SCENARIO_IMAGE_CRC_POLYNOMIAL      0xEDB88320UL

static uint16_t ScenarioImage_ReadU16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0]
                      | ((uint16_t)bytes[1] << 8U));
}

static uint32_t ScenarioImage_ReadU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0]
           | ((uint32_t)bytes[1] << 8U)
           | ((uint32_t)bytes[2] << 16U)
           | ((uint32_t)bytes[3] << 24U);
}

static uint32_t ScenarioImage_UpdateCrc32(uint32_t crc,
                                          const uint8_t *data,
                                          uint16_t length)
{
    uint16_t byteIndex;

    for (byteIndex = 0U; byteIndex < length; byteIndex++) {
        uint8_t bitIndex;

        crc ^= data[byteIndex];
        for (bitIndex = 0U; bitIndex < 8U; bitIndex++) {
            if ((crc & 1U) != 0U) {
                crc = (crc >> 1U) ^ SCENARIO_IMAGE_CRC_POLYNOMIAL;
            } else {
                crc >>= 1U;
            }
        }
    }

    return crc;
}

uint32_t ScenarioImage_CalculateCrc32(const uint8_t *data, uint16_t length)
{
    uint32_t crc = SCENARIO_IMAGE_CRC_INITIAL;

    if (data == NULL && length != 0U) {
        return 0U;
    }

    if (length != 0U) {
        crc = ScenarioImage_UpdateCrc32(crc, data, length);
    }

    return crc ^ SCENARIO_IMAGE_CRC_FINAL_XOR;
}

uint32_t ScenarioImage_ExtendCrc32(uint32_t previous, const uint8_t *data, uint16_t length)
{
    if (data == NULL && length != 0U) {
        return 0U;
    }
    uint32_t crc = previous ^ SCENARIO_IMAGE_CRC_FINAL_XOR;
    return ScenarioImage_UpdateCrc32(crc, data, length) ^ SCENARIO_IMAGE_CRC_FINAL_XOR;
}

ScenarioImageStatus_TypeDef ScenarioImage_ValidateBytecode(
    const uint8_t *bytecode, uint16_t length, uint8_t pixelCount)
{
    uint16_t offset = 0U;
    uint8_t loopDepth = 0U;

    if (bytecode == NULL || length == 0U || pixelCount == 0U
        || pixelCount > SCENARIO_IMAGE_MAX_PIXELS) {
        return SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;
    }

    while (offset < length) {
        uint8_t opcode = bytecode[offset];
        uint8_t instructionLength;

        switch (opcode) {
        case SCENARIO_OPCODE_END:
            if (loopDepth != 0U || offset != (uint16_t)(length - 1U)) {
                return SCENARIO_IMAGE_STATUS_INVALID_END;
            }
            return SCENARIO_IMAGE_STATUS_OK;

        case SCENARIO_OPCODE_CLEAR:
        case SCENARIO_OPCODE_SHOW:
            instructionLength = 1U;
            break;

        case SCENARIO_OPCODE_FILL:
            instructionLength = 4U;
            break;

        case SCENARIO_OPCODE_SET_PIXEL:
            instructionLength = 5U;
            break;

        case SCENARIO_OPCODE_WAIT:
            instructionLength = 3U;
            break;

        case SCENARIO_OPCODE_SHIFT:
        case SCENARIO_OPCODE_LOOP:
        case SCENARIO_OPCODE_BRIGHTNESS:
            instructionLength = 2U;
            break;

        case SCENARIO_OPCODE_END_LOOP:
            if (loopDepth == 0U) {
                return SCENARIO_IMAGE_STATUS_UNMATCHED_END_LOOP;
            }
            loopDepth--;
            instructionLength = 1U;
            break;

        default:
            return SCENARIO_IMAGE_STATUS_INVALID_OPCODE;
        }

        if ((uint32_t)offset + instructionLength > length) {
            return SCENARIO_IMAGE_STATUS_TRUNCATED_INSTRUCTION;
        }

        if (opcode == SCENARIO_OPCODE_SET_PIXEL
            && bytecode[offset + 1U] >= pixelCount) {
            return SCENARIO_IMAGE_STATUS_INVALID_PIXEL_INDEX;
        }

        if (opcode == SCENARIO_OPCODE_SHIFT
            && bytecode[offset + 1U] > 1U) {
            return SCENARIO_IMAGE_STATUS_INVALID_SHIFT_DIRECTION;
        }

        if (opcode == SCENARIO_OPCODE_LOOP) {
            loopDepth++;
            if (loopDepth > SCENARIO_IMAGE_MAX_LOOP_DEPTH) {
                return SCENARIO_IMAGE_STATUS_LOOP_DEPTH_EXCEEDED;
            }
        }

        offset = (uint16_t)(offset + instructionLength);
    }

    return SCENARIO_IMAGE_STATUS_MISSING_END;
}

ScenarioImageStatus_TypeDef ScenarioImage_ValidateHeader(
    const uint8_t *bytes, uint16_t availableLength, uint8_t requiredPixelCount,
    uint16_t *imageLength)
{
    uint8_t scenarioCount;
    uint8_t pixelCount;
    uint16_t declaredLength;
    uint16_t directoryEnd;

    if (imageLength == NULL) {
        return SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;
    }
    *imageLength = 0U;

    if (bytes == NULL || requiredPixelCount == 0U
        || requiredPixelCount > SCENARIO_IMAGE_MAX_PIXELS) {
        return SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;
    }

    if (availableLength < SCENARIO_IMAGE_HEADER_SIZE) {
        return SCENARIO_IMAGE_STATUS_TRUNCATED_HEADER;
    }

    if (bytes[0] != SCENARIO_IMAGE_MAGIC_0
        || bytes[1] != SCENARIO_IMAGE_MAGIC_1
        || bytes[2] != SCENARIO_IMAGE_MAGIC_2
        || bytes[3] != SCENARIO_IMAGE_MAGIC_3) {
        return SCENARIO_IMAGE_STATUS_INVALID_MAGIC;
    }

    if (bytes[4] != SCENARIO_IMAGE_STORAGE_VERSION) {
        return SCENARIO_IMAGE_STATUS_UNSUPPORTED_STORAGE_VERSION;
    }

    if (bytes[5] != SCENARIO_IMAGE_INSTRUCTION_VERSION) {
        return SCENARIO_IMAGE_STATUS_UNSUPPORTED_INSTRUCTION_VERSION;
    }

    scenarioCount = bytes[6];
    if (scenarioCount == 0U || scenarioCount > SCENARIO_IMAGE_MAX_SCENARIOS) {
        return SCENARIO_IMAGE_STATUS_INVALID_SCENARIO_COUNT;
    }

    pixelCount = bytes[7];
    if (pixelCount != requiredPixelCount
        || pixelCount > SCENARIO_IMAGE_MAX_PIXELS) {
        return SCENARIO_IMAGE_STATUS_INVALID_PIXEL_COUNT;
    }

    declaredLength = ScenarioImage_ReadU16(&bytes[8]);
    if (declaredLength > SCENARIO_IMAGE_CAPACITY) {
        return SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH;
    }

    if (bytes[10] != SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE) {
        return SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY_ENTRY_SIZE;
    }

    if (bytes[11] != SCENARIO_IMAGE_VALID_MARKER) {
        return SCENARIO_IMAGE_STATUS_INVALID_VALID_MARKER;
    }

    directoryEnd = (uint16_t)(SCENARIO_IMAGE_HEADER_SIZE
                   + ((uint16_t)scenarioCount
                      * SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE));
    if (declaredLength < directoryEnd + scenarioCount) {
        return SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH;
    }

    *imageLength = declaredLength;
    return SCENARIO_IMAGE_STATUS_OK;
}

ScenarioImageStatus_TypeDef ScenarioImage_Validate(
    ScenarioImage_TypeDef *image, const uint8_t *bytes, uint16_t cacheLength,
    uint8_t requiredPixelCount)
{
    uint8_t scenarioCount;
    uint8_t pixelCount;
    uint16_t imageLength;
    uint16_t directoryEnd;
    uint16_t expectedOffset;
    uint32_t calculatedCrc;
    uint32_t storedCrc;
    uint8_t scenarioIndex;

    if (image == NULL) {
        return SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT;
    }

    image->bytes = NULL;
    image->imageLength = 0U;
    image->scenarioCount = 0U;
    image->pixelCount = 0U;

    {
        ScenarioImageStatus_TypeDef headerStatus = ScenarioImage_ValidateHeader(
            bytes, cacheLength, requiredPixelCount, &imageLength);

        if (headerStatus != SCENARIO_IMAGE_STATUS_OK) {
            return headerStatus;
        }
    }

    if (imageLength > cacheLength) {
        return SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH;
    }

    scenarioCount = bytes[6];
    pixelCount = bytes[7];
    directoryEnd = (uint16_t)(SCENARIO_IMAGE_HEADER_SIZE
                   + ((uint16_t)scenarioCount
                      * SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE));

    calculatedCrc = SCENARIO_IMAGE_CRC_INITIAL;
    calculatedCrc = ScenarioImage_UpdateCrc32(calculatedCrc, bytes, 12U);
    calculatedCrc = ScenarioImage_UpdateCrc32(
        calculatedCrc, &bytes[SCENARIO_IMAGE_HEADER_SIZE],
        (uint16_t)(imageLength - SCENARIO_IMAGE_HEADER_SIZE));
    calculatedCrc ^= SCENARIO_IMAGE_CRC_FINAL_XOR;
    storedCrc = ScenarioImage_ReadU32(&bytes[12]);
    if (calculatedCrc != storedCrc) {
        return SCENARIO_IMAGE_STATUS_CRC_MISMATCH;
    }

    expectedOffset = directoryEnd;
    for (scenarioIndex = 0U; scenarioIndex < scenarioCount; scenarioIndex++) {
        uint16_t entryAddress = (uint16_t)(SCENARIO_IMAGE_HEADER_SIZE
                                + ((uint16_t)scenarioIndex
                                   * SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE));
        uint16_t scenarioOffset = ScenarioImage_ReadU16(&bytes[entryAddress]);
        uint16_t scenarioLength = ScenarioImage_ReadU16(&bytes[entryAddress + 2U]);
        uint32_t scenarioEnd = (uint32_t)scenarioOffset + scenarioLength;
        ScenarioImageStatus_TypeDef status;

        if (scenarioOffset != expectedOffset || scenarioLength == 0U
            || scenarioEnd > imageLength) {
            return SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY;
        }

        status = ScenarioImage_ValidateBytecode(&bytes[scenarioOffset],
                                                scenarioLength, pixelCount);
        if (status != SCENARIO_IMAGE_STATUS_OK) {
            return status;
        }

        expectedOffset = (uint16_t)scenarioEnd;
    }

    if (expectedOffset != imageLength) {
        return SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY;
    }

    image->bytes = bytes;
    image->imageLength = imageLength;
    image->scenarioCount = scenarioCount;
    image->pixelCount = pixelCount;
    return SCENARIO_IMAGE_STATUS_OK;
}

bool ScenarioImage_GetScenario(const ScenarioImage_TypeDef *image,
                               uint8_t scenarioIndex,
                               const uint8_t **bytecode,
                               uint16_t *bytecodeLength)
{
    uint16_t entryAddress;
    uint16_t scenarioOffset;
    uint16_t scenarioLength;
    uint32_t scenarioEnd;

    if (image == NULL || image->bytes == NULL || bytecode == NULL
        || bytecodeLength == NULL || scenarioIndex >= image->scenarioCount) {
        return false;
    }

    entryAddress = (uint16_t)(SCENARIO_IMAGE_HEADER_SIZE
                   + ((uint16_t)scenarioIndex
                      * SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE));
    scenarioOffset = ScenarioImage_ReadU16(&image->bytes[entryAddress]);
    scenarioLength = ScenarioImage_ReadU16(&image->bytes[entryAddress + 2U]);
    scenarioEnd = (uint32_t)scenarioOffset + scenarioLength;

    if (scenarioLength == 0U || scenarioEnd > image->imageLength) {
        return false;
    }

    *bytecode = &image->bytes[scenarioOffset];
    *bytecodeLength = scenarioLength;
    return true;
}
