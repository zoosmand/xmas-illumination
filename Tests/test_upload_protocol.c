/* Host-side upload protocol framing checks. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "upload_protocol.h"

static UploadProtocolParseResult_TypeDef feed(
    UploadProtocolParser_TypeDef *parser, const uint8_t *bytes, size_t length)
{
    UploadProtocolParseResult_TypeDef result = UPLOAD_PROTOCOL_PARSE_NONE;
    size_t index;

    for (index = 0U; index < length; ++index) {
        result = UploadProtocolParser_Consume(parser, bytes[index]);
    }
    return result;
}

static void testKnownEncodingAndFragmentedParsing(void)
{
    static const uint8_t expected[] = {
        0x58U, 0x4DU, 0x55U, 0x50U, 0x01U, 0x03U, 0x7AU, 0x03U,
        0x00U, 0x61U, 0x62U, 0x63U, 0xCDU, 0x09U, 0x1CU, 0xBFU
    };
    UploadProtocolParser_TypeDef parser;
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    const uint8_t payload[] = {'a', 'b', 'c'};
    size_t length = UploadProtocol_Encode(
        frame, sizeof(frame), UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, 0x7AU,
        payload, sizeof(payload));
    size_t index;

    assert(length == sizeof(expected));
    assert(memcmp(frame, expected, sizeof(expected)) == 0);
    UploadProtocolParser_Init(&parser);
    for (index = 0U; index + 1U < length; ++index) {
        assert(UploadProtocolParser_Consume(&parser, frame[index])
               == UPLOAD_PROTOCOL_PARSE_NONE);
    }
    assert(UploadProtocolParser_Consume(&parser, frame[length - 1U])
           == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
    assert(parser.type == UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE);
    assert(parser.sequence == 0x7AU);
    assert(parser.payloadLength == sizeof(payload));
    assert(memcmp(parser.payload, payload, sizeof(payload)) == 0);
    assert(UploadProtocolParser_Consume(&parser, 0x58U)
           == UPLOAD_PROTOCOL_PARSE_FRAME_PENDING);
    assert(parser.payloadLength == sizeof(payload));
    assert(memcmp(parser.payload, payload, sizeof(payload)) == 0);
    assert(UploadProtocolParser_Release(&parser));
    assert(!UploadProtocolParser_Release(&parser));
}

static void testMaximumPayload(void)
{
    UploadProtocolParser_TypeDef parser;
    uint8_t payload[UPLOAD_PROTOCOL_MAX_PAYLOAD];
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    size_t index;
    size_t length;

    for (index = 0U; index < sizeof(payload); ++index) {
        payload[index] = (uint8_t)index;
    }
    length = UploadProtocol_Encode(
        frame, sizeof(frame), UPLOAD_PROTOCOL_TYPE_IMAGE, 255U,
        payload, sizeof(payload));
    assert(length == UPLOAD_PROTOCOL_MAX_FRAME_SIZE);
    UploadProtocolParser_Init(&parser);
    assert(feed(&parser, frame, length) == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
    assert(parser.payloadLength == UPLOAD_PROTOCOL_MAX_PAYLOAD);
    assert(parser.sequence == 255U);
    assert(memcmp(parser.payload, payload, sizeof(payload)) == 0);
}

static void testZeroPayloadAndBackToBackFrames(void)
{
    UploadProtocolParser_TypeDef parser;
    uint8_t first[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t second[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    size_t firstLength = UploadProtocol_Encode(
        first, sizeof(first), UPLOAD_PROTOCOL_TYPE_GET_INFO, 1U, NULL, 0U);
    size_t secondLength = UploadProtocol_Encode(
        second, sizeof(second), UPLOAD_PROTOCOL_TYPE_GET_STATUS, 2U, NULL, 0U);

    UploadProtocolParser_Init(&parser);
    assert(feed(&parser, first, firstLength) == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
    assert(parser.type == UPLOAD_PROTOCOL_TYPE_GET_INFO);
    assert(parser.sequence == 1U);
    assert(parser.payloadLength == 0U);
    assert(UploadProtocolParser_Release(&parser));
    assert(feed(&parser, second, secondLength)
           == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
    assert(parser.type == UPLOAD_PROTOCOL_TYPE_GET_STATUS);
    assert(parser.sequence == 2U);
}

static void testNoiseAndMagicOverlap(void)
{
    UploadProtocolParser_TypeDef parser;
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    static const uint8_t noise[] = {0x00U, 0x58U, 0x58U, 0x4DU, 0x01U,
                                    0x58U, 0x4DU, 0x55U};
    size_t length = UploadProtocol_Encode(
        frame, sizeof(frame), UPLOAD_PROTOCOL_TYPE_ABORT, 9U, NULL, 0U);

    UploadProtocolParser_Init(&parser);
    assert(feed(&parser, noise, sizeof(noise)) == UPLOAD_PROTOCOL_PARSE_NONE);
    /* The noise ends with XMU; complete its magic and append the frame body. */
    assert(UploadProtocolParser_Consume(&parser, 0x50U)
           == UPLOAD_PROTOCOL_PARSE_NONE);
    assert(feed(&parser, &frame[4], length - 4U)
           == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
    assert(parser.type == UPLOAD_PROTOCOL_TYPE_ABORT);
}

static void testCrcErrorThenRecovery(void)
{
    UploadProtocolParser_TypeDef parser;
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    size_t length = UploadProtocol_Encode(
        frame, sizeof(frame), UPLOAD_PROTOCOL_TYPE_GET_INFO, 3U, NULL, 0U);

    frame[length - 1U] ^= 1U;
    UploadProtocolParser_Init(&parser);
    assert(feed(&parser, frame, length) == UPLOAD_PROTOCOL_PARSE_CRC_ERROR);
    frame[length - 1U] ^= 1U;
    assert(feed(&parser, frame, length) == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
    assert(parser.sequence == 3U);
}

static void testVersionAndLengthErrorsThenRecovery(void)
{
    UploadProtocolParser_TypeDef parser;
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    static const uint8_t badVersion[] = {
        0x58U, 0x4DU, 0x55U, 0x50U, 0x02U
    };
    static const uint8_t oversized[] = {
        0x58U, 0x4DU, 0x55U, 0x50U, 0x01U, 0x03U, 0x00U, 0x09U, 0x02U
    };
    size_t length = UploadProtocol_Encode(
        frame, sizeof(frame), UPLOAD_PROTOCOL_TYPE_GET_INFO, 4U, NULL, 0U);

    UploadProtocolParser_Init(&parser);
    assert(feed(&parser, badVersion, sizeof(badVersion))
           == UPLOAD_PROTOCOL_PARSE_VERSION_ERROR);
    assert(feed(&parser, oversized, sizeof(oversized))
           == UPLOAD_PROTOCOL_PARSE_LENGTH_ERROR);
    assert(feed(&parser, frame, length) == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
}

static uint32_t nextRandom(uint32_t *state)
{
    *state = (*state * 1664525UL) + 1013904223UL;
    return *state;
}

static void testRandomizedRoundTrips(void)
{
    UploadProtocolParser_TypeDef parser;
    uint8_t payload[UPLOAD_PROTOCOL_MAX_PAYLOAD];
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    uint32_t randomState = 0x584D5550UL;
    uint16_t trial;

    UploadProtocolParser_Init(&parser);
    for (trial = 0U; trial < 2000U; ++trial) {
        uint16_t length = (uint16_t)(nextRandom(&randomState)
                                     % (UPLOAD_PROTOCOL_MAX_PAYLOAD + 1U));
        uint8_t type = (uint8_t)nextRandom(&randomState);
        uint8_t sequence = (uint8_t)nextRandom(&randomState);
        uint16_t index;
        size_t frameLength;

        for (index = 0U; index < length; ++index) {
            payload[index] = (uint8_t)nextRandom(&randomState);
        }
        frameLength = UploadProtocol_Encode(frame, sizeof(frame), type,
                                             sequence, payload, length);
        assert(frameLength == UPLOAD_PROTOCOL_HEADER_SIZE + length
                              + UPLOAD_PROTOCOL_CRC_SIZE);
        assert(UploadProtocolParser_Consume(&parser, 0xA5U)
               == UPLOAD_PROTOCOL_PARSE_NONE);
        assert(feed(&parser, frame, frameLength)
               == UPLOAD_PROTOCOL_PARSE_FRAME_READY);
        assert(parser.type == type);
        assert(parser.sequence == sequence);
        assert(parser.payloadLength == length);
        assert(memcmp(parser.payload, payload, length) == 0);
        assert(UploadProtocolParser_Release(&parser));
    }
}

static void testEncoderArgumentChecks(void)
{
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t payload[UPLOAD_PROTOCOL_MAX_PAYLOAD + 1U] = {0U};

    assert(UploadProtocol_Encode(NULL, sizeof(frame), 1U, 0U, NULL, 0U) == 0U);
    assert(UploadProtocol_Encode(frame, 1U, 1U, 0U, NULL, 0U) == 0U);
    assert(UploadProtocol_Encode(frame, sizeof(frame), 1U, 0U, NULL, 1U) == 0U);
    assert(UploadProtocol_Encode(frame, sizeof(frame), 1U, 0U, payload,
                                 sizeof(payload)) == 0U);
    assert(UploadProtocolParser_Consume(NULL, 0U)
           == UPLOAD_PROTOCOL_PARSE_INVALID_ARGUMENT);
    assert(!UploadProtocolParser_Release(NULL));
}

int main(void)
{
    testKnownEncodingAndFragmentedParsing();
    testMaximumPayload();
    testZeroPayloadAndBackToBackFrames();
    testNoiseAndMagicOverlap();
    testCrcErrorThenRecovery();
    testVersionAndLengthErrorsThenRecovery();
    testRandomizedRoundTrips();
    testEncoderArgumentChecks();
    return 0;
}
