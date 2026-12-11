/* Host-side portable upload command processor checks. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "upload_command.h"

#define MAX_OPERATIONS 300U

typedef struct
{
    bool write;
    uint16_t address;
    uint16_t length;
} Operation_TypeDef;

typedef struct
{
    uint8_t bytes[SCENARIO_IMAGE_CAPACITY];
    Operation_TypeDef operations[MAX_OPERATIONS];
    uint16_t operationCount;
    uint16_t failAddress;
    uint8_t failuresRemaining;
    bool failWritesOnly;
    bool varyAddressZeroReads;
    uint8_t readVariant;
    StorageStatus_TypeDef failureStatus;
} FakeStorage_TypeDef;

static FakeStorage_TypeDef *activeFake;

static StorageStatus_TypeDef fakeRead(uint16_t address, uint8_t *data,
                                      uint16_t length)
{
    Operation_TypeDef *operation
        = &activeFake->operations[activeFake->operationCount++];

    operation->write = false;
    operation->address = address;
    operation->length = length;
    if (!activeFake->failWritesOnly && activeFake->failuresRemaining != 0U
        && address == activeFake->failAddress) {
        --activeFake->failuresRemaining;
        return activeFake->failureStatus;
    }
    memcpy(data, &activeFake->bytes[address], length);
    if (activeFake->varyAddressZeroReads && address == 0U) {
        data[0] ^= ++activeFake->readVariant;
    }
    return STORAGE_STATUS_OK;
}

static StorageStatus_TypeDef fakeWrite(uint16_t address, const uint8_t *data,
                                       uint16_t length)
{
    Operation_TypeDef *operation
        = &activeFake->operations[activeFake->operationCount++];

    operation->write = true;
    operation->address = address;
    operation->length = length;
    if (activeFake->failuresRemaining != 0U
        && address == activeFake->failAddress) {
        --activeFake->failuresRemaining;
        return activeFake->failureStatus;
    }
    memcpy(&activeFake->bytes[address], data, length);
    return STORAGE_STATUS_OK;
}

static Storage_InterfaceTypeDef initFake(FakeStorage_TypeDef *fake)
{
    Storage_InterfaceTypeDef storage = {
        .read = fakeRead,
        .write = fakeWrite,
        .capacity = SCENARIO_IMAGE_CAPACITY
    };
    uint16_t index;

    memset(fake, 0, sizeof(*fake));
    for (index = 0U; index < SCENARIO_IMAGE_CAPACITY; ++index) {
        fake->bytes[index] = (uint8_t)index;
    }
    fake->failureStatus = STORAGE_STATUS_TIMEOUT;
    activeFake = fake;
    return storage;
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

    memset(image, 0xFF, SCENARIO_IMAGE_CAPACITY);
    memcpy(image, prefix, sizeof(prefix));
}

static void initCommand(UploadCommand_TypeDef *command,
                        FakeStorage_TypeDef *fake, uint8_t *sourceFrame,
                        uint8_t *backupFrame)
{
    Storage_InterfaceTypeDef storage = initFake(fake);

    UploadCommand_Init(command, &storage, sourceFrame,
                       UPLOAD_COMMAND_FRAME_BUFFER_SIZE, backupFrame,
                       UPLOAD_COMMAND_FRAME_BUFFER_SIZE, 16U, 2U, 0U, true);
    assert(command->state == UPLOAD_COMMAND_STATE_IDLE);
}

static void makeStagePayload(uint8_t *payload)
{
    uint8_t index;

    for (index = 0U; index < UPLOAD_COMMAND_NONCE_SIZE; ++index) {
        payload[index] = (uint8_t)(0xA0U + index);
    }
    makeValidImage(&payload[UPLOAD_COMMAND_NONCE_SIZE]);
}

static void makeConfirmation(uint8_t *confirmation,
                             const uint8_t *backupFrame)
{
    uint32_t crc;

    memcpy(confirmation, backupFrame, UPLOAD_COMMAND_NONCE_SIZE);
    crc = ScenarioImage_CalculateCrc32(
        &backupFrame[UPLOAD_COMMAND_NONCE_SIZE], SCENARIO_IMAGE_CAPACITY);
    confirmation[8] = (uint8_t)crc;
    confirmation[9] = (uint8_t)(crc >> 8U);
    confirmation[10] = (uint8_t)(crc >> 16U);
    confirmation[11] = (uint8_t)(crc >> 24U);
}

static void assertOperationsBounded(const FakeStorage_TypeDef *fake)
{
    uint16_t index;

    for (index = 0U; index < fake->operationCount; ++index) {
        assert(fake->operations[index].length <= SCENARIO_UPDATER_CHUNK_SIZE);
        if (fake->operations[index].write
            && fake->operations[index].length > 1U) {
            assert((fake->operations[index].address
                    % SCENARIO_UPDATER_CHUNK_SIZE) == 0U);
        }
    }
}

static void testInfoAndStatus(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];

    initCommand(&command, &fake, sourceFrame, backupFrame);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_INFO, 4U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_INFO);
    assert(response.sequence == 4U);
    assert(response.payloadLength == 8U);
    assert(response.payload[0] == UPLOAD_PROTOCOL_VERSION);
    assert(response.payload[2] == 0x08U);
    assert(response.payload[3] == 0x02U);

    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_STATUS, 5U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS);
    assert(response.payloadLength == UPLOAD_COMMAND_STATUS_SIZE);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_IDLE);
    assert(response.payload[1] == 0U);
    assert(response.payload[2] == 0U);
    assert(response.payload[3] == 0U);
    for (uint8_t index = 8U; index < 16U; ++index) {
        assert(response.payload[index] == 0U);
    }
    assert(fake.operationCount == 0U);
}

static void testUpdatesDisabledCapabilityAndStageRejection(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];

    UploadCommand_Init(&command, &storage, sourceFrame, sizeof(sourceFrame),
                       backupFrame, sizeof(backupFrame), 16U, 2U, 0U, false);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_INFO, 6U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_INFO);
    assert(response.payload[1] == 0U);
    makeStagePayload(stage);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                7U, stage, sizeof(stage), &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
    assert(!command.sessionTokenIssued);
    assert(fake.operationCount == 0U);
}

static void testCooperativeImageRead(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t expected[SCENARIO_IMAGE_CAPACITY];
    uint16_t previousOperations = 0U;

    initCommand(&command, &fake, sourceFrame, backupFrame);
    memcpy(expected, fake.bytes, sizeof(expected));
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_READ_IMAGE,
                                 9U, NULL, 0U, &response));
    while (!UploadCommand_Process(&command, &response)) {
        assert(fake.operationCount == (uint16_t)(previousOperations + 1U));
        previousOperations = fake.operationCount;
    }
    assert(response.type == UPLOAD_PROTOCOL_TYPE_IMAGE);
    assert(response.sequence == 9U);
    assert(response.payloadLength == SCENARIO_IMAGE_CAPACITY);
    assert(memcmp(response.payload, expected, sizeof(expected)) == 0);
    assert(fake.operationCount == 32U);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
    assertOperationsBounded(&fake);
}

static void advanceToBackup(UploadCommand_TypeDef *command,
                            UploadCommandResponse_TypeDef *response,
                            FakeStorage_TypeDef *fake)
{
    uint16_t previousOperations = fake->operationCount;

    while (!UploadCommand_Process(command, response)) {
        assert(fake->operationCount <= (uint16_t)(previousOperations + 1U));
        previousOperations = fake->operationCount;
    }
    assert(response->type == UPLOAD_PROTOCOL_TYPE_BACKUP_READY);
    assert(command->state == UPLOAD_COMMAND_STATE_BACKUP_READY);
}

static void testBackupGateRetransmissionAndCompleteUpdate(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t original[SCENARIO_IMAGE_CAPACITY];
    uint8_t confirmation[12];
    uint16_t writesBefore;

    initCommand(&command, &fake, sourceFrame, backupFrame);
    memcpy(original, fake.bytes, sizeof(original));
    makeStagePayload(stage);
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 21U, stage, sizeof(stage), &response));
    memset(stage, 0U, sizeof(stage));
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_STATUS, 20U,
                                NULL, 0U, &response));
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_BACKING_UP);
    assert(memcmp(&response.payload[8], sourceFrame,
                  UPLOAD_COMMAND_NONCE_SIZE) == 0);
    assert(fake.operationCount == 0U);
    advanceToBackup(&command, &response, &fake);
    assert(response.sequence == 21U);
    assert(response.payloadLength == UPLOAD_COMMAND_FRAME_BUFFER_SIZE);
    assert(memcmp(response.payload, sourceFrame,
                  UPLOAD_COMMAND_NONCE_SIZE) == 0);
    assert(memcmp(&response.payload[UPLOAD_COMMAND_NONCE_SIZE], original,
                  sizeof(original)) == 0);
    for (uint16_t index = 0U; index < fake.operationCount; ++index) {
        assert(!fake.operations[index].write);
    }

    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_BACKUP, 22U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_BACKUP_READY);
    assert(response.sequence == 22U);
    assert(memcmp(response.payload, backupFrame, sizeof(backupFrame)) == 0);

    makeConfirmation(confirmation, backupFrame);
    confirmation[0] ^= 1U;
    writesBefore = fake.operationCount;
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 23U,
                                confirmation, sizeof(confirmation), &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_SESSION_MISMATCH);
    assert(fake.operationCount == writesBefore);

    makeConfirmation(confirmation, backupFrame);
    confirmation[8] ^= 1U;
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 24U,
                                confirmation, sizeof(confirmation), &response));
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_BACKUP_CRC_MISMATCH);
    assert(fake.operationCount == writesBefore);

    makeConfirmation(confirmation, backupFrame);
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 25U,
                                confirmation, sizeof(confirmation), &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(command.state == UPLOAD_COMMAND_STATE_UPDATING);
    assert(fake.operationCount == writesBefore);

    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 26U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_INVALID_STATE);

    while (!UploadCommand_Process(&command, &response)) {
    }
    assert(response.type == UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS);
    assert(response.sequence == 21U);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_COMPLETE);
    assert(command.state == UPLOAD_COMMAND_STATE_COMPLETE);
    assert(memcmp(fake.bytes, &sourceFrame[UPLOAD_COMMAND_NONCE_SIZE],
                  SCENARIO_IMAGE_CAPACITY) == 0);
    assertOperationsBounded(&fake);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 27U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
    assert(!UploadCommand_SetSessionSeed(&command, 0x2222000000000000ULL));
}

static void testAbortBeforeWrites(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t original[SCENARIO_IMAGE_CAPACITY];
    uint8_t firstToken[UPLOAD_COMMAND_NONCE_SIZE];

    initCommand(&command, &fake, sourceFrame, backupFrame);
    memcpy(original, fake.bytes, sizeof(original));
    makeStagePayload(stage);
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 30U, stage, sizeof(stage), &response));
    memcpy(firstToken, sourceFrame, sizeof(firstToken));
    for (uint8_t index = 0U; index < 5U; ++index) {
        assert(!UploadCommand_Process(&command, &response));
    }
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 31U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
    assert(memcmp(fake.bytes, original, sizeof(original)) == 0);
    for (uint16_t index = 0U; index < fake.operationCount; ++index) {
        assert(!fake.operations[index].write);
    }
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 32U, stage, sizeof(stage), &response));
    assert(memcmp(firstToken, sourceFrame, sizeof(firstToken)) != 0);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 33U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
}

static void testDeviceIssuedTokenPreventsReplay(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stageA[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stageB[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t staleConfirmation[12];
    uint8_t tokenA[UPLOAD_COMMAND_NONCE_SIZE];
    uint16_t operationsBefore;

    initCommand(&command, &fake, sourceFrame, backupFrame);
    makeStagePayload(stageA);
    memcpy(stageB, stageA, sizeof(stageB));
    stageB[0] ^= 0x55U;

    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 34U, stageA, sizeof(stageA), &response));
    advanceToBackup(&command, &response, &fake);
    memcpy(tokenA, backupFrame, sizeof(tokenA));
    makeConfirmation(staleConfirmation, backupFrame);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 35U,
                                NULL, 0U, &response));

    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 36U, stageB, sizeof(stageB), &response));
    advanceToBackup(&command, &response, &fake);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 37U,
                                NULL, 0U, &response));

    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 38U, stageA, sizeof(stageA), &response));
    advanceToBackup(&command, &response, &fake);
    assert(memcmp(tokenA, backupFrame, sizeof(tokenA)) != 0);
    operationsBefore = fake.operationCount;
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 39U,
                                staleConfirmation, sizeof(staleConfirmation),
                                &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_SESSION_MISMATCH);
    assert(fake.operationCount == operationsBefore);
}

static void testCancelConfirmedUpdateBeforeFirstOperation(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t confirmation[12];
    uint16_t operationsBefore;

    initCommand(&command, &fake, sourceFrame, backupFrame);
    assert(!UploadCommand_CancelUpdate(&command, STORAGE_STATUS_IO_ERROR));
    makeStagePayload(stage);
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 70U, stage, sizeof(stage), &response));
    assert(!UploadCommand_CancelUpdate(&command, STORAGE_STATUS_IO_ERROR));
    advanceToBackup(&command, &response, &fake);
    assert(command.state == UPLOAD_COMMAND_STATE_BACKUP_READY);
    assert(!UploadCommand_CancelUpdate(&command, STORAGE_STATUS_IO_ERROR));

    makeConfirmation(confirmation, backupFrame);
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 71U,
                                confirmation, sizeof(confirmation), &response));
    operationsBefore = fake.operationCount;
    assert(UploadCommand_CancelUpdate(&command, STORAGE_STATUS_IO_ERROR));
    assert(command.state == UPLOAD_COMMAND_STATE_ERROR);
    assert(command.storageStatus == STORAGE_STATUS_IO_ERROR);
    assert(command.updater.storageStatus == STORAGE_STATUS_IO_ERROR);
    assert(!command.updaterActive);
    assert(fake.operationCount == operationsBefore);
    assert(!UploadCommand_CancelUpdate(&command, STORAGE_STATUS_TIMEOUT));
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 72U,
                                NULL, 0U, &response));
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);

    makeStagePayload(stage);
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 73U, stage, sizeof(stage), &response));
    advanceToBackup(&command, &response, &fake);
    makeConfirmation(confirmation, backupFrame);
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 74U,
                                confirmation, sizeof(confirmation), &response));
    operationsBefore = fake.operationCount;
    assert(!UploadCommand_Process(&command, &response));
    assert(fake.operationCount == (uint16_t)(operationsBefore + 1U));
    assert(!UploadCommand_CancelUpdate(&command, STORAGE_STATUS_IO_ERROR));
}

static void testInvalidImageAndStorageFailure(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE] = {0U};

    initCommand(&command, &fake, sourceFrame, backupFrame);
    stage[0] = 1U;
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                40U, stage, sizeof(stage), &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_INVALID_IMAGE);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
    assert(fake.operationCount == 0U);

    memset(stage, 0, sizeof(stage));
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                40U, stage, sizeof(stage), &response));
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_INVALID_NONCE);

    initCommand(&command, &fake, sourceFrame, backupFrame);
    fake.failAddress = 0U;
    fake.failuresRemaining = 2U;
    fake.failureStatus = STORAGE_STATUS_TIMEOUT;
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_READ_IMAGE,
                                 41U, NULL, 0U, &response));
    assert(!UploadCommand_Process(&command, &response));
    assert(UploadCommand_Process(&command, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_STORAGE);
    assert(command.state == UPLOAD_COMMAND_STATE_ERROR);
    assert(fake.operationCount == 2U);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 42U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
}

static void testBackupErrorMappingAndTerminalReset(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t confirmation[12];

    initCommand(&command, &fake, sourceFrame, backupFrame);
    makeStagePayload(stage);
    fake.varyAddressZeroReads = true;
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 50U, stage, sizeof(stage), &response));
    while (!UploadCommand_Process(&command, &response)) {
    }
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_STORAGE);
    assert(command.state == UPLOAD_COMMAND_STATE_ERROR);
    for (uint16_t index = 0U; index < fake.operationCount; ++index) {
        assert(!fake.operations[index].write);
    }
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 51U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);

    initCommand(&command, &fake, sourceFrame, backupFrame);
    makeStagePayload(stage);
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 52U, stage, sizeof(stage), &response));
    command.updater.status = SCENARIO_UPDATER_STATUS_CONFIG_ERROR;
    assert(UploadCommand_Process(&command, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ERROR);
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_CONFIGURATION);

    initCommand(&command, &fake, sourceFrame, backupFrame);
    makeStagePayload(stage);
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 53U, stage, sizeof(stage), &response));
    advanceToBackup(&command, &response, &fake);
    makeConfirmation(confirmation, backupFrame);
    assert(UploadCommand_Handle(&command,
                                UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 54U,
                                confirmation, sizeof(confirmation), &response));
    fake.failWritesOnly = true;
    fake.failAddress = 0U;
    fake.failuresRemaining = 2U;
    assert(!UploadCommand_Process(&command, &response));
    assert(!UploadCommand_Process(&command, &response));
    assert(UploadCommand_Process(&command, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS);
    assert(response.payload[0] == UPLOAD_COMMAND_STATE_ERROR);
    assert(command.state == UPLOAD_COMMAND_STATE_ERROR);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_ABORT, 55U,
                                NULL, 0U, &response));
    assert(response.type == UPLOAD_PROTOCOL_TYPE_ACK);
    assert(command.state == UPLOAD_COMMAND_STATE_IDLE);
}

static void testSessionSeedChangesFirstDeviceToken(void)
{
    UploadCommand_TypeDef first;
    UploadCommand_TypeDef second;
    UploadCommand_TypeDef wrapped;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t firstSource[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t firstBackup[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t secondSource[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t secondBackup[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t wrappedSource[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t wrappedBackup[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t stage[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];

    makeStagePayload(stage);
    UploadCommand_Init(&first, &storage, firstSource, sizeof(firstSource),
                       firstBackup, sizeof(firstBackup), 16U, 2U, 0U, true);
    assert(!UploadCommand_SetSessionSeed(&first, 0U));
    assert(UploadCommand_SetSessionSeed(&first, 0x0102030405060708ULL));
    assert(!UploadCommand_Handle(&first, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 60U, stage, sizeof(stage), &response));
    assert(memcmp(firstSource, "\x09\x07\x06\x05\x04\x03\x02\x01",
                  UPLOAD_COMMAND_NONCE_SIZE) == 0);
    assert(!UploadCommand_SetSessionSeed(&first, 0x2222000000000000ULL));
    assert(UploadCommand_Handle(&first, UPLOAD_PROTOCOL_TYPE_ABORT, 63U,
                                NULL, 0U, &response));
    assert(first.state == UPLOAD_COMMAND_STATE_IDLE);
    assert(!UploadCommand_SetSessionSeed(&first, 0x3333000000000000ULL));

    UploadCommand_Init(&second, &storage, secondSource, sizeof(secondSource),
                       secondBackup, sizeof(secondBackup), 16U, 2U,
                       0x1112131415161718ULL, true);
    assert(!UploadCommand_Handle(&second, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 61U, stage, sizeof(stage), &response));
    assert(memcmp(firstSource, secondSource,
                  UPLOAD_COMMAND_NONCE_SIZE) != 0);

    UploadCommand_Init(&wrapped, &storage, wrappedSource,
                       sizeof(wrappedSource), wrappedBackup,
                       sizeof(wrappedBackup), 16U, 2U, UINT64_MAX, true);
    assert(!UploadCommand_Handle(&wrapped, UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE,
                                 62U, stage, sizeof(stage), &response));
    assert(wrappedSource[0] == 1U);
    for (uint8_t index = 1U; index < UPLOAD_COMMAND_NONCE_SIZE; ++index) {
        assert(wrappedSource[index] == 0U);
    }
}

static void testInvalidRequestsAndConfiguration(void)
{
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    FakeStorage_TypeDef fake;
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t overlapping[UPLOAD_COMMAND_FRAME_BUFFER_SIZE * 2U];
    Storage_InterfaceTypeDef storage = initFake(&fake);

    UploadCommand_Init(&command, &storage, sourceFrame, sizeof(sourceFrame),
                       sourceFrame, sizeof(sourceFrame), 16U, 2U, 0U, true);
    assert(command.state == UPLOAD_COMMAND_STATE_ERROR);
    assert(!UploadCommand_SetSessionSeed(&command, 0x1234000000000000ULL));
    assert(!UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_INFO, 1U,
                                 NULL, 0U, &response));

    UploadCommand_Init(&command, &storage, overlapping,
                       UPLOAD_COMMAND_FRAME_BUFFER_SIZE, &overlapping[100],
                       UPLOAD_COMMAND_FRAME_BUFFER_SIZE, 16U, 2U, 0U, true);
    assert(command.state == UPLOAD_COMMAND_STATE_ERROR);

    initCommand(&command, &fake, sourceFrame, backupFrame);
    assert(UploadCommand_Handle(&command, 0x55U, 2U, NULL, 0U, &response));
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_INFO, 3U,
                                sourceFrame, 1U, &response));
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
    assert(UploadCommand_Handle(&command, UPLOAD_PROTOCOL_TYPE_GET_BACKUP, 4U,
                                NULL, 0U, &response));
    assert(response.payload[0] == UPLOAD_COMMAND_ERROR_INVALID_STATE);
}

int main(void)
{
    testInfoAndStatus();
    testUpdatesDisabledCapabilityAndStageRejection();
    testCooperativeImageRead();
    testBackupGateRetransmissionAndCompleteUpdate();
    testAbortBeforeWrites();
    testDeviceIssuedTokenPreventsReplay();
    testCancelConfirmedUpdateBeforeFirstOperation();
    testInvalidImageAndStorageFailure();
    testBackupErrorMappingAndTerminalReset();
    testSessionSeedChangesFirstDeviceToken();
    testInvalidRequestsAndConfiguration();
    return 0;
}
