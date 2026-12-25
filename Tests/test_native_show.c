/* Native 256-pixel mist show: ownership, black release, gain and HTTP selection.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "http_api.h"
#include "native_show.h"
#include "strip_control.h"
#include "strip_test.h"
#include "mist_profile.h"

#define PIXELS 256U
#define STEPS (sizeof(mistProfile) / sizeof(mistProfile[0]))

static unsigned busyUntil;
static uint32_t nowMs;
static unsigned sent;
static ScenarioFrameResult_TypeDef nextResult = SCENARIO_FRAME_RESULT_OK;
static RgbFramebuffer_TypeDef last;

/** @brief Model a 256-pixel frame plus reset-low: busy for 10 ms. */
static bool test_IsBusy(void *context)
{
    (void)context;
    return nowMs < busyUntil;
}

static ScenarioFrameResult_TypeDef test_Start(void *context, const RgbFramebuffer_TypeDef *frame)
{
    assert(!test_IsBusy(context) && frame->pixelCount == PIXELS);
    if (nextResult != SCENARIO_FRAME_RESULT_OK) return nextResult;
    last = *frame;
    busyUntil = nowMs + 10U;
    ++sent;
    return SCENARIO_FRAME_RESULT_OK;
}

static const ScenarioFrameTransport_TypeDef transport = {.startFrame = test_Start,
                                                         .isBusy = test_IsBusy};

static bool test_IsBlack(void)
{
    for (unsigned i = 0; i < PIXELS; ++i) {
        if (last.pixels[i].red || last.pixels[i].green || last.pixels[i].blue) return false;
    }
    return true;
}

static unsigned test_Peak(void)
{
    unsigned peak = 0;
    for (unsigned i = 0; i < PIXELS; ++i) {
        const uint8_t *c = &last.pixels[i].red;
        for (unsigned k = 0; k < 3; ++k) if (c[k] > peak) peak = c[k];
    }
    return peak;
}

/** @brief Run the cooperative loop for a span of milliseconds. */
static void test_Run(unsigned ms, bool paused)
{
    for (unsigned end = nowMs + ms; nowMs < end; ++nowMs) NativeShow_Process(nowMs, paused);
}

static void test_Ownership(void)
{
    nowMs = 1000U;
    assert(!NativeShow_Init(NULL, PIXELS, mistProfile, STEPS, MIST_PROFILE_STEP_MS));
    assert(!NativeShow_OwnsOutput() && !NativeShow_Start(NATIVE_SHOW_MIST, 255U));
    assert(NativeShow_Init(&transport, PIXELS, mistProfile, STEPS, MIST_PROFILE_STEP_MS));
    /* Power-up blanks the whole chain before releasing it. */
    assert(NativeShow_OwnsOutput() && !NativeShow_IsPlaying());
    test_Run(1, true);
    assert(sent == 0U);
    test_Run(30, false);
    assert(sent == 1U && test_IsBlack() && !NativeShow_OwnsOutput());
    assert(NativeShow_GetStatus()->state == NATIVE_SHOW_OFF);

    /* Start fades in from black, one level per frame, at about 100 frames/s. */
    assert(NativeShow_Start(NATIVE_SHOW_MIST, 255U) && NativeShow_IsPlaying() && NativeShow_OwnsOutput());
    unsigned before = sent;
    test_Run(100, true);
    assert(sent == before);
    for (unsigned n = 1; n <= 18; ++n) {
        test_Run(10, false);
        assert(test_Peak() <= n);
    }
    test_Run(10000, false);
    assert(sent - before >= 1000U && sent - before <= 1020U);
    unsigned peak = test_Peak();
    assert(peak >= 16U && peak <= 17U);

    /* Brightness only: still playing, no black frame, lower targets. */
    assert(NativeShow_Start(NATIVE_SHOW_MIST, 128U) && NativeShow_IsPlaying());
    test_Run(2000, false);
    assert(test_Peak() <= 9U && test_Peak() >= 7U);

    /* Stop waits for the in-flight frame, then sends one full black frame. */
    NativeShow_Stop();
    assert(NativeShow_OwnsOutput() && !NativeShow_IsPlaying());
    before = sent;
    while (NativeShow_OwnsOutput()) test_Run(1, false);
    assert(sent == before + 1U && test_IsBlack());

    /* A retried black frame is still required; a start during it resumes afterwards. */
    assert(NativeShow_Start(NATIVE_SHOW_MIST, 255U));
    test_Run(50, false);
    NativeShow_Stop();
    nextResult = SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY;
    test_Run(30, false);
    assert(NativeShow_OwnsOutput() && NativeShow_GetStatus()->retries > 0U);
    nextResult = SCENARIO_FRAME_RESULT_OK;
    before = sent;
    while (NativeShow_GetStatus()->state != NATIVE_SHOW_BLACK) test_Run(1, false);
    assert(sent == before + 1U && test_IsBlack());
    assert(NativeShow_Start(NATIVE_SHOW_MIST, 255U) && !NativeShow_IsPlaying());
    test_Run(30, false);
    assert(NativeShow_IsPlaying() && NativeShow_GetStatus()->state == NATIVE_SHOW_RUNNING);

    /* A clock fault releases the strip so the scenario player reports it. */
    nextResult = SCENARIO_FRAME_RESULT_CLOCK_ERROR;
    test_Run(30, false);
    assert(!NativeShow_OwnsOutput());
    nextResult = SCENARIO_FRAME_RESULT_OK;

    /* Stop before the first render needs no black frame. */
    assert(NativeShow_Start(NATIVE_SHOW_MIST, 255U));
    before = sent;
    NativeShow_Stop();
    test_Run(30, false);
    assert(sent == before && !NativeShow_OwnsOutput());
}

static unsigned queued;
static uint8_t queuedShow, queuedEntry;

static bool test_Select(uint8_t show, uint8_t entry, uint32_t ms)
{
    (void)ms;
    queuedShow = show;
    queuedEntry = entry;
    ++queued;
    return true;
}

static bool test_Upload(const ScenarioImage_TypeDef *image, uint32_t ms)
{
    (void)image;
    (void)ms;
    ++queued;
    return true;
}

/** @brief Send one guarded scenario request and return the status line. */
static const char *test_Http(const char *query)
{
    static char buffer[HTTP_API_LIMIT + 1U];
    strcpy(buffer, "POST /api/v1/strip/scenario?");
    strcat(buffer, query);
    strcat(buffer, " HTTP/1.0\r\nX-Strip-Control: 1\r\n\r\n");
    assert(HttpApi_Process(buffer, (uint16_t)strlen(buffer), nowMs, true));
    return buffer;
}

static void test_Control(void)
{
    StripControl_Init(test_Select, test_Upload);
    assert(!NativeShow_IsPlaying());

    /* show=9 has one entry and no pixel prefix. */
    assert(strstr(test_Http("strip=0&show=9&entry=1"), "400 Bad Request"));
    assert(strstr(test_Http("strip=0&show=9&entry=0&pixels=20"), "400 Bad Request"));
    assert(strstr(test_Http("strip=0&show=11&entry=0"), "400 Bad Request"));
    assert(strstr(test_Http("strip=0&show=10&entry=0&pixels=5"), "400 Bad Request"));
    assert(queued == 0U);
    assert(strstr(test_Http("strip=0&show=9&entry=0&brightness=200"), "202 Accepted"));
    assert(queued == 1U && queuedShow == 0U && queuedEntry == 0U);
    assert(StripControl_IsPending() && !NativeShow_IsPlaying());
    assert(strstr(test_Http("strip=0&show=9&entry=0"), "409 Conflict"));

    /* The boot restart goes through black; mist appears only after STARTED. */
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    assert(!NativeShow_IsPlaying());
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(NativeShow_IsPlaying() && !StripControl_IsPending());
    test_Run(1000, false);
    assert(test_Peak() <= 14U);

    /* Reselecting the playing show changes brightness without a transition. */
    assert(strstr(test_Http("strip=0&show=9&entry=0"), "202 Accepted"));
    assert(queued == 1U && NativeShow_IsPlaying() && !StripControl_IsPending());

    /* A later STARTED, from a serial switch or library show, never restarts it. */
    assert(strstr(test_Http("strip=0&show=2&entry=3&pixels=10"), "202 Accepted"));
    assert(queued == 2U && queuedShow == 2U && queuedEntry == 3U);
    StripControl_Process(SHOW_LIBRARY_SCANNING);
    assert(NativeShow_IsPlaying());
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    assert(!NativeShow_IsPlaying() && NativeShow_OwnsOutput());
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(!NativeShow_IsPlaying());
    while (NativeShow_OwnsOutput()) test_Run(1, false);
    assert(test_IsBlack());

    /* A library fault also removes the overlay. */
    assert(strstr(test_Http("strip=0&show=9&entry=0"), "202 Accepted"));
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    test_Run(100, false);
    assert(NativeShow_IsPlaying());
    StripControl_Process(SHOW_LIBRARY_FAULT);
    assert(!NativeShow_IsPlaying());
    while (NativeShow_OwnsOutput()) test_Run(1, false);

    /* A rejected boot switch leaves the mist request unfulfilled. */
    assert(strstr(test_Http("strip=0&show=9&entry=0"), "202 Accepted"));
    StripControl_Process(SHOW_LIBRARY_PAUSED);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(!NativeShow_IsPlaying());
}

/** @brief Exact target, in levels, of one channel at a wheel position in sextants. */
static double test_Wheel(double hue, unsigned channel, double peak)
{
    hue = fmod(hue, 6.0);
    if (hue < 0) hue += 6.0;
    unsigned sextant = (unsigned)hue;
    double f = hue - sextant;
    /* Red, yellow, green, cyan, blue, magenta; quadratic ramps. */
    static const int lead[6] = {0, 1, 1, 2, 2, 0};
    static const int ramp[6] = {1, 0, 2, 1, 0, 2};
    static const int up[6] = {1, 0, 1, 0, 1, 0};
    if ((int)channel == lead[sextant]) return peak;
    if ((int)channel == ramp[sextant]) return peak * (up[sextant] ? f * f : (1 - f) * (1 - f));
    return 0.0;
}

/** @brief Wheel shape, peak, step limit, smooth motion and the 60 s cycle. */
static void test_Rainbow(void)
{
    static RainbowSmooth_TypeDef rainbow;
    static RgbFramebuffer_TypeDef frame, previous;
    const uint32_t startMs = 0xFFFF8000U;  /* Crosses the 32-bit tick wrap. */
    const double peak = NATIVE_SHOW_RAINBOW_PEAK;
    assert(!RainbowSmooth_Init(&rainbow, 0U, 60000U, 24U, 0U));
    assert(!RainbowSmooth_Init(&rainbow, PIXELS, 0U, 24U, 0U));
    assert(!RainbowSmooth_Init(&rainbow, PIXELS, 60000U, 0U, 0U));
    assert(RainbowSmooth_Init(&rainbow, NATIVE_SHOW_RAINBOW_PERIOD_PIXELS,
                              NATIVE_SHOW_RAINBOW_CYCLE_MS, NATIVE_SHOW_RAINBOW_PEAK, startMs));
    RgbFramebuffer_Init(&frame, PIXELS);
    /* Fade in from black without advancing the phase. */
    for (unsigned n = 1; n <= 30; ++n) {
        RainbowSmooth_Render(&rainbow, &frame, startMs);
        for (unsigned i = 0; i < PIXELS; ++i) {
            const uint8_t *c = &frame.pixels[i].red;
            assert(c[0] <= n && c[1] <= n && c[2] <= n);
        }
    }
    /* Phase zero: pixel 0 red, one wheel across the strip, hue decreasing with index. */
    assert(frame.pixels[0].red == 24 && frame.pixels[0].green == 0 && frame.pixels[0].blue == 0);
    previous = frame;
    unsigned maximumStep = 0, sumMax = 0, sumMin = 1000;
    double drift = 0;
    for (uint32_t elapsed = 10; elapsed <= 120000U; elapsed += 10U) {
        RainbowSmooth_Render(&rainbow, &frame, startMs + elapsed);
        double position = 6.0 * (elapsed % 60000U) / 60000.0;
        for (unsigned i = 0; i < PIXELS; ++i) {
            const uint8_t *c = &frame.pixels[i].red;
            const uint8_t *b = &previous.pixels[i].red;
            unsigned sum = 0;
            for (unsigned k = 0; k < 3; ++k) {
                double target = test_Wheel(position - 6.0 * i / PIXELS, k, peak);
                /* Fixed-point wheel and ramp: within 2% of a level of floor/ceiling. */
                assert(fabs(c[k] - target) < 1.02);
                assert(c[k] <= peak);
                unsigned step = (unsigned)abs((int)c[k] - b[k]);
                if (step > maximumStep) maximumStep = step;
                sum += c[k];
                drift += c[k] - target;
            }
            if (sum > sumMax) sumMax = sum;
            if (sum < sumMin) sumMin = sum;
        }
        previous = frame;
    }
    /* Smooth: never more than one level per frame; current stays bounded. */
    assert(maximumStep == 1U);
    assert(sumMin >= 23U && sumMax <= 2U * 24U + 1U);
    /* Dithering is unbiased over the run. */
    assert(fabs(drift / (12000.0 * PIXELS * 3)) < 0.02);
    /* Gain scales the leading channel. */
    RainbowSmooth_SetGain(&rainbow, 128U);
    for (unsigned n = 0; n < 40; ++n) RainbowSmooth_Render(&rainbow, &frame, startMs + 120000U);
    for (unsigned i = 0; i < PIXELS; ++i) {
        const uint8_t *c = &frame.pixels[i].red;
        assert(c[0] <= 13 && c[1] <= 13 && c[2] <= 13);
    }
}

/** @brief Swap native effects through one full black frame without a library request. */
static void test_Swap(void)
{
    unsigned before = queued;
    assert(strstr(test_Http("strip=0&show=10&entry=0"), "202 Accepted"));
    assert(queued == before + 1U && queuedShow == 0U);
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(NativeShow_IsPlayingEffect(NATIVE_SHOW_RAINBOW));
    test_Run(1000, false);
    assert(last.pixels[0].red >= 20U);

    /* Mist while rainbow plays: black, then mist, no new library selection. */
    assert(strstr(test_Http("strip=0&show=9&entry=0"), "202 Accepted"));
    assert(queued == before + 1U && !StripControl_IsPending());
    assert(!NativeShow_IsPlaying() && NativeShow_OwnsOutput());
    bool black = false;
    while (!NativeShow_IsPlaying()) {
        test_Run(1, false);
        black = black || test_IsBlack();
    }
    assert(black && NativeShow_IsPlayingEffect(NATIVE_SHOW_MIST));
    test_Run(1000, false);
    assert(test_Peak() <= 17U);

    /* Rainbow again, then a library show stops it through black. */
    assert(strstr(test_Http("strip=0&show=10&entry=0&brightness=64"), "202 Accepted"));
    test_Run(1000, false);
    assert(NativeShow_IsPlayingEffect(NATIVE_SHOW_RAINBOW) && test_Peak() <= 7U);
    assert(strstr(test_Http("strip=0&show=1&entry=0"), "202 Accepted"));
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    while (NativeShow_OwnsOutput()) test_Run(1, false);
    assert(test_IsBlack());
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(!NativeShow_IsPlaying());
}

int main(void)
{
    test_Ownership();
    test_Control();
    test_Rainbow();
    test_Swap();
    return 0;
}
