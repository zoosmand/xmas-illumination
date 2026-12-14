/*
 * W25Q64 SPI1 transport (read-only by default) for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_spi1.h"

#include <stddef.h>

#include "board_config.h"
#include "w25q64.h"
#ifdef NOR_UPDATE_PROFILE
#include "nor_loader.h"
#include "nor_upload.h"
#include <string.h>
#endif

#define NOR_CS_BIT (1UL << BOARD_NOR_CS_PIN)

#define NOR_SPI1_EXTRA_PASSES 16U

/* Per tick, not per frame: reinitializing after a fault must not refill it. */
static uint32_t budgetMs;
static uint8_t extraPasses;
static uint8_t offset;
static bool receiving;
static bool resetRequired;

/**
 * @brief Deselect before disabling SPI1. Reset the peripheral before reuse.
 * @retval W25Q64_IO_ERROR for the loader.
 */
static W25Q64Result_TypeDef norSpi1_Abort(void)
{
    BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
    SPI1->CR1 = 0U;
    resetRequired = true;
    return W25Q64_IO_ERROR;
}

bool NorSpi1_RequestPass(uint32_t nowMs)
{
    if (!receiving || resetRequired) {
        return false;
    }
    if (nowMs != budgetMs) {
        budgetMs = nowMs;
        extraPasses = 0U;
    }
    if (extraPasses >= NOR_SPI1_EXTRA_PASSES) {
        return false;
    }
    ++extraPasses;
    return true;
}

#ifdef NOR_UPDATE_PROFILE
static const W25Q64Frame_TypeDef *owner;
static uint8_t ownerLength;
static bool ownerUpdate;

#ifdef NOR_FIRST_INSTALL
bool NorSpi1_FirstInstall(void)
{
    return NorLoader_GetChoice() == SCENARIO_SLOT_FALLBACK && NorLoader_GetImage() == NULL;
}
#endif

/** @brief Independently enforce phase, inactive sector and exact installer ranges. */
static bool norSpi1_Allowed(const W25Q64Frame_TypeDef *frame)
{
    const uint8_t *p = frame->bytes;
    uint32_t length = frame->length;
    NorUploadPhase_TypeDef phase = NorUpload_GetPhase();
    if (phase == NOR_UPLOAD_LOCKED || phase == NOR_UPLOAD_STOPPING_PLAYER
        || !length || length > sizeof(frame->bytes)) {
        return false;
    }
    if (p[0] == 0x05U || p[0] == 0x35U) {
        return length == 2U;
    }
    if (p[0] == 0x9FU) {
        return length == 4U;
    }
    uint32_t address = 0U;
    if (length >= 4U) {
        address = ((uint32_t)p[1] << 16U) | ((uint32_t)p[2] << 8U) | p[3];
    }
    if (p[0] == 0x03U) {
        return length > 4U && address >= SCENARIO_SLOT_A_BASE
               && address <= W25Q64_CAPACITY - (length - 4U);
    }
    if (phase != NOR_UPLOAD_UPDATING) {
        return false;
    }
    ScenarioSlotChoice_TypeDef active = NorLoader_GetChoice();
    uint32_t target;
    if (active == SCENARIO_SLOT_A) {
        target = SCENARIO_SLOT_B_BASE;
    } else if (active == SCENARIO_SLOT_B) {
        target = SCENARIO_SLOT_A_BASE;
#ifdef NOR_FIRST_INSTALL
    } else if (NorSpi1_FirstInstall()) {
        target = SCENARIO_SLOT_A_BASE;
#endif
    } else {
        return false;
    }
    if (p[0] == 0x06U || p[0] == 0x04U) {
        return length == 1U;
    }
    if (p[0] == 0x20U) {
        return active != SCENARIO_SLOT_FALLBACK && length == 4U && address == target;
    }
    if (p[0] != 0x02U || length <= 4U || address < target) {
        return false;
    }
    uint32_t pos = address - target;
    if (pos == 0U) {
        return length == 4U + SCENARIO_SLOT_HEADER_SIZE && memcmp(p + 4, "XNOR", 4) == 0;
    }
    if (pos == SCENARIO_SLOT_COMMIT_OFFSET) {
        return length == 4U + SCENARIO_SLOT_COMMIT_SIZE
               && memcmp(p + 4, SCENARIO_SLOT_COMMIT_MAGIC, SCENARIO_SLOT_COMMIT_SIZE) == 0;
    }
    return length == 4U + W25Q64_CHUNK_SIZE && pos % W25Q64_CHUNK_SIZE == 0U
           && pos >= SCENARIO_SLOT_IMAGE_OFFSET && pos < SCENARIO_SLOT_COMMIT_OFFSET;
}

/** @brief Share the byte engine without extending the boot loader's allow-list. */
static W25Q64Result_TypeDef norSpi1_Service(W25Q64Frame_TypeDef *frame, bool update)
#else
W25Q64Result_TypeDef NorSpi1_Transfer(W25Q64Frame_TypeDef *frame)
#endif
{
    if (frame == NULL) {
        return norSpi1_Abort();
    }
    if (resetRequired) {
        NorSpi1_Init();
    }
    /* RX overwrites the command byte, so check only before asserting CS. */
#ifdef NOR_UPDATE_PROFILE
    if (!receiving && offset == 0U) {
        if (update && !norSpi1_Allowed(frame)) {
            return norSpi1_Abort();
        }
        owner = frame;
        ownerLength = frame->length;
        ownerUpdate = update;
    } else if (frame != owner || ownerUpdate != update || frame->length != ownerLength) {
        return norSpi1_Abort();
    }
#endif
    if (!receiving && offset == 0U
#ifdef NOR_UPDATE_PROFILE
        && !update
#endif
        && (frame->length > sizeof(frame->bytes)
            || !((frame->bytes[0] == 0x05U && frame->length == 2U)
                 || (frame->bytes[0] == 0x9FU && frame->length == 4U)
                 || (frame->bytes[0] == 0x03U && frame->length >= 5U)))) {
        return norSpi1_Abort();
    }
    const uint32_t status = SPI1->SR;
    if ((status & (SPI_SR_MODF | SPI_SR_OVR | SPI_SR_CRCERR)) != 0U) {
        return norSpi1_Abort();
    }
    if (receiving) {
        if ((status & SPI_SR_RXNE) == 0U) {
            return W25Q64_PENDING;
        }
        frame->bytes[offset++] = (uint8_t)SPI1->DR;
        receiving = false;
    }
    if ((status & SPI_SR_TXE) == 0U) {
        return W25Q64_PENDING;
    }
    if (offset == frame->length) {
        if ((status & SPI_SR_BSY) != 0U) {
            return W25Q64_PENDING;
        }
        BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
        offset = 0U;
        return W25Q64_DONE;
    }
    if (offset == 0U) {
        BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT << 16U;
    }
    SPI1->DR = frame->bytes[offset];
    receiving = true;
    return W25Q64_PENDING;
}

#ifdef NOR_UPDATE_PROFILE
W25Q64Result_TypeDef NorSpi1_Transfer(W25Q64Frame_TypeDef *frame)
{
    return norSpi1_Service(frame, false);
}

W25Q64Result_TypeDef NorSpi1_UpdateTransfer(W25Q64Frame_TypeDef *frame)
{
    return norSpi1_Service(frame, true);
}
#endif

void NorSpi1_Init(void)
{
    /* Board_Init has already driven PA4 HIGH. Do not disturb PA0..PA4. */
    BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
    RCC->APB2RSTR |= RCC_APB2RSTR_SPI1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_SPI1RST;
    /* PA5/PA7 alternate push-pull 10 MHz, PA6 floating input. */
    GPIOA->CRL = (GPIOA->CRL & 0x000FFFFFUL) | 0x94900000UL;
    /* Software NSS high, master, mode 0, MSB first, PCLK2 / 64. */
    SPI1->CR1 = SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_MSTR | SPI_CR1_BR_2 | SPI_CR1_BR_0;
    SPI1->CR1 |= SPI_CR1_SPE;
    offset = 0U;
    receiving = false;
    resetRequired = false;
}
