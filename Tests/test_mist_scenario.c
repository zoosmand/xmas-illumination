/* Real-VM host test for the slow floating mist scenario. */
#include <assert.h>
#include <string.h>
#include "scenario_vm.h"
#include "mist_bytecode.h"

#define MIST_TEST_FRAME_COUNT 64U
#define MIST_CYCLE_FRAME_COUNT 32U

typedef struct
{
    ScenarioVm_TypeDef *vm;
    bool busy;
    uint32_t count;
    uint32_t times[MIST_TEST_FRAME_COUNT];
    uint8_t brightness[MIST_TEST_FRAME_COUNT];
    RgbFramebuffer_TypeDef logical[MIST_TEST_FRAME_COUNT];
    RgbFramebuffer_TypeDef transmitted[MIST_TEST_FRAME_COUNT];
} MistTransport_TypeDef;

static const uint8_t expectedBrightness[MIST_CYCLE_FRAME_COUNT] = {
    12U, 14U, 16U, 18U, 20U, 22U, 24U, 28U,
    32U, 36U, 40U, 44U, 48U, 52U, 56U, 60U,
    64U, 60U, 56U, 52U, 48U, 44U, 40U, 36U,
    32U, 28U, 24U, 22U, 20U, 18U, 16U, 14U
};

static const RgbColor_TypeDef expectedInjection[MIST_CYCLE_FRAME_COUNT] = {
    {0U, 0U, 0U}, {6U, 9U, 14U}, {14U, 20U, 30U},
    {28U, 38U, 52U}, {50U, 64U, 82U}, {76U, 92U, 116U},
    {110U, 128U, 152U}, {76U, 92U, 116U}, {50U, 64U, 82U},
    {28U, 38U, 52U}, {14U, 20U, 30U}, {6U, 9U, 14U},
    {0U, 0U, 0U}, {4U, 7U, 12U}, {12U, 18U, 28U},
    {26U, 36U, 50U}, {48U, 62U, 80U}, {72U, 90U, 112U},
    {96U, 116U, 140U}, {72U, 90U, 112U}, {48U, 62U, 80U},
    {26U, 36U, 50U}, {12U, 18U, 28U}, {4U, 7U, 12U},
    {0U, 0U, 0U}, {2U, 4U, 8U}, {8U, 12U, 20U},
    {20U, 28U, 42U}, {38U, 50U, 68U}, {60U, 74U, 94U},
    {38U, 50U, 68U}, {14U, 20U, 30U}
};

static ScenarioFrameResult_TypeDef mistStartFrame(
    void *context, const RgbFramebuffer_TypeDef *framebuffer)
{
    MistTransport_TypeDef *transport = context;
    uint32_t index = transport->count;

    assert(index < MIST_TEST_FRAME_COUNT);
    assert(transport->vm != NULL);
    transport->logical[index] = *transport->vm->framebuffer;
    transport->transmitted[index] = *framebuffer;
    transport->brightness[index] = transport->vm->brightness;
    ++transport->count;
    transport->busy = true;
    return SCENARIO_FRAME_RESULT_OK;
}

static bool mistIsBusy(void *context)
{
    return ((MistTransport_TypeDef *)context)->busy;
}

static void assertPixelEquals(const RgbColor_TypeDef *actual,
                              const RgbColor_TypeDef *expected)
{
    assert(actual->red == expected->red);
    assert(actual->green == expected->green);
    assert(actual->blue == expected->blue);
}

int main(void)
{
    MistTransport_TypeDef fake;
    ScenarioFrameTransport_TypeDef transport = {
        &fake, mistStartFrame, mistIsBusy
    };
    ScenarioVm_TypeDef vm;
    RgbFramebuffer_TypeDef framebuffer;
    uint32_t nowMs;
    uint8_t maximumTransmitted = 0U;

    memset(&fake, 0, sizeof(fake));
    RgbFramebuffer_Init(&framebuffer, 16U);
    ScenarioVm_Init(&vm, &framebuffer, &transport);
    fake.vm = &vm;
    assert(sizeof(mistBytecode) == 420U);
    assert(ScenarioVm_Start(&vm, mistBytecode, sizeof(mistBytecode)));

    for (nowMs = 0U; nowMs < 15000U
         && fake.count < MIST_TEST_FRAME_COUNT; ++nowMs) {
        uint32_t before = fake.count;

        if (fake.busy && fake.count != 0U
            && nowMs > fake.times[fake.count - 1U]) {
            fake.busy = false;
        }
        assert(ScenarioVm_Process(&vm, nowMs) != SCENARIO_VM_STATE_ERROR);
        if (fake.count != before) {
            fake.times[fake.count - 1U] = nowMs;
        }
    }

    assert(fake.count == MIST_TEST_FRAME_COUNT);
    assert(vm.error == SCENARIO_VM_ERROR_NONE);
    assert(vm.state != SCENARIO_VM_STATE_STOPPED);

    for (uint32_t frame = 0U; frame < fake.count; ++frame) {
        uint32_t cycleIndex = frame % MIST_CYCLE_FRAME_COUNT;

        assert(fake.brightness[frame] == expectedBrightness[cycleIndex]);
        assertPixelEquals(&fake.logical[frame].pixels[0],
                          &expectedInjection[cycleIndex]);
        assert(expectedInjection[cycleIndex].red
               <= expectedInjection[cycleIndex].green);
        assert(expectedInjection[cycleIndex].green
               <= expectedInjection[cycleIndex].blue);
        if (frame != 0U) {
            uint32_t elapsed = fake.times[frame] - fake.times[frame - 1U];

            assert(elapsed >= 180U);
            assert(elapsed <= 185U);
            for (uint8_t pixel = 1U; pixel < 16U; ++pixel) {
                assertPixelEquals(&fake.logical[frame].pixels[pixel],
                                  &fake.logical[frame - 1U].pixels[pixel - 1U]);
            }
        }
        for (uint8_t pixel = 0U; pixel < 16U; ++pixel) {
            const RgbColor_TypeDef *value
                = &fake.transmitted[frame].pixels[pixel];

            if (value->red > maximumTransmitted) {
                maximumTransmitted = value->red;
            }
            if (value->green > maximumTransmitted) {
                maximumTransmitted = value->green;
            }
            if (value->blue > maximumTransmitted) {
                maximumTransmitted = value->blue;
            }
        }
    }

    for (uint8_t frame = 1U; frame <= 16U; ++frame) {
        assert(expectedBrightness[frame] >= expectedBrightness[frame - 1U]);
    }
    for (uint8_t frame = 17U; frame < MIST_CYCLE_FRAME_COUNT; ++frame) {
        assert(expectedBrightness[frame] <= expectedBrightness[frame - 1U]);
    }
    assert(maximumTransmitted > 0U);
    assert(maximumTransmitted <= 40U);
    return 0;
}
