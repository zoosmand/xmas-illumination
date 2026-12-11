#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "board_config.h"
#include "eeprom.h"
#include "upload_command.h"
#include "upload_protocol.h"
#include "upload_service.h"
#include "upload_usart1.h"

UploadServiceFakeCoreDebug_TypeDef uploadServiceFakeCoreDebug;
UploadServiceFakeDwt_TypeDef uploadServiceFakeDwt;
uint32_t uploadServiceFakeUid[3] = {0x11223344U, 0x55667788U, 0x99AABBCCU};

static uint8_t fakeRx[4096];
static uint16_t fakeRxHead;
static uint16_t fakeRxTail;
static uint8_t fakeTx[8192];
static uint16_t fakeTxLength;
static uint16_t fakeReadOperations;

bool UploadUsart1_Init(void)
{
    return true;
}

void UploadUsart1_Deinit(void)
{
}

bool UploadUsart1_ReadByte(uint8_t *byte)
{
    if (byte == NULL || fakeRxTail == fakeRxHead) {
        return false;
    }
    *byte = fakeRx[fakeRxTail++];
    return true;
}

uint16_t UploadUsart1_Write(const uint8_t *bytes, uint16_t length)
{
    assert(bytes != NULL || length == 0U);
    assert((uint32_t)fakeTxLength + length <= sizeof(fakeTx));
    memcpy(&fakeTx[fakeTxLength], bytes, length);
    fakeTxLength = (uint16_t)(fakeTxLength + length);
    return length;
}

bool UploadUsart1_IsTxIdle(void)
{
    return true;
}

uint32_t UploadUsart1_TakeErrors(void)
{
    return 0U;
}

void UploadUsart1_IRQHandler(void)
{
}

StorageStatus_TypeDef Eeprom_Read(uint16_t address, uint8_t *data,
                                  uint16_t length)
{
    uint16_t index;

    assert(data != NULL);
    assert((uint32_t)address + length <= EEPROM_FT24C04_CAPACITY);
    ++fakeReadOperations;
    for (index = 0U; index < length; ++index) {
        data[index] = (uint8_t)(address + index);
    }
    return STORAGE_STATUS_OK;
}

StorageStatus_TypeDef Eeprom_Write(uint16_t address, const uint8_t *data,
                                   uint16_t length)
{
    (void)address;
    (void)data;
    (void)length;
    return STORAGE_STATUS_WRITE_PROTECTED;
}

static void enqueueFrame(uint8_t type, uint8_t sequence,
                         const uint8_t *payload, uint16_t payloadLength)
{
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    size_t length = UploadProtocol_Encode(frame, sizeof(frame), type, sequence,
                                          payload, payloadLength);

    assert(length != 0U);
    assert((size_t)fakeRxHead + length <= sizeof(fakeRx));
    memcpy(&fakeRx[fakeRxHead], frame, length);
    fakeRxHead = (uint16_t)(fakeRxHead + length);
}

static bool findResponse(uint8_t sequence, uint8_t *type,
                         uint8_t *payload, uint16_t *payloadLength)
{
    UploadProtocolParser_TypeDef parser;
    uint16_t index;

    UploadProtocolParser_Init(&parser);
    for (index = 0U; index < fakeTxLength; ++index) {
        if (UploadProtocolParser_Consume(&parser, fakeTx[index])
            == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
            if (parser.sequence == sequence) {
                *type = parser.type;
                *payloadLength = parser.payloadLength;
                memcpy(payload, parser.payload, parser.payloadLength);
                return true;
            }
            (void)UploadProtocolParser_Release(&parser);
        }
    }
    return false;
}

static void processMany(uint32_t nowMs, uint16_t count)
{
    uint16_t index;

    for (index = 0U; index < count; ++index) {
        ++uploadServiceFakeDwt.CYCCNT;
        UploadService_Process(nowMs);
    }
}

static void testBufferedFrameSurvivesDelayedMainLoop(void)
{
    uint8_t payload[300];
    uint8_t responsePayload[UPLOAD_PROTOCOL_MAX_PAYLOAD];
    uint16_t responseLength = 0U;
    uint8_t responseType = 0U;

    memset(payload, 0x5AU, sizeof(payload));
    enqueueFrame(0x55U, 10U, payload, sizeof(payload));
    UploadService_Process(1U);
    processMany(26U, 12U);
    assert(findResponse(10U, &responseType, responsePayload, &responseLength));
    assert(responseType == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(responseLength == 2U);
    assert(responsePayload[0] == UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE);
    fakeTxLength = 0U;
}

static void testStageDuringReadGetsInvalidStateThenIdleStageGetsDisabled(void)
{
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t responsePayload[UPLOAD_PROTOCOL_MAX_PAYLOAD];
    uint16_t responseLength = 0U;
    uint8_t responseType = 0U;

    memset(stage, 0xA5, sizeof(stage));
    enqueueFrame(UPLOAD_PROTOCOL_TYPE_READ_IMAGE, 20U, NULL, 0U);
    processMany(30U, 2U);
    enqueueFrame(UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, 21U,
                 stage, sizeof(stage));
    processMany(31U, 16U);
    assert(findResponse(21U, &responseType, responsePayload, &responseLength));
    assert(responseType == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(responsePayload[0] == UPLOAD_COMMAND_ERROR_INVALID_STATE);
    fakeTxLength = 0U;

    processMany(32U, 48U);
    assert(findResponse(20U, &responseType, responsePayload, &responseLength));
    assert(responseType == UPLOAD_PROTOCOL_TYPE_IMAGE);
    assert(responseLength == EEPROM_FT24C04_CAPACITY);
    fakeTxLength = 0U;

    enqueueFrame(UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, 22U,
                 stage, sizeof(stage));
    processMany(33U, 16U);
    assert(findResponse(22U, &responseType, responsePayload, &responseLength));
    assert(responseType == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(responsePayload[0] == UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);
    assert(fakeReadOperations == 32U);
}

int main(void)
{
    assert(UploadService_Init(false));
    testBufferedFrameSurvivesDelayedMainLoop();
    testStageDuringReadGetsInvalidStateThenIdleStageGetsDisabled();
    return 0;
}
