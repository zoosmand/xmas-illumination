/*
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <assert.h>
#include <stdio.h>
#include "../Core/Src/ssd1315.c"
#include "../Core/Src/ssd1315_bus.c"

static ScenarioPlayer_TypeDef player;
static ScenarioImage_TypeDef boot;
static ShowLibraryStatus_TypeDef show;
static const uint8_t ip[] = {192, 168, 100, 255};
static uint8_t link;
static uint32_t now;
static unsigned pages;

uint8_t W5500Probe_GetLink(void) { return link; }
const uint8_t *W5500Dhcp_GetAddress(void) { return link ? ip : NULL; }
ScenarioPlayer_TypeDef *ScenarioWs2812_GetPlayer(void) { return &player; }
const ShowLibraryStatus_TypeDef *ShowLibrary_GetStatus(void) { return &show; }
const ScenarioImage_TypeDef *NorLoader_GetImage(void) { return &boot; }
bool StripTest_IsActive(void) { return false; }

/** @brief Step one refresh, including DMA completion before the final ACK. */
static void test_Refresh(void)
{
    pages = 0;
    for (unsigned step = 0; step < 200; ++step) {
        SSD1315_Process(now++);
        bus.SR1 = 0;
        dma.ISR = 0;
        if (phase == BUS_START) {
            bus.CR1 &= ~I2C_CR1_START;
            bus.SR1 = I2C_SR1_SB;
        } else if (phase == BUS_ADDRESS) {
            assert(bus.DR == 0x78U);
            bus.SR1 = I2C_SR1_ADDR;
        } else if (phase == BUS_DATA) {
            assert(channel.CCR & DMA_CCR_EN);
            if (stage == PANEL_DATA) {
                assert(channel.CNDTR == 129 && pixels[0] == 0x40);
                assert(position[1] == (0xB0U | page));
                pages |= 1U << page;
            }
            dma.ISR = DMA_ISR_TCIF6;
            SSD1315_Process(now++);
            assert(phase == BUS_DATA);
            bus.SR1 = I2C_SR1_BTF;
        } else if (phase == BUS_STOP) {
            assert(!(channel.CCR & DMA_CCR_EN));
            assert(bus.CR1 & I2C_CR1_STOP);
            bus.CR1 &= ~I2C_CR1_STOP;
        }
        if (stage == PANEL_SAMPLE && !firstPaint) return;
    }
    assert(0 && "refresh stalled");
}

/** @brief Exercise wrap, NACK, reconnect, page selection, text and bus faults. */
int main(void)
{
    now = UINT32_MAX - 10U;
    SSD1315_Init(now);
    SSD1315_Process(now + 19U);
    assert(stage == PANEL_WAIT);
    now += 20U;
    SSD1315_Process(now++);
    SSD1315_Process(now++);
    assert(phase == BUS_START && bus.CCR == 180U && bus.TRISE == 37U);
    bus.SR1 = I2C_SR1_SB;
    SSD1315_Process(now++);
    bus.SR1 = I2C_SR1_AF;
    SSD1315_Process(now);
    assert(stage == PANEL_WAIT && phase == BUS_OFF);
    bus.SR1 = 0;
    SSD1315_Process(now + 4999U);
    assert(stage == PANEL_WAIT);
    now += 5000U;
    player.state = SCENARIO_PLAYER_STATE_RUNNING;
    player.usingFallback = true;
    test_Refresh();
    assert(pages == 255U && !strcmp(lines[5], "Offline"));
    assert(!strcmp(lines[1], "Fallback"));
    now += 500U;
    test_Refresh();
    assert(!pages);
    link = 7U;
    now += 500U;
    test_Refresh();
    assert(pages == 0x60U && !strcmp(lines[5], "192.168.100.255"));
    assert(!strcmp(lines[6], "Ethernet: 100M FD"));
    player.usingFallback = false;
    uint8_t bytes[510] = {[12] = 0x10, 0x4A, 0xB4, 0x1D};
    boot.bytes = bytes;
    boot.imageLength = sizeof bytes;
    boot.scenarioCount = 1U;
    player.image = &boot;
    now += 500U;
    test_Refresh();
    assert(!strcmp(lines[1], "Slow Smooth Mist") && !strcmp(lines[0], "Scenario 1/1"));
    assert(!strcmp(lines[5], "192.168.100.255"));
    bytes[12] ^= 1U;
    now += 500U;
    test_Refresh();
    assert(pages == 2U && !strcmp(lines[1], "Boot image"));
    player.state = SCENARIO_PLAYER_STATE_STOPPED;
    player.scenarioIndex = 5U;
    show.active.show = 8U;
    show.active.count = 6U;
    now += 500U;
    test_Refresh();
    assert(pages == 0x0FU && !strcmp(lines[1], "Show 8"));
    assert(!strcmp(lines[0], "Scenario 6/6"));
    for (page = 2; page <= 3; ++page) {
        ssd1315_Render();
        for (unsigned i = 0; i < 12; ++i)
            assert(pixels[23 + i] == glyph10x14['S' - ' '][2 * i + page - 2]);
    }
    player.scenarioIndex = UINT8_MAX;
    now += 500U;
    test_Refresh();
    assert(pages == 1U && !lines[0][0]);
    assert(ssd1315AbortCount == 1U && !ssd1315TimeoutCount); /* Initial NACK. */
    bus.SR2 = I2C_SR2_BUSY;
    assert(SSD1315Bus_Write(enable, 2, now) == SSD1315_BUS_ERROR);
    bus.SR2 = 0;
    assert(SSD1315Bus_Write(enable, 2, UINT32_MAX - 20U) == SSD1315_BUS_PENDING);
    assert(SSD1315Bus_Write(enable, 2, 19U) == SSD1315_BUS_ERROR);
    assert(phase == BUS_OFF && !channel.CCR);
    assert(SSD1315Bus_Write(enable, 2, 20U) == SSD1315_BUS_PENDING);
    bus.SR1 = I2C_SR1_SB;
    assert(SSD1315Bus_Write(enable, 2, 21U) == SSD1315_BUS_PENDING);
    bus.SR1 = I2C_SR1_ADDR;
    assert(SSD1315Bus_Write(enable, 2, 22U) == SSD1315_BUS_PENDING);
    assert(channel.CCR & DMA_CCR_EN);
    dma.ISR = DMA_ISR_TEIF6;
    assert(SSD1315Bus_Write(enable, 2, 23U) == SSD1315_BUS_ERROR);
    assert(phase == BUS_OFF && !channel.CCR);
    assert(ssd1315AbortCount == 4U && ssd1315TimeoutCount == 1U);

    /* A page stalls with DMA enabled. The deadline runs from START, not ADDR. */
    dma.ISR = 0;
    dma.IFCR = 0;
    bus.SR1 = 0;
    assert(SSD1315Bus_Write(pixels, sizeof(pixels), 100U) == SSD1315_BUS_PENDING);
    bus.SR1 = I2C_SR1_SB;
    assert(SSD1315Bus_Write(pixels, sizeof(pixels), 101U) == SSD1315_BUS_PENDING);
    bus.SR1 = I2C_SR1_ADDR;
    assert(SSD1315Bus_Write(pixels, sizeof(pixels), 102U) == SSD1315_BUS_PENDING);
    bus.SR1 = 0;
    assert(SSD1315Bus_Write(pixels, sizeof(pixels), 139U) == SSD1315_BUS_PENDING);
    assert(phase == BUS_DATA && (channel.CCR & DMA_CCR_EN));
    assert(channel.CNDTR == sizeof(pixels) && !dma.IFCR);
    assert(SSD1315Bus_Write(pixels, sizeof(pixels), 140U) == SSD1315_BUS_ERROR);
    assert(phase == BUS_OFF && !channel.CCR && dma.IFCR == DMA_IFCR_CGIF6);
    assert(ssd1315AbortCount == 5U && ssd1315TimeoutCount == 2U);
    puts("SSD1315 passed");
    return 0;
}
