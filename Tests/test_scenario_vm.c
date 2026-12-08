/* Host tests for the portable scenario VM. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "scenario_fallback.h"
#include "scenario_vm.h"

typedef struct
{
    ScenarioFrameResult_TypeDef result;
    bool busy;
    uint32_t startCount;
    RgbFramebuffer_TypeDef captured;
} FakeFrameTransport_TypeDef;

static ScenarioFrameResult_TypeDef fakeStart(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    FakeFrameTransport_TypeDef *fake = context;

    fake->startCount++;
    fake->captured = *framebuffer;
    if (fake->result == SCENARIO_FRAME_RESULT_OK) {
        fake->busy = true;
    }
    return fake->result;
}

static bool fakeBusy(void *context)
{
    return ((FakeFrameTransport_TypeDef *)context)->busy;
}

static void initVm(ScenarioVm_TypeDef *vm, RgbFramebuffer_TypeDef *framebuffer,
                   FakeFrameTransport_TypeDef *fake)
{
    ScenarioFrameTransport_TypeDef transport = {
        .context = fake,
        .startFrame = fakeStart,
        .isBusy = fakeBusy
    };

    memset(fake, 0, sizeof(*fake));
    fake->result = SCENARIO_FRAME_RESULT_OK;
    RgbFramebuffer_Init(framebuffer, 4U);
    ScenarioVm_Init(vm, framebuffer, &transport);
    assert(vm->state == SCENARIO_VM_STATE_STOPPED);
}

static void testFramebufferInstructionsAndFiniteLoop(void)
{
    static const uint8_t bytecode[] = {
        SCENARIO_OPCODE_CLEAR,
        SCENARIO_OPCODE_SET_PIXEL, 0U, 10U, 20U, 30U,
        SCENARIO_OPCODE_LOOP, 2U,
        SCENARIO_OPCODE_SHIFT, 1U,
        SCENARIO_OPCODE_END_LOOP,
        SCENARIO_OPCODE_END
    };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeFrameTransport_TypeDef fake;

    initVm(&vm, &framebuffer, &fake);
    assert(ScenarioVm_Start(&vm, bytecode, sizeof(bytecode)));
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_STOPPED);
    assert(framebuffer.pixels[0].red == 0U);
    assert(framebuffer.pixels[1].red == 0U);
    assert(framebuffer.pixels[2].red == 10U);
    assert(framebuffer.pixels[2].green == 20U);
    assert(framebuffer.pixels[2].blue == 30U);
}

static void testFillShiftLowerAndBrightnessShow(void)
{
    static const uint8_t bytecode[] = {
        SCENARIO_OPCODE_FILL, 100U, 50U, 25U,
        SCENARIO_OPCODE_SET_PIXEL, 0U, 200U, 0U, 0U,
        SCENARIO_OPCODE_SHIFT, 0U,
        SCENARIO_OPCODE_BRIGHTNESS, 128U,
        SCENARIO_OPCODE_SHOW,
        SCENARIO_OPCODE_WAIT, 10U, 0U,
        SCENARIO_OPCODE_END
    };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeFrameTransport_TypeDef fake;

    initVm(&vm, &framebuffer, &fake);
    assert(ScenarioVm_Start(&vm, bytecode, sizeof(bytecode)));
    assert(ScenarioVm_Process(&vm, 100U) == SCENARIO_VM_STATE_WAITING_FRAME);
    assert(fake.startCount == 1U);
    assert(fake.captured.pixels[0].red == 50U);
    assert(fake.captured.pixels[0].green == 25U);
    assert(fake.captured.pixels[0].blue == 13U);
    assert(framebuffer.pixels[0].red == 100U);
    assert(vm.brightness == 128U);

    assert(ScenarioVm_Process(&vm, 101U) == SCENARIO_VM_STATE_WAITING_FRAME);
    fake.busy = false;
    assert(ScenarioVm_Process(&vm, 102U) == SCENARIO_VM_STATE_RUNNABLE);
    assert(ScenarioVm_Process(&vm, 102U) == SCENARIO_VM_STATE_WAITING_TIME);
    assert(ScenarioVm_Process(&vm, 111U) == SCENARIO_VM_STATE_WAITING_TIME);
    assert(ScenarioVm_Process(&vm, 112U) == SCENARIO_VM_STATE_STOPPED);
}

static void testShowRetryAndErrors(void)
{
    static const uint8_t bytecode[] = {
        SCENARIO_OPCODE_SHOW, SCENARIO_OPCODE_END
    };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeFrameTransport_TypeDef fake;

    initVm(&vm, &framebuffer, &fake);
    assert(ScenarioVm_Start(&vm, bytecode, sizeof(bytecode)));
    fake.result = SCENARIO_FRAME_RESULT_BUSY;
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_RUNNABLE);
    assert(vm.programCounter == 0U);
    fake.result = SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY;
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_RUNNABLE);
    assert(vm.programCounter == 0U);
    fake.result = SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    assert(ScenarioVm_Process(&vm, 0U)
           == SCENARIO_VM_STATE_OUTPUT_UNAVAILABLE);

    initVm(&vm, &framebuffer, &fake);
    assert(ScenarioVm_Start(&vm, bytecode, sizeof(bytecode)));
    fake.result = SCENARIO_FRAME_RESULT_INVALID_ARGUMENT;
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_ERROR);
    assert(vm.error == SCENARIO_VM_ERROR_TRANSPORT);
}

static void testWaitZeroAndTickWrap(void)
{
    static const uint8_t waitZero[] = {
        SCENARIO_OPCODE_WAIT, 0U, 0U, SCENARIO_OPCODE_END
    };
    static const uint8_t waitTwenty[] = {
        SCENARIO_OPCODE_WAIT, 20U, 0U, SCENARIO_OPCODE_END
    };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeFrameTransport_TypeDef fake;

    initVm(&vm, &framebuffer, &fake);
    assert(ScenarioVm_Start(&vm, waitZero, sizeof(waitZero)));
    assert(ScenarioVm_Process(&vm, 5U) == SCENARIO_VM_STATE_WAITING_TIME);
    assert(ScenarioVm_Process(&vm, 5U) == SCENARIO_VM_STATE_STOPPED);

    assert(ScenarioVm_Start(&vm, waitTwenty, sizeof(waitTwenty)));
    assert(ScenarioVm_Process(&vm, UINT32_MAX - 9U)
           == SCENARIO_VM_STATE_WAITING_TIME);
    assert(ScenarioVm_Process(&vm, 9U) == SCENARIO_VM_STATE_WAITING_TIME);
    assert(ScenarioVm_Process(&vm, 10U) == SCENARIO_VM_STATE_STOPPED);
}

static void testInstructionBudgetAndInfiniteLoop(void)
{
    uint8_t budgetBytecode[18U];
    static const uint8_t infiniteLoop[] = {
        SCENARIO_OPCODE_LOOP, 0U,
        SCENARIO_OPCODE_END_LOOP,
        SCENARIO_OPCODE_END
    };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeFrameTransport_TypeDef fake;

    memset(budgetBytecode, SCENARIO_OPCODE_CLEAR, 17U);
    budgetBytecode[17] = SCENARIO_OPCODE_END;
    initVm(&vm, &framebuffer, &fake);
    assert(ScenarioVm_Start(&vm, budgetBytecode, sizeof(budgetBytecode)));
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_RUNNABLE);
    assert(vm.programCounter == SCENARIO_VM_INSTRUCTION_BUDGET);
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_STOPPED);

    assert(ScenarioVm_Start(&vm, infiniteLoop, sizeof(infiniteLoop)));
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_RUNNABLE);
    assert(vm.error == SCENARIO_VM_ERROR_NONE);
}

static void testValidationCancellationAndFallback(void)
{
    uint8_t mutableBytecode[] = {
        SCENARIO_OPCODE_CLEAR, SCENARIO_OPCODE_END
    };
    static const uint8_t invalid[] = { SCENARIO_OPCODE_CLEAR };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    FakeFrameTransport_TypeDef fake;

    assert(ScenarioImage_ValidateBytecode(
               ScenarioFallback_GetBytecode(), ScenarioFallback_GetLength(), 4U)
           == SCENARIO_IMAGE_STATUS_OK);

    initVm(&vm, &framebuffer, &fake);
    assert(!ScenarioVm_Start(&vm, invalid, sizeof(invalid)));
    assert(vm.state == SCENARIO_VM_STATE_ERROR);
    assert(vm.error == SCENARIO_VM_ERROR_INVALID_BYTECODE);

    assert(ScenarioVm_Start(&vm, mutableBytecode, sizeof(mutableBytecode)));
    mutableBytecode[0] = 0xFFU;
    assert(ScenarioVm_Process(&vm, 0U) == SCENARIO_VM_STATE_ERROR);
    assert(vm.error == SCENARIO_VM_ERROR_INVALID_BYTECODE);

    mutableBytecode[0] = SCENARIO_OPCODE_CLEAR;
    assert(ScenarioVm_Start(&vm, mutableBytecode, sizeof(mutableBytecode)));
    ScenarioVm_Stop(&vm);
    assert(vm.state == SCENARIO_VM_STATE_STOPPED);
}

int main(void)
{
    testFramebufferInstructionsAndFiniteLoop();
    testFillShiftLowerAndBrightnessShow();
    testShowRetryAndErrors();
    testWaitZeroAndTickWrap();
    testInstructionBudgetAndInfiniteLoop();
    testValidationCancellationAndFallback();
    return 0;
}
