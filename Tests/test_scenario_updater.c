/* Host-side cooperative marker-last scenario updater checks. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "scenario_updater.h"

#define MAX_OPERATIONS 200U

typedef struct
{
    bool write;
    uint16_t address;
    uint16_t length;
    uint8_t firstByte;
} Operation_TypeDef;

typedef struct
{
    uint8_t bytes[SCENARIO_IMAGE_CAPACITY];
    Operation_TypeDef operations[MAX_OPERATIONS];
    uint16_t operationCount;
    uint16_t failAddress;
    uint8_t failuresRemaining;
    StorageStatus_TypeDef failureStatus;
    bool failWritesOnly;
    bool corruptReads;
    uint8_t corruptReadsRemaining;
    uint16_t corruptAddress;
    bool corruptMatchingLength;
    uint16_t corruptReadLength;
    bool corruptTransactionOffset;
    uint8_t corruptOffset;
} FakeStorage_TypeDef;

static FakeStorage_TypeDef *activeFake;

static StorageStatus_TypeDef fakeRead(uint16_t address, uint8_t *data,
                                      uint16_t length)
{
    Operation_TypeDef *operation = &activeFake->operations[activeFake->operationCount++];
    operation->write = false;
    operation->address = address;
    operation->length = length;
    operation->firstByte = activeFake->bytes[address];
    if (!activeFake->failWritesOnly && activeFake->failuresRemaining != 0U
        && address == activeFake->failAddress) {
        --activeFake->failuresRemaining;
        return activeFake->failureStatus;
    }
    memcpy(data, &activeFake->bytes[address], length);
    if ((activeFake->corruptReads
         || activeFake->corruptReadsRemaining != 0U)
        && activeFake->corruptAddress >= address
        && activeFake->corruptAddress < (uint16_t)(address + length)) {
        data[activeFake->corruptAddress - address] ^= 1U;
        if (activeFake->corruptReadsRemaining != 0U) {
            --activeFake->corruptReadsRemaining;
        }
    }
    if (activeFake->corruptMatchingLength
        && length == activeFake->corruptReadLength
        && activeFake->corruptOffset < length) {
        data[activeFake->corruptOffset] ^= 0x80U;
    }
    if (activeFake->corruptTransactionOffset
        && activeFake->corruptOffset < length) {
        data[activeFake->corruptOffset] ^= 0x40U;
    }
    return STORAGE_STATUS_OK;
}

static StorageStatus_TypeDef fakeWrite(uint16_t address, const uint8_t *data,
                                       uint16_t length)
{
    Operation_TypeDef *operation = &activeFake->operations[activeFake->operationCount++];
    operation->write = true;
    operation->address = address;
    operation->length = length;
    operation->firstByte = data[0];
    if (activeFake->failuresRemaining != 0U && address == activeFake->failAddress) {
        --activeFake->failuresRemaining;
        return activeFake->failureStatus;
    }
    memcpy(&activeFake->bytes[address], data, length);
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
    memset(image, 0xFF, SCENARIO_IMAGE_CAPACITY);
    memcpy(image, prefix, sizeof(prefix));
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

static ScenarioUpdaterStatus_TypeDef runToTerminal(
    ScenarioUpdater_TypeDef *updater, FakeStorage_TypeDef *fake)
{
    uint16_t calls;

    for (calls = 0U; calls < 400U; ++calls) {
        uint16_t before = fake->operationCount;
        ScenarioUpdaterStatus_TypeDef status;

        if (updater->status == SCENARIO_UPDATER_STATUS_BACKUP_READY) {
            assert(ScenarioUpdater_Continue(updater));
            status = updater->status;
        } else {
            status = ScenarioUpdater_Process(updater);
        }
        assert((uint16_t)(fake->operationCount - before) <= 1U);
        if (status >= SCENARIO_UPDATER_STATUS_COMPLETE) {
            return status;
        }
    }
    assert(false);
    return SCENARIO_UPDATER_STATUS_UNINITIALIZED;
}

static void testSuccessfulMarkerLastUpdate(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t sourceCopy[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];
    uint8_t original[SCENARIO_IMAGE_CAPACITY];
    uint16_t index;
    uint16_t firstWrite = UINT16_MAX;
    uint16_t lastWrite = 0U;

    memcpy(original, fake.bytes, sizeof(original));
    makeValidImage(source);
    memcpy(sourceCopy, source, sizeof(source));
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 3U);
    assert(runToTerminal(&updater, &fake) == SCENARIO_UPDATER_STATUS_COMPLETE);
    assert(memcmp(backup, original, sizeof(backup)) == 0);
    assert(memcmp(fake.bytes, source, sizeof(source)) == 0);
    assert(memcmp(source, sourceCopy, sizeof(source)) == 0);
    assert(fake.operationCount == 194U);

    for (index = 0U; index < fake.operationCount; ++index) {
        Operation_TypeDef *operation = &fake.operations[index];
        assert(operation->length <= SCENARIO_UPDATER_CHUNK_SIZE);
        if (operation->write) {
            if (firstWrite == UINT16_MAX) {
                firstWrite = index;
            }
            lastWrite = index;
            if (operation->length > 1U) {
                assert((operation->address % 16U) == 0U);
                assert((uint16_t)(operation->address % 16U + operation->length)
                       <= 16U);
            }
        }
    }
    assert(firstWrite == 96U);
    assert(fake.operations[firstWrite].address == SCENARIO_UPDATER_MARKER_ADDRESS);
    assert(fake.operations[firstWrite].length == 1U);
    assert(fake.operations[firstWrite].firstByte == 0U);
    assert(fake.operations[lastWrite].address == SCENARIO_UPDATER_MARKER_ADDRESS);
    assert(fake.operations[lastWrite].length == 1U);
    assert(fake.operations[lastWrite].firstByte == SCENARIO_IMAGE_VALID_MARKER);
}

static void testInvalidImageAndConfigurationDoNotAccessStorage(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    source[0] = 0U;
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    assert(updater.status == SCENARIO_UPDATER_STATUS_INVALID_IMAGE);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_INVALID_IMAGE);
    assert(fake.operationCount == 0U);

    makeValidImage(source);
    storage.write = NULL;
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    assert(updater.status == SCENARIO_UPDATER_STATUS_CONFIG_ERROR);
    assert(fake.operationCount == 0U);
}

static void advanceToState(ScenarioUpdater_TypeDef *updater,
                           ScenarioUpdaterStatus_TypeDef target)
{
    while (updater->status != target) {
        if (updater->status == SCENARIO_UPDATER_STATUS_BACKUP_READY) {
            assert(ScenarioUpdater_Continue(updater));
        } else {
            (void)ScenarioUpdater_Process(updater);
        }
    }
}

static void testBackupCompletesBeforeFirstWrite(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];
    uint16_t calls;

    makeValidImage(source);
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    for (calls = 0U; calls < 96U; ++calls) {
        assert(ScenarioUpdater_Process(&updater)
               != SCENARIO_UPDATER_STATUS_STORAGE_ERROR);
        assert(!fake.operations[calls].write);
    }
    assert(updater.status == SCENARIO_UPDATER_STATUS_BACKUP_READY);
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_BACKUP_READY);
    assert(fake.operationCount == 96U);
    assert(ScenarioUpdater_Continue(&updater));
    assert(!ScenarioUpdater_Continue(&updater));
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_WRITING);
    assert(fake.operations[96].write);
    assert(fake.operations[96].address == SCENARIO_UPDATER_MARKER_ADDRESS);
}

static void testRetriesAreBounded(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    fake.failAddress = 0U;
    fake.failuresRemaining = 2U;
    fake.failWritesOnly = false;
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 3U);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_BACKING_UP);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_BACKING_UP);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_BACKING_UP);
    assert(updater.address == 16U);

    initFake(&fake);
    storage = (Storage_InterfaceTypeDef){fakeRead, fakeWrite,
                                         SCENARIO_IMAGE_CAPACITY};
    fake.failAddress = 0U;
    fake.failuresRemaining = 3U;
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_BACKING_UP);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_STORAGE_ERROR);
    assert(fake.operationCount == 2U);
}

static void testFailureAfterInvalidationLeavesMarkerInvalid(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    advanceToState(&updater, SCENARIO_UPDATER_STATUS_WRITING);
    assert(fake.bytes[SCENARIO_UPDATER_MARKER_ADDRESS] == 0U);
    fake.failAddress = 0U;
    fake.failuresRemaining = 2U;
    fake.failWritesOnly = true;
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_WRITING);
    assert(ScenarioUpdater_Process(&updater) == SCENARIO_UPDATER_STATUS_STORAGE_ERROR);
    assert(fake.bytes[SCENARIO_UPDATER_MARKER_ADDRESS] == 0U);
}

static void testBackupGlitchesRecoverFromEitherPass(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];
    uint8_t original[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    memcpy(original, fake.bytes, sizeof(original));
    fake.corruptAddress = 0U;
    fake.corruptReadsRemaining = 1U;
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    advanceToState(&updater, SCENARIO_UPDATER_STATUS_BACKUP_READY);
    assert(memcmp(backup, original, sizeof(backup)) == 0);
    assert(fake.operationCount == 97U);

    storage = initFake(&fake);
    memcpy(original, fake.bytes, sizeof(original));
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    while (updater.status == SCENARIO_UPDATER_STATUS_BACKING_UP) {
        (void)ScenarioUpdater_Process(&updater);
    }
    fake.corruptAddress = 0U;
    fake.corruptReadsRemaining = 1U;
    advanceToState(&updater, SCENARIO_UPDATER_STATUS_BACKUP_READY);
    assert(memcmp(backup, original, sizeof(backup)) == 0);
    assert(fake.operationCount == 98U);
}

static void testBackupMismatchStopsBeforeWriting(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    while (updater.status == SCENARIO_UPDATER_STATUS_BACKING_UP) {
        (void)ScenarioUpdater_Process(&updater);
    }
    assert(updater.status == SCENARIO_UPDATER_STATUS_VERIFYING_BACKUP);
    fake.corruptReads = true;
    fake.corruptAddress = 0U;
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_VERIFYING_BACKUP);
    fake.corruptReads = false;
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_VERIFYING_BACKUP);
    fake.corruptReads = true;
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_VERIFY_ERROR);
    assert(fake.operationCount == 35U);
    for (uint16_t index = 0U; index < fake.operationCount; ++index) {
        assert(!fake.operations[index].write);
    }
}

static void assertDeterministicReadFaultStopsBeforeWrite(
    FakeStorage_TypeDef *fake, Storage_InterfaceTypeDef *storage,
    bool lengthFault, uint16_t faultLength, uint8_t faultOffset)
{
    ScenarioUpdater_TypeDef updater;
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    fake->corruptMatchingLength = lengthFault;
    fake->corruptReadLength = faultLength;
    fake->corruptTransactionOffset = !lengthFault;
    fake->corruptOffset = faultOffset;
    ScenarioUpdater_Init(&updater, storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    assert(runToTerminal(&updater, fake)
           == SCENARIO_UPDATER_STATUS_VERIFY_ERROR);
    for (uint16_t index = 0U; index < fake->operationCount; ++index) {
        assert(!fake->operations[index].write);
        assert(fake->operations[index].length
               <= SCENARIO_UPDATER_CHUNK_SIZE);
    }
}

static void testDiversifiedReadsRejectDeterministicFaults(void)
{
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);

    assertDeterministicReadFaultStopsBeforeWrite(
        &fake, &storage, true, SCENARIO_UPDATER_CHUNK_SIZE, 0U);

    storage = initFake(&fake);
    assertDeterministicReadFaultStopsBeforeWrite(
        &fake, &storage, true, SCENARIO_UPDATER_NARROW_READ_SIZE, 0U);

    storage = initFake(&fake);
    assertDeterministicReadFaultStopsBeforeWrite(
        &fake, &storage, false, 0U, 8U);
}

static void testIdenticalPagesAreSkipped(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];
    uint16_t writes = 0U;

    makeValidImage(source);
    memcpy(fake.bytes, source, sizeof(source));
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    assert(runToTerminal(&updater, &fake) == SCENARIO_UPDATER_STATUS_COMPLETE);
    for (uint16_t index = 0U; index < fake.operationCount; ++index) {
        if (fake.operations[index].write) {
            ++writes;
        }
    }
    assert(writes == 3U);
    assert(memcmp(fake.bytes, source, sizeof(source)) == 0);
}

static void testNonRetriableErrorsAndPixelConfiguration(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    fake.failAddress = 0U;
    fake.failuresRemaining = 1U;
    fake.failureStatus = STORAGE_STATUS_OUT_OF_RANGE;
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 3U);
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_STORAGE_ERROR);
    assert(fake.operationCount == 1U);

    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 0U, 3U);
    assert(updater.status == SCENARIO_UPDATER_STATUS_CONFIG_ERROR);
}

static void testCommittedReadFailureReinvalidates(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    advanceToState(&updater,
                   SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED);
    assert(fake.bytes[SCENARIO_UPDATER_MARKER_ADDRESS]
           == SCENARIO_IMAGE_VALID_MARKER);
    fake.failAddress = 0U;
    fake.failuresRemaining = 2U;
    fake.failWritesOnly = false;
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED);
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_REINVALIDATING);
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_STORAGE_ERROR);
    assert(fake.bytes[SCENARIO_UPDATER_MARKER_ADDRESS] == 0U);
}

static void testVerificationFailuresDoNotCommit(void)
{
    ScenarioUpdater_TypeDef updater;
    FakeStorage_TypeDef fake;
    Storage_InterfaceTypeDef storage = initFake(&fake);
    uint8_t source[SCENARIO_IMAGE_CAPACITY];
    uint8_t backup[SCENARIO_IMAGE_CAPACITY];

    makeValidImage(source);
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    advanceToState(&updater, SCENARIO_UPDATER_STATUS_VERIFYING_STAGED);
    fake.corruptReads = true;
    fake.corruptAddress = 20U;
    while (updater.status == SCENARIO_UPDATER_STATUS_VERIFYING_STAGED) {
        (void)ScenarioUpdater_Process(&updater);
    }
    assert(updater.status == SCENARIO_UPDATER_STATUS_VERIFY_ERROR);
    assert(fake.bytes[SCENARIO_UPDATER_MARKER_ADDRESS] == 0U);

    initFake(&fake);
    storage = (Storage_InterfaceTypeDef){fakeRead, fakeWrite,
                                         SCENARIO_IMAGE_CAPACITY};
    ScenarioUpdater_Init(&updater, &storage, source, sizeof(source), backup,
                         sizeof(backup), 16U, 2U);
    advanceToState(&updater,
                   SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED);
    fake.corruptReads = true;
    fake.corruptAddress = 20U;
    while (updater.status == SCENARIO_UPDATER_STATUS_VERIFYING_COMMITTED) {
        (void)ScenarioUpdater_Process(&updater);
    }
    assert(updater.status == SCENARIO_UPDATER_STATUS_REINVALIDATING);
    assert(ScenarioUpdater_Process(&updater)
           == SCENARIO_UPDATER_STATUS_VERIFY_ERROR);
    assert(fake.bytes[SCENARIO_UPDATER_MARKER_ADDRESS] == 0U);
}

int main(void)
{
    testSuccessfulMarkerLastUpdate();
    testInvalidImageAndConfigurationDoNotAccessStorage();
    testBackupCompletesBeforeFirstWrite();
    testRetriesAreBounded();
    testFailureAfterInvalidationLeavesMarkerInvalid();
    testBackupGlitchesRecoverFromEitherPass();
    testBackupMismatchStopsBeforeWriting();
    testDiversifiedReadsRejectDeterministicFaults();
    testIdenticalPagesAreSkipped();
    testNonRetriableErrorsAndPixelConfiguration();
    testCommittedReadFailureReinvalidates();
    testVerificationFailuresDoNotCommit();
    return 0;
}
