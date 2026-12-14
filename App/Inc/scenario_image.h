/*
 * Portable scenario image validation.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_IMAGE_H
#define XMAS_SCENARIO_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

#define SCENARIO_IMAGE_CAPACITY                512U
#define SCENARIO_IMAGE_HEADER_SIZE             16U
#define SCENARIO_IMAGE_DIRECTORY_ENTRY_SIZE    4U
#define SCENARIO_IMAGE_MAX_SCENARIOS           16U
#define SCENARIO_IMAGE_MAX_PIXELS              32U
#define SCENARIO_IMAGE_STORAGE_VERSION         1U
#define SCENARIO_IMAGE_INSTRUCTION_VERSION     1U
#define SCENARIO_IMAGE_VALID_MARKER             0xA5U
#define SCENARIO_IMAGE_MAX_LOOP_DEPTH          4U

/**
  * @brief Instruction-set version-1 opcodes shared by validation and execution.
  */
typedef enum
{
    SCENARIO_OPCODE_END = 0x00,
    SCENARIO_OPCODE_CLEAR = 0x01,
    SCENARIO_OPCODE_FILL = 0x02,
    SCENARIO_OPCODE_SET_PIXEL = 0x03,
    SCENARIO_OPCODE_SHOW = 0x04,
    SCENARIO_OPCODE_WAIT = 0x05,
    SCENARIO_OPCODE_SHIFT = 0x06,
    SCENARIO_OPCODE_LOOP = 0x07,
    SCENARIO_OPCODE_END_LOOP = 0x08,
    SCENARIO_OPCODE_BRIGHTNESS = 0x09
} ScenarioOpcode_TypeDef;

/**
  * @brief Result of validating a version-1 scenario image.
  */
typedef enum
{
    SCENARIO_IMAGE_STATUS_OK = 0,
    SCENARIO_IMAGE_STATUS_INVALID_ARGUMENT,
    SCENARIO_IMAGE_STATUS_TRUNCATED_HEADER,
    SCENARIO_IMAGE_STATUS_INVALID_MAGIC,
    SCENARIO_IMAGE_STATUS_UNSUPPORTED_STORAGE_VERSION,
    SCENARIO_IMAGE_STATUS_UNSUPPORTED_INSTRUCTION_VERSION,
    SCENARIO_IMAGE_STATUS_INVALID_SCENARIO_COUNT,
    SCENARIO_IMAGE_STATUS_INVALID_PIXEL_COUNT,
    SCENARIO_IMAGE_STATUS_INVALID_IMAGE_LENGTH,
    SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY_ENTRY_SIZE,
    SCENARIO_IMAGE_STATUS_INVALID_VALID_MARKER,
    SCENARIO_IMAGE_STATUS_CRC_MISMATCH,
    SCENARIO_IMAGE_STATUS_INVALID_DIRECTORY,
    SCENARIO_IMAGE_STATUS_INVALID_OPCODE,
    SCENARIO_IMAGE_STATUS_TRUNCATED_INSTRUCTION,
    SCENARIO_IMAGE_STATUS_INVALID_PIXEL_INDEX,
    SCENARIO_IMAGE_STATUS_INVALID_SHIFT_DIRECTION,
    SCENARIO_IMAGE_STATUS_LOOP_DEPTH_EXCEEDED,
    SCENARIO_IMAGE_STATUS_UNMATCHED_END_LOOP,
    SCENARIO_IMAGE_STATUS_INVALID_END,
    SCENARIO_IMAGE_STATUS_MISSING_END
} ScenarioImageStatus_TypeDef;

/**
  * @brief Validated view of a caller-owned immutable image cache.
  * @param bytes (const uint8_t*) Cache base retained by the caller.
  * @param imageLength (uint16_t) Valid packed image length.
  * @param scenarioCount (uint8_t) Number of directory entries.
  * @param pixelCount (uint8_t) Physical pixel count required by the image.
  */
typedef struct
{
    const uint8_t *bytes;
    uint16_t imageLength;
    uint8_t scenarioCount;
    uint8_t pixelCount;
} ScenarioImage_TypeDef;

/**
  * @brief Calculate CRC-32/ISO-HDLC over one contiguous byte stream.
  * @param data (const uint8_t*) Input bytes; may be NULL only when length is zero.
  * @param length (uint16_t) Number of input bytes.
  * @retval (uint32_t) CRC with initial and final XOR values applied.
  */
uint32_t ScenarioImage_CalculateCrc32(const uint8_t *data, uint16_t length);

/**
  * @brief Extend a finalized CRC-32/ISO-HDLC with one contiguous chunk.
  * @param previous (uint32_t) Previous finalized CRC, or zero to start.
  * @param data (const uint8_t*) Input bytes; may be NULL only for an empty chunk.
  * @param length (uint16_t) Number of bytes to append.
  * @retval (uint32_t) Finalized CRC of the concatenation; zero on invalid input.
  */
uint32_t ScenarioImage_ExtendCrc32(uint32_t previous, const uint8_t *data, uint16_t length);

/**
  * @brief Structurally validate one bounded version-1 scenario.
  * @param bytecode (const uint8_t*) Scenario bytes including the final END.
  * @param length (uint16_t) Exact scenario byte length.
  * @param pixelCount (uint8_t) Configured physical pixel count.
  * @retval (ScenarioImageStatus_TypeDef) Structural validation result.
  */
ScenarioImageStatus_TypeDef ScenarioImage_ValidateBytecode(
    const uint8_t *bytecode, uint16_t length, uint8_t pixelCount);

/**
  * @brief Validate the fixed header and return its declared image length.
  *
  * This operation validates every header field and the minimum length implied
  * by the scenario count, but does not calculate CRC or inspect the directory.
  * The output length is cleared on failure.
  *
  * @param bytes (const uint8_t*) Header bytes.
  * @param availableLength (uint16_t) Accessible bytes, at least 16 when complete.
  * @param requiredPixelCount (uint8_t) Exact configured physical strip count.
  * @param imageLength (uint16_t*) Output declared packed image length.
  * @retval (ScenarioImageStatus_TypeDef) Header validation result.
  */
ScenarioImageStatus_TypeDef ScenarioImage_ValidateHeader(
    const uint8_t *bytes, uint16_t availableLength, uint8_t requiredPixelCount,
    uint16_t *imageLength);

/**
  * @brief Validate a complete version-1 image held in an immutable cache.
  *
  * Output metadata is cleared before validation and remains cleared on failure.
  * The function performs no storage access and retains only the cache pointer.
  *
  * @param image (ScenarioImage_TypeDef*) Output validated image view.
  * @param bytes (const uint8_t*) Caller-owned cache bytes.
  * @param cacheLength (uint16_t) Number of accessible bytes in the cache.
  * @param requiredPixelCount (uint8_t) Exact configured physical strip count.
  * @retval (ScenarioImageStatus_TypeDef) Validation result.
  */
ScenarioImageStatus_TypeDef ScenarioImage_Validate(
    ScenarioImage_TypeDef *image, const uint8_t *bytes, uint16_t cacheLength,
    uint8_t requiredPixelCount);

/**
  * @brief Obtain one scenario range from a previously validated image.
  * @param image (const ScenarioImage_TypeDef*) Validated image view.
  * @param scenarioIndex (uint8_t) Zero-based directory index.
  * @param bytecode (const uint8_t**) Output pointer into the immutable cache.
  * @param bytecodeLength (uint16_t*) Output scenario length including END.
  * @retval (bool) true when the arguments and index are valid.
  */
bool ScenarioImage_GetScenario(const ScenarioImage_TypeDef *image,
                               uint8_t scenarioIndex,
                               const uint8_t **bytecode,
                               uint16_t *bytecodeLength);

#endif
