/* Host tests for cooperative scenario selection. */
#include <assert.h>
#include <string.h>
#include "scenario_player.h"

typedef struct
{
    ScenarioFrameResult_TypeDef result;
    bool busy;
    uint32_t starts;
    RgbFramebuffer_TypeDef captured;
} FakeTransport_TypeDef;

static ScenarioFrameResult_TypeDef fakeStart(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    FakeTransport_TypeDef *fake = context;
    fake->starts++;
    fake->captured = *framebuffer;
    if (fake->result == SCENARIO_FRAME_RESULT_OK) {
        fake->busy = true;
    }
    return fake->result;
}

static bool fakeBusy(void *context)
{
    return ((FakeTransport_TypeDef *)context)->busy;
}

static void initPlayer(ScenarioPlayer_TypeDef *player, ScenarioVm_TypeDef *vm,
                       RgbFramebuffer_TypeDef *framebuffer,
                       FakeTransport_TypeDef *fake)
{
    static const uint8_t fallback[] = {
        SCENARIO_OPCODE_FILL, 1U, 0U, 0U, SCENARIO_OPCODE_END
    };
    ScenarioFrameTransport_TypeDef transport = {
        fake, fakeStart, fakeBusy
    };

    memset(fake, 0, sizeof(*fake));
    fake->result = SCENARIO_FRAME_RESULT_OK;
    RgbFramebuffer_Init(framebuffer, 4U);
    ScenarioVm_Init(vm, framebuffer, &transport);
    ScenarioPlayer_Init(player, vm, &transport, 4U, fallback,
                        sizeof(fallback));
}

static void completeBlackTransition(ScenarioPlayer_TypeDef *player,
                                    FakeTransport_TypeDef *fake)
{
    assert(ScenarioPlayer_Process(player, false, 0U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(ScenarioPlayer_Process(player, false, 0U)
           == SCENARIO_PLAYER_STATE_WAITING_BLACK);
    assert(fake->starts != 0U);
    assert(fake->captured.pixels[0].red == 0U);
    fake->busy = false;
    assert(ScenarioPlayer_Process(player, false, 0U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(player, false, 99U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(player, false, 100U)
           == SCENARIO_PLAYER_STATE_STARTING_SCENARIO);
    assert(ScenarioPlayer_Process(player, false, 100U)
           == SCENARIO_PLAYER_STATE_RUNNING);
}

static void testBootBlankSelectionAndWrap(void)
{
    static const uint8_t bytes[] = {
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        24U, 0U, 4U, 0U, 28U, 0U, 5U, 0U,
        SCENARIO_OPCODE_WAIT, 100U, 0U, SCENARIO_OPCODE_END,
        SCENARIO_OPCODE_FILL, 9U, 0U, 0U, SCENARIO_OPCODE_END
    };
    ScenarioImage_TypeDef image = { bytes, sizeof(bytes), 2U, 4U };
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef fake;

    initPlayer(&player, &vm, &framebuffer, &fake);
    ScenarioPlayer_SetImage(&player, &image);
    completeBlackTransition(&player, &fake);
    assert(player.scenarioIndex == 0U);
    assert(ScenarioPlayer_Process(&player, false, 10U)
           == SCENARIO_PLAYER_STATE_RUNNING);
    assert(vm.state == SCENARIO_VM_STATE_WAITING_TIME);

    assert(ScenarioPlayer_Process(&player, true, 11U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(player.scenarioIndex == 1U);
    assert(vm.state == SCENARIO_VM_STATE_STOPPED);
    assert(ScenarioPlayer_Process(&player, false, 11U)
           == SCENARIO_PLAYER_STATE_WAITING_BLACK);
    fake.busy = false;
    assert(ScenarioPlayer_Process(&player, false, 11U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 111U)
           == SCENARIO_PLAYER_STATE_STARTING_SCENARIO);
    assert(ScenarioPlayer_Process(&player, false, 111U)
           == SCENARIO_PLAYER_STATE_RUNNING);
    assert(ScenarioPlayer_Process(&player, false, 111U)
           == SCENARIO_PLAYER_STATE_STOPPED);
    assert(framebuffer.pixels[0].red == 9U);

    assert(ScenarioPlayer_Process(&player, true, 12U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(player.scenarioIndex == 0U);
}

static void testPressDuringActiveFrameWaitsSafely(void)
{
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef fake;

    initPlayer(&player, &vm, &framebuffer, &fake);
    ScenarioPlayer_UseFallback(&player);
    assert(ScenarioPlayer_Process(&player, false, 0U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 0U)
           == SCENARIO_PLAYER_STATE_WAITING_BLACK);
    assert(fake.busy);
    assert(ScenarioPlayer_Process(&player, true, 0U)
           == SCENARIO_PLAYER_STATE_WAITING_TRANSPORT);
    assert(fake.busy);
    fake.busy = false;
    assert(ScenarioPlayer_Process(&player, false, 0U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
}

static void testFallbackPressTogglesOffAndOn(void)
{
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef fake;

    initPlayer(&player, &vm, &framebuffer, &fake);
    ScenarioPlayer_UseFallback(&player);
    completeBlackTransition(&player, &fake);
    assert(!player.fallbackPaused);

    assert(ScenarioPlayer_Process(&player, true, 200U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(player.fallbackPaused);
    assert(ScenarioPlayer_Process(&player, false, 200U)
           == SCENARIO_PLAYER_STATE_WAITING_BLACK);
    fake.busy = false;
    assert(ScenarioPlayer_Process(&player, false, 200U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 300U)
           == SCENARIO_PLAYER_STATE_STOPPED);

    assert(ScenarioPlayer_Process(&player, true, 301U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(!player.fallbackPaused);
    assert(ScenarioPlayer_Process(&player, false, 301U)
           == SCENARIO_PLAYER_STATE_WAITING_BLACK);
    fake.busy = false;
    assert(ScenarioPlayer_Process(&player, false, 301U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 401U)
           == SCENARIO_PLAYER_STATE_STARTING_SCENARIO);
}

static void testStopAfterCompletedBlackHold(void)
{
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef fake;

    initPlayer(&player, &vm, &framebuffer, &fake);
    ScenarioPlayer_UseFallback(&player);
    completeBlackTransition(&player, &fake);
    ScenarioPlayer_StopAfterBlack(&player);
    assert(vm.state == SCENARIO_VM_STATE_STOPPED);
    assert(ScenarioPlayer_Process(&player, false, 500U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 500U)
           == SCENARIO_PLAYER_STATE_WAITING_BLACK);
    fake.busy = false;
    assert(ScenarioPlayer_Process(&player, false, 500U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 599U)
           == SCENARIO_PLAYER_STATE_HOLDING_BLACK);
    assert(ScenarioPlayer_Process(&player, false, 600U)
           == SCENARIO_PLAYER_STATE_STOPPED);
    assert(player.image == NULL);
    assert(player.usingFallback);
}

static void testTransportErrors(void)
{
    ScenarioPlayer_TypeDef player;
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeTransport_TypeDef fake;

    initPlayer(&player, &vm, &framebuffer, &fake);
    ScenarioPlayer_UseFallback(&player);
    (void)ScenarioPlayer_Process(&player, false, 0U);
    fake.result = SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY;
    assert(ScenarioPlayer_Process(&player, false, 0U)
           == SCENARIO_PLAYER_STATE_STARTING_BLACK);
    fake.result = SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    assert(ScenarioPlayer_Process(&player, false, 0U)
           == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE);

    initPlayer(&player, &vm, &framebuffer, &fake);
    ScenarioPlayer_UseFallback(&player);
    (void)ScenarioPlayer_Process(&player, false, 0U);
    fake.result = SCENARIO_FRAME_RESULT_INVALID_ARGUMENT;
    assert(ScenarioPlayer_Process(&player, false, 0U)
           == SCENARIO_PLAYER_STATE_ERROR);
}

int main(void)
{
    testBootBlankSelectionAndWrap();
    testPressDuringActiveFrameWaitsSafely();
    testFallbackPressTogglesOffAndOn();
    testStopAfterCompletedBlackHold();
    testTransportErrors();
    return 0;
}
