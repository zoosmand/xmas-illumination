/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "strip_control.h"
#include "strip_test.h"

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

void StripControl_Init(bool (*select)(uint8_t, uint8_t, uint32_t),
                       bool (*upload)(const ScenarioImage_TypeDef *, uint32_t))
{
    queueSelection = select;
    queueUpload = upload;
    active = defaults;
    pending = false;
    switching = false;
}

bool StripControl_Upload(const ScenarioImage_TypeDef *image, uint32_t nowMs)
{
    if (!queueUpload || pending || StripTest_IsActive() || !queueUpload(image, nowMs)) return false;
    requested = defaults;
    pending = true;
    return true;
}

bool StripControl_IsPending(void)
{
    return pending;
}

bool StripControl_Select(uint8_t show, uint8_t entry, uint8_t brightness,
                         uint8_t pixels, uint32_t nowMs)
{
    if (!queueSelection || pending || StripTest_IsActive()
        || !queueSelection(show, entry, nowMs)) return false;
    requested = (StripSettings_TypeDef){brightness, pixels};
    pending = true;
    return true;
}

/** @brief Serial transitions have no pending HTTP parameters. */
static StripSettings_TypeDef stripControl_Target(void)
{
    return pending ? requested : defaults;
}

void StripControl_Process(ShowLibraryState_TypeDef state)
{
    /* STARTED stays latched. Commit once; a serial switch has no HTTP settings. */
    if (state == SHOW_LIBRARY_STARTED && (pending || switching)) {
        active = stripControl_Target();
    }
    switching = state == SHOW_LIBRARY_SWITCHING;
    if (!switching && state != SHOW_LIBRARY_SCANNING && state != SHOW_LIBRARY_VERIFYING) {
        pending = false;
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
