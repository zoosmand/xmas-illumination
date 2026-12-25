/* Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "show_control.h"

#ifdef NOR_LIBRARY_PROFILE
#include <string.h>
#include "nor_loader.h"
#include "nor_spi1.h"
#include "scenario_ws2812.h"
#include "show_library.h"
#include "show_map.h"
#ifdef NOR_SHOW_PROVISION
#include "show_provision.h"
#endif
#include "ws2812.h"
#ifdef W5500_HTTP
#include "strip_test.h"
#include "strip_control.h"
#include "board_config.h"
#ifdef NATIVE_SHOW
#include "native_show.h"
#endif
_Static_assert(STRIP_TEST_PIXELS == BOARD_SCENARIO_PIXEL_COUNT, "diagnostic strip length");
#endif
#include "xmup_control.h"

#define SHOW_CONTROL_FRAME_MS 100U

_Static_assert(SHOW_BANK_CHUNK == W25Q64_CHUNK_SIZE, "one read per chunk");
_Static_assert(SHOW_CONTROL_STATUS_SIZE == 4U + 3U * 13U, "XMUP report layout");

static bool loading = true;
static bool attached;
static W25Q64Frame_TypeDef frame;
static bool pending;
static uint32_t tickMs;
static uint32_t startedMs;
#ifdef NATIVE_SHOW
/* Power-up selects the native show once the boot scenario is stable. */
static bool bootMist = true;
#endif

bool ShowControl_IsReady(void)
{
    return attached;
}

/** @brief Read-only by default; a confirmed install invalidates the old view. */
static uint32_t showControl_View(void *context)
{
    (void)context;
#ifdef NOR_SHOW_PROVISION
    return ShowProvision_GetView();
#else
    return 1U;
#endif
}

/** @brief Sample the DMA error counter, independently of storage failures. */
static uint32_t showControl_OutputErrors(void *context)
{
    (void)context;
    return WS2812_GetTransferErrorCount();
}

/** @brief Release CS before abandoning any partially clocked frame. */
static void showControl_Abort(void)
{
    if (pending) {
        (void)NorSpi1_Transfer(NULL);
        pending = false;
    }
}

/** @brief Advance one SPI step for the library's fixed, exclusive chunk request. */
static ShowReadResult_TypeDef showControl_Read(void *context, uint32_t view, uint8_t show,
    ShowBankSide_TypeDef side, uint16_t offset, uint8_t *bytes)
{
    (void)context;
#ifdef NOR_SHOW_PROVISION
    if (!attached || !view || view != ShowProvision_GetView()) {
#else
    if (!attached || view != 1U) {
#endif
        showControl_Abort();
        return SHOW_READ_ERROR;
    }
    if (!pending) {
        uint32_t address;
        if (!ShowMap_GetReadAddress(show, side, offset, &address)
            || !W25Q64_PrepareRead(&frame, address, SHOW_BANK_CHUNK)) {
            return SHOW_READ_ERROR;
        }
        startedMs = tickMs;
    } else if (tickMs - startedMs >= SHOW_CONTROL_FRAME_MS) {
        showControl_Abort();
        return SHOW_READ_ERROR;
    }
    W25Q64Result_TypeDef result = NorSpi1_Transfer(&frame);
    pending = result == W25Q64_PENDING;
    if (pending) return SHOW_READ_PENDING;
    if (result != W25Q64_DONE) return SHOW_READ_ERROR;
    memcpy(bytes, frame.bytes + 4U, SHOW_BANK_CHUNK);
    return SHOW_READ_DONE;
}

bool XmupControl_ServiceBoard(uint32_t nowMs, bool serialReady)
{
    if (attached) {
        tickMs = nowMs;
        WS2812_Process(nowMs);
#ifdef W5500_HTTP
        /* Serial Next and boot selection can enter SWITCHING between passes.
         * Observe it before the player runs, even for a one-pass handoff. */
        if (ShowLibrary_GetStatus()->state == SHOW_LIBRARY_SWITCHING) {
            StripControl_Process(SHOW_LIBRARY_SWITCHING);
        }
#endif
        ShowLibrary_Process(nowMs);
        ShowLibraryState_TypeDef state = ShowLibrary_GetStatus()->state;
#ifdef W5500_HTTP
        StripControl_Process(state);
#endif
        if (state != SHOW_LIBRARY_SCANNING && state != SHOW_LIBRARY_VERIFYING) {
            showControl_Abort();
        }
    } else {
        ScenarioWs2812_ProcessPlayback(nowMs);
        if (loading && NorLoader_Process(nowMs, NorSpi1_Transfer)) {
            loading = false;
            ScenarioWs2812_SelectSource(NorLoader_GetImage());
        } else if (!loading && W25Q64_IsReady()) {
            static const ShowLibraryAdapter_TypeDef adapter = {
                .view = showControl_View, .read = showControl_Read,
                .outputErrors = showControl_OutputErrors
            };
            attached = ShowLibrary_Init(ScenarioWs2812_GetPlayer(), &adapter);
#ifdef W5500_HTTP
            if (attached) StripControl_Init(ShowLibrary_Select, ShowLibrary_PlayUpload);
#endif
        }
    }
#ifdef NATIVE_SHOW
    if (bootMist && attached) {
        const ShowLibraryStatus_TypeDef *library = ShowLibrary_GetStatus();
        /* Yield to any earlier serial or HTTP choice; otherwise retry until idle. */
        if (library->active.show != 0U || StripControl_IsPending()
            || StripControl_Select(STRIP_CONTROL_MIST_SHOW, 0U, 255U,
                                   STRIP_TEST_PIXELS, nowMs)) {
            bootMist = false;
        }
    }
    /* After the library above, which may have just requested a stop. */
    NativeShow_Process(nowMs, StripTest_IsActive());
#endif
#ifdef W5500_HTTP
    /* Both playback paths above service DMA. Never rewrite a frame still in use. */
    if (StripTest_IsActive()) {
        bool idle = WS2812_GetStatus() == WS2812_STATUS_IDLE;
        const RgbFramebuffer_TypeDef *test = StripTest_Process(nowMs, idle);
        if (test) (void)WS2812_StartFrame(test);
    }
#endif
    return (serialReady && XmupControl_Process(nowMs)) || NorSpi1_RequestPass(nowMs);
}

/** @brief Encode one little-endian 32-bit report field. */
static void showControl_Put32(uint8_t *out, uint32_t value)
{
    for (unsigned i = 0; i < 4U; ++i) out[i] = (uint8_t)(value >> (8U * i));
}

/** @brief Pack one side of the requested pair or the last started record. */
static void showControl_Record(uint8_t *out, const ShowBankRecord_TypeDef *record)
{
    out[0] = (uint8_t)record->state;
    out[1] = (uint8_t)record->side;
    out[2] = record->count;
    out[3] = (uint8_t)record->length;
    out[4] = (uint8_t)(record->length >> 8U);
    showControl_Put32(out + 5, record->generation);
    showControl_Put32(out + 9, record->imageCrc);
}

const uint8_t *ShowControl_GetReport(void)
{
    static uint8_t report[SHOW_CONTROL_STATUS_SIZE];
    const ShowLibraryStatus_TypeDef *status = ShowLibrary_GetStatus();
    report[0] = (uint8_t)status->state;
    report[1] = status->requested;
    report[2] = (uint8_t)status->choice;
    report[3] = status->entry;
    showControl_Record(report + 4, &status->banks[0]);
    showControl_Record(report + 17, &status->banks[1]);
    showControl_Record(report + 30, &status->active);
    report[30] = status->active.show;
    return report;
}
#endif /* NOR_LIBRARY_PROFILE */
