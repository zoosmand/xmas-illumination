/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ssd1315.h"
#ifdef W5500_HTTP
#include "ssd1315_bus.h"
#include "board_config.h"
#include "nor_loader.h"
#include "scenario_ws2812.h"
#include "show_library.h"
#include "strip_test.h"
#include "w5500_dhcp.h"
#include "w5500_probe.h"
#ifdef NATIVE_SHOW
#include "native_show.h"
#endif
#include <string.h>

#include "ssd1315_fonts.inc"

/* Adapted from stm32-f103-tmpl Periph/Src/ssd13xx.c. Use all 64 COMs,
 * page addressing, and enable the panel only after the first full paint. */
static const uint8_t setup[] = {
    0x00, 0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
    0xA1, 0xC0, 0xDA, 0x12, 0x81, 0x7F, 0xD9, 0x88, 0xDB, 0x20, 0xA4,
    0xA6, 0x20, 0x02
};
static const uint8_t enable[] = {0x00, 0xAF};
static uint8_t position[] = {0x00, 0xB0, 0x00, 0x10};
static uint8_t pixels[129];
static char lines[8][22];
static uint8_t dirty;
static uint8_t page;
static bool firstPaint;
static uint32_t sinceMs;
static uint32_t retryMs;
static enum { PANEL_WAIT, PANEL_SETUP, PANEL_SAMPLE, PANEL_NEXT_PAGE, PANEL_POSITION, PANEL_DATA, PANEL_ENABLE } stage;

/**
 * @brief Append a number as decimal digits without stdio.
 * @param out (char*) At least six writable bytes.
 * @param value (uint16_t) Number to format, such as a 256-pixel chain length.
 * @retval (char*) Address of the terminating zero.
 */
static char *ssd1315_Append(char *out, uint16_t value)
{
    uint16_t divisor = 1U;
    while (value / divisor >= 10U) divisor *= 10U;
    do {
        *out++ = (char)('0' + value / divisor % 10U);
        divisor /= 10U;
    } while (divisor);
    *out = '\0';
    return out;
}

/**
 * @brief Mark changed text for the next refresh. Page zero is at the bottom.
 * @param row (uint8_t) Page index, 0..7.
 * @param text (const char*) Printable ASCII, at most 21 characters or 10 large.
 */
static void ssd1315_SetLine(uint8_t row, const char *text)
{
    const size_t limit = (row == 2U || row == 3U) ? 10U : 21U;
    if (strlen(text) <= limit && strcmp(lines[row], text) != 0) {
        strcpy(lines[row], text);
        dirty |= 1U << row;
    }
}

/** @brief Snapshot cached task state only; no socket, storage or framebuffer reads. */
static void ssd1315_Sample(void)
{
    const uint8_t link = W5500Probe_GetLink();
    const uint8_t *address = W5500Dhcp_GetAddress();
    const ScenarioPlayer_TypeDef *player = ScenarioWs2812_GetPlayer();
    const ShowLibraryStatus_TypeDef *show = ShowLibrary_GetStatus();
    char text[22];
    ssd1315_SetLine(7, "Xmas Illumination");
    ssd1315_SetLine(6, !(link & 1U) ? "Ethernet: no link" :
        (link & 2U) ? ((link & 4U) ? "Ethernet: 100M FD" : "Ethernet: 100M HD") :
                      ((link & 4U) ? "Ethernet: 10M FD" : "Ethernet: 10M HD"));
    if (address && (link & 1U)) {
        char *end = text;
        for (unsigned i = 0; i < 4U; ++i) {
            if (i) *end++ = '.';
            end = ssd1315_Append(end, address[i]);
        }
        ssd1315_SetLine(5, text);
    } else {
        ssd1315_SetLine(5, (link & 1U) ? "DHCP pending" : "Offline");
    }
    strcpy(text, "LEDs: ");
    ssd1315_Append(text + 6, BOARD_WS2812_PIXEL_COUNT);
    ssd1315_SetLine(4, text);

    const char *state = "STARTING";
    switch (player->state) {
    case SCENARIO_PLAYER_STATE_RUNNING: state = "RUNNING"; break;
    case SCENARIO_PLAYER_STATE_STOPPED: state = "STOPPED"; break;
    case SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE:
    case SCENARIO_PLAYER_STATE_ERROR: state = "ERROR"; break;
    default: break;
    }
    if (StripTest_IsActive()) state = "LED TEST";
    ssd1315_SetLine(3, state);
    ssd1315_SetLine(2, state);

    uint8_t count = 0U;
    if (show->state == SHOW_LIBRARY_SWITCHING) {
        ssd1315_SetLine(1, "Switching");
#ifdef NATIVE_SHOW
    } else if (NativeShow_IsPlaying()) {
        /* Native show overlaying boot entry zero; one entry. */
        bool rainbow = NativeShow_IsPlayingEffect(NATIVE_SHOW_RAINBOW);
        ssd1315_SetLine(1, rainbow ? "Slow Rainbow 256" : "Smooth Mist 256");
        ssd1315_SetLine(0, rainbow ? "Show 10 (native)" : "Show 9 (native)");
        return;
#endif
    } else if (player->usingFallback) {
        ssd1315_SetLine(1, "Fallback");
    } else if (show->active.show) {
        strcpy(text, "Show ");
        ssd1315_Append(text + 5, show->active.show);
        ssd1315_SetLine(1, text);
        count = show->active.count;
    } else if (player->image) {
        /* Validated scenarios/mist.asm (20 pixels): packed length and header CRC. */
        static const uint8_t mistCrc[] = {0x10, 0x4A, 0xB4, 0x1D};
        const ScenarioImage_TypeDef *image = player->image;
        const char *label = image == NorLoader_GetImage() ? "Boot image" : "RAM upload";
        if (image->scenarioCount == 1U && player->scenarioIndex == 0U &&
            image->imageLength == 510U && image->bytes &&
            !memcmp(image->bytes + 12U, mistCrc, sizeof mistCrc)) {
            label = "Slow Smooth Mist";
        }
        ssd1315_SetLine(1, label);
        count = player->image->scenarioCount;
    } else {
        ssd1315_SetLine(1, "");
    }
    /* A valid zero-based index guarantees the one-based value fits in uint8_t. */
    if (player->scenarioIndex < count) {
        strcpy(text, "Scenario ");
        char *end = ssd1315_Append(text + 9, player->scenarioIndex + 1U);
        *end++ = '/';
        ssd1315_Append(end, count);
        ssd1315_SetLine(0, text);
    } else {
        ssd1315_SetLine(0, "");
    }
}

/** @brief Center one page in the sole DMA staging buffer, clearing old suffixes. */
static void ssd1315_Render(void)
{
    const bool large = page == 2U || page == 3U;
    const unsigned width = large ? 12U : 6U;
    const char *text = lines[page];
    unsigned x = 1U + (128U - width * strlen(text)) / 2U;
    memset(pixels, 0, sizeof(pixels));
    pixels[0] = 0x40;
    while (*text) {
        unsigned index = *text++ - ' ';
        for (unsigned column = 0; column < width; ++column) {
            pixels[x++] = large ? glyph10x14[index][2U * column + page - 2U]
                                : glyph5x7[index][column];
        }
    }
    position[1] = 0xB0U | page;
}

void SSD1315_Init(uint32_t nowMs)
{
    stage = PANEL_WAIT;
    sinceMs = nowMs;
    retryMs = 20U;
}

void SSD1315_Process(uint32_t nowMs)
{
    SSD1315BusResult_TypeDef result;
    switch (stage) {
    case PANEL_WAIT:
        if (nowMs - sinceMs >= retryMs) stage = PANEL_SETUP;
        return;
    case PANEL_SETUP:
        result = SSD1315Bus_Write(setup, sizeof(setup), nowMs);
        if (result == SSD1315_BUS_DONE) {
            firstPaint = true;
            dirty = 0xFFU;
            stage = PANEL_SAMPLE;
        }
        break;
    case PANEL_SAMPLE:
        if (!firstPaint && nowMs - sinceMs < 500U) return;
        sinceMs = nowMs;
        ssd1315_Sample();
        stage = PANEL_NEXT_PAGE;
        return;
    case PANEL_NEXT_PAGE:
        if (!dirty) {
            stage = firstPaint ? PANEL_ENABLE : PANEL_SAMPLE;
        } else {
            page = 0;
            while (!(dirty & (1U << page))) ++page; /* Nonzero eight-bit mask. */
            ssd1315_Render();
            stage = PANEL_POSITION;
        }
        return;
    case PANEL_POSITION:
        result = SSD1315Bus_Write(position, sizeof(position), nowMs);
        if (result == SSD1315_BUS_DONE) stage = PANEL_DATA;
        break;
    case PANEL_DATA:
        result = SSD1315Bus_Write(pixels, sizeof(pixels), nowMs);
        if (result == SSD1315_BUS_DONE) {
            dirty &= ~(1U << page);
            stage = PANEL_NEXT_PAGE;
        }
        break;
    case PANEL_ENABLE:
        result = SSD1315Bus_Write(enable, sizeof(enable), nowMs);
        if (result == SSD1315_BUS_DONE) {
            firstPaint = false;
            stage = PANEL_SAMPLE;
        }
        break;
    default:
        return;
    }
    if (result == SSD1315_BUS_ERROR) {
        stage = PANEL_WAIT;
        sinceMs = nowMs;
        retryMs = 5000U;
    }
}
#endif
