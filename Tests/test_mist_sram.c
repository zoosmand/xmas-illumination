/* Verify the A4 reference and its smooth 256-pixel sub-pixel rendering. */
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include "scenario_vm.h"
#include "mist_smooth.h"
#include "mist_code.h"
#include "mist_profile.h"

#define STEPS 44U
#define PIXELS 256U

static unsigned frames;
static uint32_t nowMs, previousMs;

/** @brief Transmitted A4 level of one channel at profile step k. */
static uint8_t test_Level(unsigned step, unsigned channel)
{
    return (uint8_t)((mistCode[8 + 11 * step + channel] * 64U + 127U) / 255U);
}

/** @brief Model 8 ms transmission and 2 ms reset-low. */
static bool test_IsBusy(void *context)
{
    (void)context;
    return frames && nowMs - previousMs < 10U;
}

/** @brief Compare every VM output pixel with its independent delay in the A4 stream. */
static ScenarioFrameResult_TypeDef test_Start(void *context, const RgbFramebuffer_TypeDef *frame)
{
    assert(frame->pixelCount == PIXELS && !test_IsBusy(context));
    if (frames) assert(nowMs - previousMs >= 82U && nowMs - previousMs <= 85U);
    for (unsigned i = 0; i < PIXELS; ++i) {
        const uint8_t *actual = &frame->pixels[i].red;
        for (unsigned c = 0; c < 3; ++c) {
            assert(actual[c] == (i <= frames ? test_Level((frames - i) % STEPS, c) : 0U));
        }
    }
    previousMs = nowMs;
    ++frames;
    return SCENARIO_FRAME_RESULT_OK;
}

/** @brief Exact blended target, in levels, of pixel i at phase t ms. */
static double test_Target(uint32_t phaseMs, unsigned i, unsigned c)
{
    double position = fmod((double)(phaseMs % (STEPS * MIST_PROFILE_STEP_MS)) / MIST_PROFILE_STEP_MS
                           - i + 64.0 * STEPS, STEPS);
    unsigned step = (unsigned)position;
    double fraction = floor((position - step) * 256.0 + 1e-9) / 256.0;
    return test_Level(step, c) * (1.0 - fraction) + test_Level((step + 1) % STEPS, c) * fraction;
}

static void test_Reference(void)
{
    static RgbFramebuffer_TypeDef frame;
    static ScenarioVm_TypeDef vm;
    const ScenarioFrameTransport_TypeDef transport = {.startFrame = test_Start, .isBusy = test_IsBusy};
    RgbFramebuffer_Init(&frame, PIXELS);
    ScenarioVm_Init(&vm, &frame, &transport);
    assert(ScenarioVm_Start(&vm, mistCode, sizeof(mistCode)));
    for (; nowMs < 30000 && frames < 320; ++nowMs) ScenarioVm_Process(&vm, nowMs);
    assert(frames == 320);

    assert(sizeof(mistProfile) / sizeof(mistProfile[0]) == STEPS);
    for (unsigned k = 0; k < STEPS; ++k) {
        assert(mistProfile[k].red == test_Level(k, 0) && mistProfile[k].green == test_Level(k, 1)
               && mistProfile[k].blue == test_Level(k, 2));
    }
}

/** @brief Fade in from black one level per frame without advancing the phase. */
static void test_Settle(MistSmooth_TypeDef *mist, RgbFramebuffer_TypeDef *frame, uint32_t atMs)
{
    for (unsigned n = 1; n <= 18; ++n) {
        MistSmooth_Render(mist, frame, atMs);
        for (unsigned i = 0; i < PIXELS; ++i) {
            assert(frame->pixels[i].red <= n && frame->pixels[i].green <= n
                   && frame->pixels[i].blue <= n);
        }
    }
}

/** @brief Whole-step phases reproduce the steady-state A4 shift frames exactly. */
static void test_WholeSteps(void)
{
    static MistSmooth_TypeDef mist;
    static RgbFramebuffer_TypeDef frame;
    RgbFramebuffer_Init(&frame, PIXELS);
    assert(MistSmooth_Init(&mist, mistProfile, STEPS, MIST_PROFILE_STEP_MS, 1000U));
    test_Settle(&mist, &frame, 1000U);
    for (unsigned n = 0; n < 3 * STEPS; ++n) {
        MistSmooth_Render(&mist, &frame, 1000U + n * MIST_PROFILE_STEP_MS);
        for (unsigned i = 0; i < PIXELS; ++i) {
            const uint8_t *actual = &frame.pixels[i].red;
            for (unsigned c = 0; c < 3; ++c) {
                assert(actual[c] == test_Level((n + 64 * STEPS - i) % STEPS, c));
            }
        }
    }
}

/** @brief A 10 ms frame stream stays within floor/ceiling and moves one level at most. */
static void test_Stream(void)
{
    static MistSmooth_TypeDef mist;
    static RgbFramebuffer_TypeDef frame, previous;
    const uint32_t startMs = 0xFFFF0000U;  /* Crosses the 32-bit tick wrap. */
    unsigned changes = 0, maximumStep = 0, peak[3] = {0};
    RgbFramebuffer_Init(&frame, PIXELS);
    assert(MistSmooth_Init(&mist, mistProfile, STEPS, MIST_PROFILE_STEP_MS, startMs));
    test_Settle(&mist, &frame, startMs);
    previous = frame;
    for (uint32_t elapsed = 0; elapsed < 120000U; elapsed += 10U) {
        MistSmooth_Render(&mist, &frame, startMs + elapsed);
        for (unsigned i = 0; i < PIXELS; ++i) {
            const uint8_t *actual = &frame.pixels[i].red;
            const uint8_t *before = &previous.pixels[i].red;
            for (unsigned c = 0; c < 3; ++c) {
                double target = test_Target(elapsed, i, c);
                if (target < 0.5) assert(actual[c] == 0);
                else assert(actual[c] == floor(target) || actual[c] == ceil(target));
                if (actual[c] > peak[c]) peak[c] = actual[c];
                {
                    unsigned step = (unsigned)abs((int)actual[c] - before[c]);
                    if (step > maximumStep) maximumStep = step;
                    changes += step != 0;
                }
            }
        }
        previous = frame;
    }
    assert(maximumStep == 1U && changes > 0);
    assert(peak[0] == 11 && peak[1] == 14 && peak[2] == 17);
}

/** @brief Dithering averages to the blended target at a frozen phase. */
static void test_Average(void)
{
    static MistSmooth_TypeDef mist;
    static RgbFramebuffer_TypeDef frame;
    static unsigned sum[PIXELS][3];
    const uint32_t phaseMs = 1234U;
    RgbFramebuffer_Init(&frame, PIXELS);
    assert(MistSmooth_Init(&mist, mistProfile, STEPS, MIST_PROFILE_STEP_MS, 0U));
    test_Settle(&mist, &frame, phaseMs);
    for (unsigned n = 0; n < 256; ++n) {
        MistSmooth_Render(&mist, &frame, phaseMs);
        for (unsigned i = 0; i < PIXELS; ++i)
            for (unsigned c = 0; c < 3; ++c) sum[i][c] += (&frame.pixels[i].red)[c];
    }
    for (unsigned i = 0; i < PIXELS; ++i) {
        for (unsigned c = 0; c < 3; ++c) {
            double target = test_Target(phaseMs, i, c);
            if (target >= 0.5) assert(fabs(sum[i][c] / 256.0 - target) < 1.0 / 256.0);
        }
    }
}

int main(void)
{
    test_Reference();
    test_WholeSteps();
    test_Stream();
    test_Average();
    return 0;
}
