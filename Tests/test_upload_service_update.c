/* Host test for the production upload-service maintenance write gate. */
#include <assert.h>
#include <string.h>
#include "board_config.h"
#include "eeprom.h"
#include "scenario_image.h"
#include "scenario_updater.h"
#include "upload_command.h"
#include "upload_protocol.h"
#include "upload_service.h"
#include "upload_usart1.h"

UploadServiceFakeCoreDebug_TypeDef uploadServiceFakeCoreDebug;
UploadServiceFakeDwt_TypeDef uploadServiceFakeDwt;
uint32_t uploadServiceFakeUid[3] = {0x11223344U, 0x55667788U, 0x99AABBCCU};

static uint8_t fakeRx[2048];
static uint8_t fakeTx[4096];
static uint8_t fakeStorage[EEPROM_FT24C04_CAPACITY];
static uint16_t fakeRxHead;
static uint16_t fakeRxTail;
static uint16_t fakeTxLength;
static uint32_t fakeWriteOperations;

bool UploadUsart1_Init(void)
{
    return true;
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
    assert(data != NULL);
    assert((uint32_t)address + length <= sizeof(fakeStorage));
    memcpy(data, &fakeStorage[address], length);
    return STORAGE_STATUS_OK;
}

StorageStatus_TypeDef Eeprom_Write(uint16_t address, const uint8_t *data,
                                   uint16_t length)
{
    assert(data != NULL);
    assert(length <= SCENARIO_UPDATER_CHUNK_SIZE);
    assert((uint32_t)address + length <= sizeof(fakeStorage));
    ++fakeWriteOperations;
    memcpy(&fakeStorage[address], data, length);
    return STORAGE_STATUS_OK;
}

static void makeValidImage(uint8_t *image)
{
    static const uint8_t prefix[] = {
        0x58U, 0x4DU, 0x41U, 0x53U, 0x01U, 0x01U, 0x02U, 0x10U,
        0x2AU, 0x00U, 0x04U, 0xA5U, 0xE0U, 0x83U, 0xADU, 0xADU,
        0x18U, 0x00U, 0x0CU, 0x00U, 0x24U, 0x00U, 0x06U, 0x00U,
        0x07U, 0x00U, 0x02U, 0xFFU, 0x00U, 0x00U, 0x04U, 0x05U,
        0xE8U, 0x03U, 0x08U, 0x00U, 0x02U, 0x00U, 0xFFU, 0x00U,
        0x04U, 0x00U
    };

    memset(image, 0xFF, EEPROM_FT24C04_CAPACITY);
    memcpy(image, prefix, sizeof(prefix));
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
            UploadProtocolParser_Release(&parser);
        }
    }
    return false;
}

static void processUntilResponse(uint8_t sequence, uint8_t *type,
                                 uint8_t *payload, uint16_t *payloadLength)
{
    uint32_t pass;

    for (pass = 0U; pass < 300U; ++pass) {
        UploadService_Process(pass);
        if (findResponse(sequence, type, payload, payloadLength)) {
            return;
        }
    }
    assert(false);
}

int main(void)
{
    uint8_t stagePayload[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t responsePayload[UPLOAD_PROTOCOL_MAX_PAYLOAD];
    uint8_t confirmation[12];
    uint8_t responseType;
    uint16_t responseLength;
    uint32_t backupCrc;
    uint32_t pass;

    memset(&uploadServiceFakeCoreDebug, 0, sizeof(uploadServiceFakeCoreDebug));
    memset(&uploadServiceFakeDwt, 0, sizeof(uploadServiceFakeDwt));
    memset(fakeStorage, 0x5AU, sizeof(fakeStorage));
    memset(stagePayload, 0, sizeof(stagePayload));
    stagePayload[0] = 0x11U;
    makeValidImage(&stagePayload[UPLOAD_COMMAND_NONCE_SIZE]);

    assert(UploadService_Init(true));
    assert(!UploadService_SetMaintenanceReady());
    enqueueFrame(UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, 1U, stagePayload,
                 sizeof(stagePayload));
    processUntilResponse(1U, &responseType, responsePayload, &responseLength);
    assert(responseType == UPLOAD_PROTOCOL_TYPE_BACKUP_READY);
    assert(responseLength == UPLOAD_COMMAND_FRAME_BUFFER_SIZE);
    assert(!UploadService_SetMaintenanceReady());
    assert(fakeWriteOperations == 0U);

    memcpy(confirmation, responsePayload, UPLOAD_COMMAND_NONCE_SIZE);
    backupCrc = ScenarioImage_CalculateCrc32(
        &responsePayload[UPLOAD_COMMAND_NONCE_SIZE],
        EEPROM_FT24C04_CAPACITY);
    confirmation[8] = (uint8_t)backupCrc;
    confirmation[9] = (uint8_t)(backupCrc >> 8U);
    confirmation[10] = (uint8_t)(backupCrc >> 16U);
    confirmation[11] = (uint8_t)(backupCrc >> 24U);
    enqueueFrame(UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 2U, confirmation,
                 sizeof(confirmation));
    processUntilResponse(2U, &responseType, responsePayload, &responseLength);
    assert(responseType == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(UploadService_RequiresMaintenance());

    for (pass = 0U; pass < 20U; ++pass) {
        UploadService_Process(400U + pass);
    }
    assert(fakeWriteOperations == 0U);
    assert(!UploadService_IsTerminal());

    assert(UploadService_SetMaintenanceReady());
    UploadService_Process(500U);
    assert(fakeWriteOperations == 1U);
    assert(!UploadService_RequiresMaintenance());
    assert(!UploadService_SetMaintenanceReady());
    return 0;
}
