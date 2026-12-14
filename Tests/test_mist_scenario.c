/* Real-VM host test for the slow floating mist scenario. */
#include <assert.h>
#include <string.h>
#include "scenario_vm.h"
#include "mist_bytecode.h"

#define MIST_CYCLE_FRAME_COUNT 44U
#define MIST_TEST_FRAME_COUNT (3U * MIST_CYCLE_FRAME_COUNT)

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

static const RgbColor_TypeDef expectedInjection[MIST_CYCLE_FRAME_COUNT] = {
    {0U, 0U, 0U}, {0U, 4U, 4U}, {4U, 4U, 8U}, {4U, 8U, 12U},
    {8U, 12U, 16U}, {8U, 12U, 16U}, {4U, 8U, 12U}, {4U, 4U, 8U},
    {4U, 4U, 8U}, {4U, 8U, 12U}, {8U, 12U, 16U}, {8U, 12U, 20U},
    {12U, 16U, 24U}, {16U, 20U, 28U}, {16U, 24U, 32U}, {20U, 24U, 36U},
    {24U, 28U, 40U}, {24U, 32U, 44U}, {28U, 36U, 48U}, {32U, 40U, 52U},
    {36U, 44U, 56U}, {40U, 48U, 60U}, {44U, 52U, 64U}, {44U, 52U, 64U},
    {44U, 56U, 68U}, {44U, 56U, 68U}, {44U, 56U, 68U}, {44U, 52U, 64U},
    {40U, 48U, 60U}, {36U, 44U, 56U}, {32U, 40U, 52U}, {28U, 36U, 48U},
    {24U, 32U, 44U}, {24U, 28U, 40U}, {20U, 24U, 36U}, {16U, 24U, 32U},
    {16U, 20U, 28U}, {12U, 16U, 24U}, {8U, 12U, 20U}, {8U, 12U, 16U},
    {4U, 8U, 12U}, {4U, 4U, 8U}, {0U, 4U, 4U}, {0U, 0U, 0U}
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

/** @brief Check one transmitted channel, including startup and loop boundaries. */
static void assertSmooth(uint8_t previous, uint8_t current)
{
    assert(current <= previous + 1U && previous <= current + 1U);
}

/** @brief Exercise a complete startup and two steady cycles at the given strip length. */
static void testMist(uint16_t pixelCount)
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
    RgbFramebuffer_Init(&framebuffer, pixelCount);
    ScenarioVm_Init(&vm, &framebuffer, &transport);
    fake.vm = &vm;
    assert(sizeof(mistBytecode) == 490U);
    assert(ScenarioVm_Start(&vm, mistBytecode, sizeof(mistBytecode)));

    for (nowMs = 0U; nowMs < 15000U
         && fake.count < MIST_TEST_FRAME_COUNT; ++nowMs) {
        uint32_t before = fake.count;

        if (fake.busy && fake.count != 0U
            && nowMs - fake.times[fake.count - 1U] >= 2U) {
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

        assert(fake.brightness[frame] == 64U);
        assert(fake.transmitted[frame].pixelCount == pixelCount);
        assertPixelEquals(&fake.logical[frame].pixels[0],
                          &expectedInjection[cycleIndex]);
        assert(expectedInjection[cycleIndex].red
               <= expectedInjection[cycleIndex].green);
        assert(expectedInjection[cycleIndex].green
               <= expectedInjection[cycleIndex].blue);
        if (frame != 0U) {
            uint32_t elapsed = fake.times[frame] - fake.times[frame - 1U];

            /* Two busy ticks, one VM resume tick, then WAIT 72. */
            assert(elapsed == 75U);
            for (uint16_t pixel = 1U; pixel < pixelCount; ++pixel) {
                assertPixelEquals(&fake.logical[frame].pixels[pixel],
                                  &fake.logical[frame - 1U].pixels[pixel - 1U]);
            }
        }
        for (uint16_t pixel = 0U; pixel < pixelCount; ++pixel) {
            const RgbColor_TypeDef *value
                = &fake.transmitted[frame].pixels[pixel];

            RgbColor_TypeDef previous = {0U, 0U, 0U};
            if (frame != 0U) {
                previous = fake.transmitted[frame - 1U].pixels[pixel];
            }
            assertSmooth(previous.red, value->red);
            assertSmooth(previous.green, value->green);
            assertSmooth(previous.blue, value->blue);
            assert(value->red <= value->green && value->green <= value->blue);
            if (frame >= MIST_CYCLE_FRAME_COUNT) {
                uint32_t source = (frame - pixel) % MIST_CYCLE_FRAME_COUNT;
                const RgbColor_TypeDef *sample = &expectedInjection[source];
                assert(value->red * 4U == sample->red);
                assert(value->green * 4U == sample->green);
                assert(value->blue * 4U == sample->blue);
            }
            if (value->blue > maximumTransmitted) {
                maximumTransmitted = value->blue;
            }
        }
    }
    assert(maximumTransmitted == 17U);
}

int main(void)
{
    testMist(16U);
    testMist(20U);
    return 0;
}
