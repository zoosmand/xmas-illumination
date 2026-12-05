/* Host-side FT24C04 portable driver checks. */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "eeprom.h"

#define FAKE_MAX_WRITE_CALLS 8U

typedef struct
{
    uint8_t deviceAddress;
    uint8_t memoryAddress;
    uint16_t length;
    const uint8_t *data;
} FakeWriteCall_TypeDef;

typedef struct
{
    StorageStatus_TypeDef readStatus;
    StorageStatus_TypeDef writeStatus;
    StorageStatus_TypeDef pollStatus;
    uint32_t ackFailuresBeforeSuccess;
    uint32_t readCallCount;
    uint32_t writeCallCount;
    uint32_t pollCallCount;
    uint32_t pollProbeCount;
    uint32_t lastPollMaxAttempts;
    uint8_t readDeviceAddress;
    uint8_t readMemoryAddress;
    uint16_t readLength;
    FakeWriteCall_TypeDef writeCalls[FAKE_MAX_WRITE_CALLS];
} FakeTransport_TypeDef;

static StorageStatus_TypeDef fakeMemoryRead(
    void *context, uint8_t deviceAddress, uint8_t memoryAddress,
    uint8_t *data, uint16_t length)
{
    FakeTransport_TypeDef *fake = context;
    uint16_t index;

    ++fake->readCallCount;
    fake->readDeviceAddress = deviceAddress;
    fake->readMemoryAddress = memoryAddress;
    fake->readLength = length;
    if (fake->readStatus != STORAGE_STATUS_OK) {
        return fake->readStatus;
    }
    for (index = 0U; index < length; ++index) {
        data[index] = (uint8_t)(memoryAddress + index);
    }
    return STORAGE_STATUS_OK;
}

static StorageStatus_TypeDef fakePageWrite(
    void *context, uint8_t deviceAddress, uint8_t memoryAddress,
    const uint8_t *data, uint16_t length)
{
    FakeTransport_TypeDef *fake = context;

    if (fake->writeCallCount < FAKE_MAX_WRITE_CALLS) {
        FakeWriteCall_TypeDef *call = &fake->writeCalls[fake->writeCallCount];
        call->deviceAddress = deviceAddress;
        call->memoryAddress = memoryAddress;
        call->length = length;
        call->data = data;
    }
    ++fake->writeCallCount;
    return fake->writeStatus;
}

static StorageStatus_TypeDef fakePollAddress(
    void *context, uint8_t deviceAddress, uint32_t maxAttempts)
{
    FakeTransport_TypeDef *fake = context;
    uint32_t attempt;

    (void)deviceAddress;
    ++fake->pollCallCount;
    fake->lastPollMaxAttempts = maxAttempts;
    if (fake->pollStatus != STORAGE_STATUS_OK) {
        return fake->pollStatus;
    }
    for (attempt = 0U; attempt < maxAttempts; ++attempt) {
        ++fake->pollProbeCount;
        if (attempt >= fake->ackFailuresBeforeSuccess) {
            return STORAGE_STATUS_OK;
        }
    }
    return STORAGE_STATUS_TIMEOUT;
}

static void initEeprom(FakeTransport_TypeDef *fake, bool writesEnabled,
                       uint32_t pollAttempts)
{
    Eeprom_TransportTypeDef transport;
    Eeprom_ConfigTypeDef config;

    memset(fake, 0, sizeof(*fake));
    fake->readStatus = STORAGE_STATUS_OK;
    fake->writeStatus = STORAGE_STATUS_OK;
    fake->pollStatus = STORAGE_STATUS_OK;
    transport.context = fake;
    transport.memoryRead = fakeMemoryRead;
    transport.pageWrite = fakePageWrite;
    transport.pollAddress = fakePollAddress;
    config.deviceAddress = 0x50U;
    config.writeCyclePollAttempts = pollAttempts;
    config.writesEnabled = writesEnabled;
    Eeprom_Init(NULL, &transport, &config);
}

static void testAddressMapping(void)
{
    FakeTransport_TypeDef fake;
    uint8_t data;

    initEeprom(&fake, false, 4U);
    assert(Eeprom_Read(0x00FFU, &data, 1U) == STORAGE_STATUS_OK);
    assert(fake.readCallCount == 1U);
    assert(fake.readDeviceAddress == 0x50U);
    assert(fake.readMemoryAddress == 0xFFU);

    assert(Eeprom_Read(0x0100U, &data, 1U) == STORAGE_STATUS_OK);
    assert(fake.readCallCount == 2U);
    assert(fake.readDeviceAddress == 0x51U);
    assert(fake.readMemoryAddress == 0x00U);

    assert(Eeprom_Read(0x01FFU, &data, 1U) == STORAGE_STATUS_OK);
    assert(fake.readCallCount == 3U);
    assert(fake.readDeviceAddress == 0x51U);
    assert(fake.readMemoryAddress == 0xFFU);
}

static void testRangeAndArguments(void)
{
    FakeTransport_TypeDef fake;
    Eeprom_TransportTypeDef emptyTransport = {0};
    Eeprom_ConfigTypeDef config = {
        .deviceAddress = 0x50U,
        .writeCyclePollAttempts = 2U,
        .writesEnabled = true
    };
    uint8_t data[2] = {0U};

    assert(Eeprom_IsRangeValid(0U, EEPROM_FT24C04_CAPACITY));
    assert(Eeprom_IsRangeValid(EEPROM_FT24C04_CAPACITY, 0U));
    assert(Eeprom_IsRangeValid(EEPROM_FT24C04_CAPACITY - 1U, 1U));
    assert(!Eeprom_IsRangeValid(EEPROM_FT24C04_CAPACITY, 1U));
    assert(!Eeprom_IsRangeValid(EEPROM_FT24C04_CAPACITY - 1U, 2U));
    assert(!Eeprom_IsRangeValid(UINT16_MAX, UINT16_MAX));

    initEeprom(&fake, true, 2U);
    assert(Eeprom_Read(0U, NULL, 1U) == STORAGE_STATUS_INVALID_ARGUMENT);
    assert(Eeprom_Read(0U, data, 0U) == STORAGE_STATUS_INVALID_ARGUMENT);
    assert(Eeprom_Write(0U, NULL, 1U) == STORAGE_STATUS_INVALID_ARGUMENT);
    assert(Eeprom_Write(0U, data, 0U) == STORAGE_STATUS_INVALID_ARGUMENT);
    assert(Eeprom_Read(511U, data, 2U) == STORAGE_STATUS_OUT_OF_RANGE);
    assert(Eeprom_Write(511U, data, 2U) == STORAGE_STATUS_OUT_OF_RANGE);

    Eeprom_Init(NULL, &emptyTransport, &config);
    assert(Eeprom_Read(0U, data, 1U) == STORAGE_STATUS_IO_ERROR);
    assert(Eeprom_Write(0U, data, 1U) == STORAGE_STATUS_IO_ERROR);
}

static void testPageSplittingAndBlockMapping(void)
{
    FakeTransport_TypeDef fake;
    uint8_t data[20] = {0U};

    initEeprom(&fake, true, 5U);
    assert(Eeprom_Write(0x00FEU, data, sizeof(data)) == STORAGE_STATUS_OK);
    assert(fake.writeCallCount == 3U);
    assert(fake.pollCallCount == 3U);

    assert(fake.writeCalls[0].deviceAddress == 0x50U);
    assert(fake.writeCalls[0].memoryAddress == 0xFEU);
    assert(fake.writeCalls[0].length == 2U);
    assert(fake.writeCalls[0].data == &data[0]);

    assert(fake.writeCalls[1].deviceAddress == 0x51U);
    assert(fake.writeCalls[1].memoryAddress == 0x00U);
    assert(fake.writeCalls[1].length == 16U);
    assert(fake.writeCalls[1].data == &data[2]);

    assert(fake.writeCalls[2].deviceAddress == 0x51U);
    assert(fake.writeCalls[2].memoryAddress == 0x10U);
    assert(fake.writeCalls[2].length == 2U);
    assert(fake.writeCalls[2].data == &data[18]);
}

static void testWriteProtection(void)
{
    FakeTransport_TypeDef fake;
    uint8_t data = 0U;

    initEeprom(&fake, false, 2U);
    assert(Eeprom_Write(0U, &data, 1U) == STORAGE_STATUS_WRITE_PROTECTED);
    assert(fake.writeCallCount == 0U);
    assert(fake.pollCallCount == 0U);
}

static void testAckPolling(void)
{
    FakeTransport_TypeDef fake;
    uint8_t data = 0U;

    initEeprom(&fake, true, 3U);
    fake.ackFailuresBeforeSuccess = 2U;
    assert(Eeprom_Write(0U, &data, 1U) == STORAGE_STATUS_OK);
    assert(fake.pollCallCount == 1U);
    assert(fake.pollProbeCount == 3U);
    assert(fake.lastPollMaxAttempts == 3U);

    initEeprom(&fake, true, 2U);
    fake.ackFailuresBeforeSuccess = 2U;
    assert(Eeprom_Write(0U, &data, 1U) == STORAGE_STATUS_TIMEOUT);
    assert(fake.pollProbeCount == 2U);
}

static void testStatusPropagation(void)
{
    FakeTransport_TypeDef fake;
    uint8_t data = 0U;

    initEeprom(&fake, true, 2U);
    fake.readStatus = STORAGE_STATUS_BUSY;
    assert(Eeprom_Read(0U, &data, 1U) == STORAGE_STATUS_BUSY);

    initEeprom(&fake, true, 2U);
    fake.writeStatus = STORAGE_STATUS_IO_ERROR;
    assert(Eeprom_Write(0U, &data, 1U) == STORAGE_STATUS_IO_ERROR);
    assert(fake.pollCallCount == 0U);

    initEeprom(&fake, true, 2U);
    fake.pollStatus = STORAGE_STATUS_IO_ERROR;
    assert(Eeprom_Write(0U, &data, 1U) == STORAGE_STATUS_IO_ERROR);
}

int main(void)
{
    testAddressMapping();
    testRangeAndArguments();
    testPageSplittingAndBlockMapping();
    testWriteProtection();
    testAckPolling();
    testStatusPropagation();
    return 0;
}
