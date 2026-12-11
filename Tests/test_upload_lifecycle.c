/* Host tests for portable upload/playback lifecycle ownership. */
#include <assert.h>
#include <string.h>
#include "upload_lifecycle.h"

static uint8_t fakeStorageBytes[SCENARIO_IMAGE_CAPACITY];
static StorageStatus_TypeDef fakeReadStatus;
static uint32_t fakeReadOperations;

typedef struct
{
    ScenarioFrameResult_TypeDef result;
    bool busy;
    uint32_t starts;
} FakeTransport_TypeDef;

typedef struct
{
    bool requiresMaintenance;
    bool terminal;
    bool readyResult;
    bool cancelResult;
    uint32_t readyCalls;
    uint32_t cancelCalls;
} FakeService_TypeDef;

static FakeService_TypeDef fakeService;

static StorageStatus_TypeDef fakeRead(uint16_t address, uint8_t *data,
                                      uint16_t length)
{
    if (data == NULL || (uint32_t)address + length > sizeof(fakeStorageBytes)) {
        return STORAGE_STATUS_INVALID_ARGUMENT;
    }
    ++fakeReadOperations;
    if (fakeReadStatus != STORAGE_STATUS_OK) {
        return fakeReadStatus;
    }
    memcpy(data, &fakeStorageBytes[address], length);
    return STORAGE_STATUS_OK;
}

static ScenarioFrameResult_TypeDef fakeStart(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    FakeTransport_TypeDef *transport = context;

    assert(framebuffer != NULL);
    ++transport->starts;
    if (transport->result == SCENARIO_FRAME_RESULT_OK) {
        transport->busy = true;
    }
    return transport->result;
}

static bool fakeBusy(void *context)
{
    return ((FakeTransport_TypeDef *)context)->busy;
}

static bool serviceRequiresMaintenance(void)
{
    return fakeService.requiresMaintenance;
}

static bool serviceSetMaintenanceReady(void)
{
    ++fakeService.readyCalls;
    return fakeService.readyResult;
}

static bool serviceCancelMaintenance(void)
{
    ++fakeService.cancelCalls;
    return fakeService.cancelResult;
}

static bool serviceIsTerminal(void)
{
    return fakeService.terminal;
}

static void makeValidImage(void)
{
    static const uint8_t prefix[] = {
        0x58U, 0x4DU, 0x41U, 0x53U, 0x01U, 0x01U, 0x02U, 0x10U,
        0x2AU, 0x00U, 0x04U, 0xA5U, 0xE0U, 0x83U, 0xADU, 0xADU,
        0x18U, 0x00U, 0x0CU, 0x00U, 0x24U, 0x00U, 0x06U, 0x00U,
        0x07U, 0x00U, 0x02U, 0xFFU, 0x00U, 0x00U, 0x04U, 0x05U,
        0xE8U, 0x03U, 0x08U, 0x00U, 0x02U, 0x00U, 0xFFU, 0x00U,
        0x04U, 0x00U
    };

    memset(fakeStorageBytes, 0xFF, sizeof(fakeStorageBytes));
    memcpy(fakeStorageBytes, prefix, sizeof(prefix));
}

static void initFixture(UploadLifecycle_TypeDef *lifecycle,
                        ScenarioLoader_TypeDef *loader,
                        ScenarioPlayer_TypeDef *player,
                        ScenarioVm_TypeDef *vm,
                        RgbFramebuffer_TypeDef *framebuffer,
                        uint8_t *cache,
                        FakeTransport_TypeDef *transport,
                        bool validImage)
{
    static const uint8_t fallback[] = {
        SCENARIO_OPCODE_WAIT, 0xE8U, 0x03U, SCENARIO_OPCODE_END
    };
    Storage_InterfaceTypeDef storage = {
        fakeRead, NULL, SCENARIO_IMAGE_CAPACITY
    };
    ScenarioFrameTransport_TypeDef frameTransport = {
        transport, fakeStart, fakeBusy
    };
    UploadLifecycleService_TypeDef service = {
        serviceRequiresMaintenance,
        serviceSetMaintenanceReady,
        serviceCancelMaintenance,
        serviceIsTerminal
    };

    if (validImage) {
        makeValidImage();
    } else {
        makeValidImage();
        fakeStorageBytes[11U] = 0U;
    }
    memset(&fakeService, 0, sizeof(fakeService));
    fakeReadStatus = STORAGE_STATUS_OK;
    fakeReadOperations = 0U;
    fakeService.readyResult = true;
    fakeService.cancelResult = true;
    memset(transport, 0, sizeof(*transport));
    transport->result = SCENARIO_FRAME_RESULT_OK;
    ScenarioLoader_Init(loader, &storage, cache, SCENARIO_IMAGE_CAPACITY,
                        16U, 2U);
    RgbFramebuffer_Init(framebuffer, 16U);
    ScenarioVm_Init(vm, framebuffer, &frameTransport);
    ScenarioPlayer_Init(player, vm, &frameTransport, 16U, fallback,
                        sizeof(fallback));
    UploadLifecycle_Init(lifecycle, loader, player, &service, 5000U);
}

static uint32_t runUntilPlayerRunning(UploadLifecycle_TypeDef *lifecycle,
                                      ScenarioPlayer_TypeDef *player,
                                      FakeTransport_TypeDef *transport,
                                      uint32_t nowMs)
{
    uint32_t pass;

    for (pass = 0U; pass < 30U; ++pass) {
        if (transport->busy) {
            transport->busy = false;
        }
        (void)UploadLifecycle_Process(lifecycle, false, nowMs);
        if (UploadLifecycle_IsSourceSelected(lifecycle)
            && player->state == SCENARIO_PLAYER_STATE_RUNNING) {
            return nowMs;
        }
        nowMs += 100U;
    }
    assert(false);
    return nowMs;
}

static void runUntilUpdating(UploadLifecycle_TypeDef *lifecycle,
                             FakeTransport_TypeDef *transport,
                             uint32_t *nowMs)
{
    uint32_t pass;

    fakeService.requiresMaintenance = true;
    for (pass = 0U; pass < 10U; ++pass) {
        if (transport->busy) {
            transport->busy = false;
        }
        (void)UploadLifecycle_Process(lifecycle, true, *nowMs);
        if (lifecycle->state == UPLOAD_LIFECYCLE_STATE_UPDATING) {
            return;
        }
        *nowMs += 100U;
    }
    assert(false);
}

static void testSuccessfulStopAndTerminalInvalidReload(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    uint32_t nowMs;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, true);
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    runUntilUpdating(&lifecycle, &transport, &nowMs);
    assert(fakeService.readyCalls == 1U);
    assert(fakeService.cancelCalls == 0U);
    assert(player.state == SCENARIO_PLAYER_STATE_STOPPED);

    fakeStorageBytes[11U] = 0U;
    fakeService.terminal = true;
    (void)UploadLifecycle_Process(&lifecycle, true, nowMs + 1U);
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_RELOADING
           || lifecycle.state == UPLOAD_LIFECYCLE_STATE_NORMAL);
    fakeService.requiresMaintenance = false;
    fakeService.terminal = false;
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, nowMs + 2U);
    (void)nowMs;
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_NORMAL);
    assert(player.usingFallback);
}

static void testConfirmedUpdateWaitsUntilReloadFinishes(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    uint32_t nowMs;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, true);
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    runUntilUpdating(&lifecycle, &transport, &nowMs);
    assert(fakeService.readyCalls == 1U);

    fakeService.terminal = true;
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 1U);
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_RELOADING);
    fakeService.terminal = false;
    fakeService.requiresMaintenance = true;
    for (uint32_t pass = 0U; pass < 3U; ++pass) {
        (void)UploadLifecycle_Process(&lifecycle, false,
                                      nowMs + 2U + pass);
        assert(fakeService.readyCalls == 1U);
        if (lifecycle.state == UPLOAD_LIFECYCLE_STATE_NORMAL) {
            break;
        }
    }
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_NORMAL);
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 5U);
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER);
    assert(fakeService.readyCalls == 1U);
}

static void testMaintenanceTimeoutIsWrapSafeAndSuppressesPress(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    uint32_t startMs = UINT32_MAX - 1000U;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, false);
    (void)runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    assert(player.usingFallback);
    assert(!player.fallbackPaused);
    transport.busy = true;
    fakeService.requiresMaintenance = true;
    assert(UploadLifecycle_Process(&lifecycle, true, startMs)
           == UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER);
    assert(!player.fallbackPaused);
    assert(UploadLifecycle_Process(&lifecycle, true, startMs + 4999U)
           == UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER);
    assert(fakeService.cancelCalls == 0U);
    assert(!player.fallbackPaused);
    assert(UploadLifecycle_Process(&lifecycle, true, startMs + 5000U)
           == UPLOAD_LIFECYCLE_STATE_RELOADING);
    assert(fakeService.cancelCalls == 1U);
    assert(fakeService.readyCalls == 0U);
}

static void testLoaderIsExcludedThroughoutStoppingPlayer(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    uint32_t nowMs;
    uint32_t stopStartMs;
    uint32_t readsBefore;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, true);
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    fakeReadStatus = STORAGE_STATUS_TIMEOUT;
    ScenarioLoader_Restart(&loader);
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 1U);
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 2U);
    assert(loader.status == SCENARIO_LOADER_STATUS_STORAGE_ERROR);

    stopStartMs = nowMs + 5003U;
    transport.busy = true;
    fakeService.requiresMaintenance = true;
    readsBefore = fakeReadOperations;
    assert(UploadLifecycle_Process(&lifecycle, false, stopStartMs)
           == UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER);
    assert(fakeReadOperations == readsBefore);
    assert(loader.status == SCENARIO_LOADER_STATUS_STORAGE_ERROR);

    for (uint32_t elapsed = 1000U; elapsed < 5000U; elapsed += 1000U) {
        assert(UploadLifecycle_Process(&lifecycle, false,
                                       stopStartMs + elapsed)
               == UPLOAD_LIFECYCLE_STATE_STOPPING_PLAYER);
        assert(fakeReadOperations == readsBefore);
        assert(loader.status == SCENARIO_LOADER_STATUS_STORAGE_ERROR);
    }
    assert(UploadLifecycle_Process(&lifecycle, false, stopStartMs + 5000U)
           == UPLOAD_LIFECYCLE_STATE_RELOADING);
    assert(fakeReadOperations == readsBefore);
    assert(loader.status == SCENARIO_LOADER_STATUS_LOADING_HEADER);
    assert(fakeService.cancelCalls == 1U);
    assert(fakeService.readyCalls == 0U);
}

static void testLoaderIsExcludedThroughoutUpdating(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    uint32_t nowMs;
    uint32_t readsBefore;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, true);
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    fakeReadStatus = STORAGE_STATUS_TIMEOUT;
    ScenarioLoader_Restart(&loader);
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 1U);
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 2U);
    assert(loader.status == SCENARIO_LOADER_STATUS_STORAGE_ERROR);

    nowMs += 3U;
    runUntilUpdating(&lifecycle, &transport, &nowMs);
    readsBefore = fakeReadOperations;
    for (uint32_t pass = 0U; pass < 4U; ++pass) {
        assert(UploadLifecycle_Process(
                   &lifecycle, false,
                   nowMs + 5000U + pass * 5000U)
               == UPLOAD_LIFECYCLE_STATE_UPDATING);
        assert(fakeReadOperations == readsBefore);
        assert(loader.status == SCENARIO_LOADER_STATUS_STORAGE_ERROR);
    }
}

static void testInvalidServiceConfigurationKeepsPlaybackAvailable(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    UploadLifecycleService_TypeDef incompleteService = {
        serviceRequiresMaintenance, NULL,
        serviceCancelMaintenance, serviceIsTerminal
    };
    uint32_t nowMs;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, true);
    UploadLifecycle_Init(&lifecycle, &loader, &player, &incompleteService,
                         5000U);
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_UNINITIALIZED);
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    assert(nowMs != 0U);
    assert(lifecycle.state == UPLOAD_LIFECYCLE_STATE_UNINITIALIZED);
    assert(UploadLifecycle_IsSourceSelected(&lifecycle));
    fakeService.requiresMaintenance = true;
    assert(UploadLifecycle_Process(&lifecycle, false, nowMs + 1U)
           == UPLOAD_LIFECYCLE_STATE_UNINITIALIZED);
    assert(fakeService.readyCalls == 0U);
    assert(fakeService.cancelCalls == 0U);
}

static void testBlackOutputFailureCancelsBeforeReady(void)
{
    UploadLifecycle_TypeDef lifecycle;
    ScenarioLoader_TypeDef loader;
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef transport;
    uint8_t cache[SCENARIO_IMAGE_CAPACITY];
    uint32_t nowMs;

    initFixture(&lifecycle, &loader, &player, &vm, &framebuffer, cache,
                &transport, true);
    nowMs = runUntilPlayerRunning(&lifecycle, &player, &transport, 0U);
    fakeService.requiresMaintenance = true;
    (void)UploadLifecycle_Process(&lifecycle, false, nowMs + 1U);
    transport.result = SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    assert(UploadLifecycle_Process(&lifecycle, false, nowMs + 2U)
           == UPLOAD_LIFECYCLE_STATE_RELOADING);
    assert(fakeService.cancelCalls == 1U);
    assert(fakeService.readyCalls == 0U);
}

int main(void)
{
    testSuccessfulStopAndTerminalInvalidReload();
    testConfirmedUpdateWaitsUntilReloadFinishes();
    testMaintenanceTimeoutIsWrapSafeAndSuppressesPress();
    testLoaderIsExcludedThroughoutStoppingPlayer();
    testLoaderIsExcludedThroughoutUpdating();
    testInvalidServiceConfigurationKeepsPlaybackAvailable();
    testBlackOutputFailureCancelsBeforeReady();
    return 0;
}
