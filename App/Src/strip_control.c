/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "strip_control.h"
#include "strip_test.h"
#ifdef NATIVE_SHOW
#include "native_show.h"
#endif

/** @brief Output restrictions, independent of the VM's own brightness.
 * @param brightness Scale in 255ths.
 * @param pixels Visible prefix length.
 */
typedef struct {
    uint8_t brightness;
    uint8_t pixels;
} StripSettings_TypeDef;

static const StripSettings_TypeDef defaults = {255U, STRIP_TEST_PIXELS};
static StripSettings_TypeDef active = {255U, STRIP_TEST_PIXELS};
static StripSettings_TypeDef requested;
static bool pending;
static bool switching;
static bool (*queueSelection)(uint8_t, uint8_t, uint32_t);

static bool (*queueUpload)(const ScenarioImage_TypeDef *, uint32_t);
#ifdef NATIVE_SHOW
static bool nativeRequested;
static NativeShowEffect_TypeDef nativeEffect;
static uint8_t nativeBrightness;
#endif

void StripControl_Init(bool (*select)(uint8_t, uint8_t, uint32_t),
                       bool (*upload)(const ScenarioImage_TypeDef *, uint32_t))
{
    queueSelection = select;
    queueUpload = upload;
    active = defaults;
    pending = false;
    switching = false;
#ifdef NATIVE_SHOW
    nativeRequested = false;
#endif
}

bool StripControl_Upload(const ScenarioImage_TypeDef *image, uint32_t nowMs)
{
    if (!queueUpload || pending || StripTest_IsActive() || !queueUpload(image, nowMs)) return false;
    requested = defaults;
    pending = true;
#ifdef NATIVE_SHOW
    nativeRequested = false;
#endif
    return true;
}

bool StripControl_IsPending(void)
{
    return pending;
}

bool StripControl_Select(uint8_t show, uint8_t entry, uint8_t brightness,
                         uint8_t pixels, uint32_t nowMs)
{
#ifdef NATIVE_SHOW
    if (show == STRIP_CONTROL_MIST_SHOW || show == STRIP_CONTROL_RAINBOW_SHOW) {
        NativeShowEffect_TypeDef effect = show == STRIP_CONTROL_MIST_SHOW
                                          ? NATIVE_SHOW_MIST : NATIVE_SHOW_RAINBOW;
        if (!queueSelection || pending || StripTest_IsActive() || entry != 0U) return false;
        /* Already overlaying boot: change gain only, or swap effects through
         * one full black frame, without a library transition. */
        if (NativeShow_IsPlaying()) return NativeShow_Start(effect, brightness);
        /* Restart the boot scenario underneath through the normal black handoff,
         * then overlay the full strip once the library reports STARTED. */
        if (!queueSelection(0U, 0U, nowMs)) return false;
        requested = defaults;
        nativeRequested = true;
        nativeEffect = effect;
        nativeBrightness = brightness;
        pending = true;
        return true;
    }
#endif
    if (!queueSelection || pending || StripTest_IsActive()
        || !queueSelection(show, entry, nowMs)) return false;
    requested = (StripSettings_TypeDef){brightness, pixels};
    pending = true;
#ifdef NATIVE_SHOW
    nativeRequested = false;
#endif
    return true;
}

/** @brief Serial transitions have no pending HTTP parameters. */
static StripSettings_TypeDef stripControl_Target(void)
{
    return pending ? requested : defaults;
}

void StripControl_Process(ShowLibraryState_TypeDef state)
{
#ifdef NATIVE_SHOW
    /* Release the strip before any transition can wait for black, including
     * serial selections and uploads. A fault must not leave a native show on top. */
    if (state == SHOW_LIBRARY_SWITCHING || state == SHOW_LIBRARY_FAULT) {
        NativeShow_Stop();
    }
    if (state == SHOW_LIBRARY_STARTED && pending && nativeRequested) {
        (void)NativeShow_Start(nativeEffect, nativeBrightness);
    }
#endif
    /* STARTED stays latched. Commit once; a serial switch has no HTTP settings. */
    if (state == SHOW_LIBRARY_STARTED && (pending || switching)) {
        active = stripControl_Target();
    }
    switching = state == SHOW_LIBRARY_SWITCHING;
    if (!switching && state != SHOW_LIBRARY_SCANNING && state != SHOW_LIBRARY_VERIFYING) {
        pending = false;
#ifdef NATIVE_SHOW
        nativeRequested = false;
#endif
    }
}

const RgbFramebuffer_TypeDef *StripControl_Render(const RgbFramebuffer_TypeDef *frame)
{
    static RgbFramebuffer_TypeDef output;
    /* Use the target even if the VM submits a frame before STARTED is reported.
     * Keep active intact until success so a failed handoff cannot change it. */
    StripSettings_TypeDef settings = switching ? stripControl_Target() : active;
    if (settings.brightness == 255U && settings.pixels >= frame->pixelCount) return frame;
    output = *frame;
    for (unsigned i = settings.pixels; i < output.pixelCount; ++i) {
        output.pixels[i] = (RgbColor_TypeDef){0};
    }
    RgbFramebuffer_ApplyBrightness(&output, settings.brightness);
    return &output;
}
