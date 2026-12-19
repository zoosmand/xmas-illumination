/*
 * W25Q64 SPI1 transport (read-only by default) for STM32F103RET6.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nor_spi1.h"

#include <stddef.h>

#include "board_config.h"
#include "w25q64.h"
#ifdef NOR_SHOW_PROVISION
#include <string.h>
#include "show_plan.h"
#include "show_provision.h"
static W25Q64Frame_TypeDef privateFrame;
static bool showPending;
static bool showLocked;
#endif
#ifdef NOR_UPDATE_PROFILE
#include "nor_loader.h"
#include "nor_upload.h"
#ifdef NOR_REPAIR_PROFILE
#include "nor_repair.h"
#endif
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

#ifdef NOR_REPAIR_PROFILE
/* SPI resets and uncertain transfers must never replenish a consumed grant. */
static uint64_t lastEnableSession;
static uint32_t armedTarget;
static bool welVerified;
static bool bound;
static uint64_t ownerSession;
static uint8_t ownerPrefix[4];

/** @brief Require both the rechecked target and the live loader's opposite slot. */
static bool norSpi1_RepairTarget(uint32_t address)
{
    ScenarioSlotChoice_TypeDef active = NorLoader_GetChoice();
    return address == NorRepair_EraseTarget()
           && ((active == SCENARIO_SLOT_A && address == SCENARIO_SLOT_B_BASE)
               || (active == SCENARIO_SLOT_B && address == SCENARIO_SLOT_A_BASE));
}

/** @brief Consume permission on submission, never on a potentially lost completion. */
static bool norSpi1_RepairMutation(uint8_t op, uint32_t address, uint32_t length)
{
    if (op == 0x04U) {
        return length == 1U && NorRepair_IsCleaningUp();
    }
    uint32_t target = NorRepair_EraseTarget();
    if (!norSpi1_RepairTarget(target)) {
        return false;
    }
    if (op == 0x06U && length == 1U && lastEnableSession != ownerSession) {
        lastEnableSession = ownerSession;
        armedTarget = target;
        welVerified = false;
        return true;
    }
    if (op == 0x20U && length == 4U && welVerified && lastEnableSession == ownerSession
        && address == target && address == armedTarget) {
        armedTarget = 0U;
        return true;
    }
    return false;
}

/** @brief Guard pending command bytes before SPI RX overwrites them in place. */
static bool norSpi1_RepairContinuation(const W25Q64Frame_TypeDef *frame)
{
    if (ownerSession != NorUpload_RepairSession()) {
        return false;
    }
    for (unsigned int i = offset; i < frame->length && i < sizeof(ownerPrefix); ++i) {
        if (frame->bytes[i] != ownerPrefix[i]) {
            return false;
        }
    }
    if (!ownerSession) {
        return true;
    }
    NorUploadPhase_TypeDef phase = NorUpload_GetPhase();
    if (phase == NOR_UPLOAD_STOPPING_PLAYER || phase == NOR_UPLOAD_LOCKED) {
        return false;
    }
    if (ownerPrefix[0] == 0x06U) {
        return phase == NOR_UPLOAD_UPDATING && norSpi1_RepairTarget(armedTarget);
    }
    if (ownerPrefix[0] == 0x20U) {
        uint32_t address = ((uint32_t)ownerPrefix[1] << 16U)
                           | ((uint32_t)ownerPrefix[2] << 8U) | ownerPrefix[3];
        return phase == NOR_UPLOAD_UPDATING && norSpi1_RepairTarget(address);
    }
    return ownerPrefix[0] != 0x04U || (phase == NOR_UPLOAD_UPDATING && NorRepair_IsCleaningUp());
}
#endif

/**
 * @brief Deselect before disabling SPI1. Reset the peripheral before reuse.
 * @retval W25Q64_IO_ERROR for the loader.
 */
static W25Q64Result_TypeDef norSpi1_Abort(void)
{
    BOARD_NOR_CS_GPIO->BSRR = NOR_CS_BIT;
    SPI1->CR1 = 0U;
    resetRequired = true;
#ifdef NOR_REPAIR_PROFILE
    bound = false;
    armedTarget = 0U;
#endif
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
#ifdef NOR_REPAIR_PROFILE
    if (ownerSession) {
        return norSpi1_RepairMutation(p[0], address, length);
    }
#endif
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
#elif defined(NOR_SHOW_PROVISION)
/** @brief Only the private copy can bypass the boot read allow-list. */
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
#ifdef NOR_REPAIR_PROFILE
    if (!bound) {
        ownerSession = NorUpload_RepairSession();
        if (!update && ownerSession) {
            return norSpi1_Abort();
        }
#else
    if (!receiving && offset == 0U) {
#endif
        if (update && !norSpi1_Allowed(frame)) {
            return norSpi1_Abort();
        }
        owner = frame;
        ownerLength = frame->length;
        ownerUpdate = update;
#ifdef NOR_REPAIR_PROFILE
        bound = true;
        memcpy(ownerPrefix, frame->bytes,
               ownerLength < sizeof(ownerPrefix) ? ownerLength : sizeof(ownerPrefix));
#endif
    } else if (frame != owner || ownerUpdate != update || frame->length != ownerLength
#ifdef NOR_REPAIR_PROFILE
               || !norSpi1_RepairContinuation(frame)
#endif
    ) {
        return norSpi1_Abort();
    }
#endif
    if (!receiving && offset == 0U
#if defined(NOR_UPDATE_PROFILE) || defined(NOR_SHOW_PROVISION)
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
#ifdef NOR_REPAIR_PROFILE
        if (ownerSession && armedTarget && ownerPrefix[0] == 0x05U) {
            /* Observe the completed SR1 reply ourselves: WEL set, BP and BUSY clear. */
            welVerified = (frame->bytes[1] & 0x1FU) == 0x02U;
        }
        bound = false;
#endif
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

#ifdef NOR_SHOW_PROVISION
_Static_assert(sizeof(showPlan) == 34U * 32U + 4U, "fixed 8A program sequence");

W25Q64Result_TypeDef NorSpi1_Transfer(W25Q64Frame_TypeDef *frame)
{
    if (showPending || ShowProvision_GetFrame()) {
        showLocked = true;
        showPending = false;
        return norSpi1_Abort();
    }
    return norSpi1_Service(frame, false);
}

bool NorSpi1_MatchesPlan(unsigned position, const uint8_t *bytes)
{
    if (!bytes || position >= 4096U || position % 32U) return false;
    if (position < 1056U) return memcmp(bytes, showPlan + position, 32U) == 0;
    for (unsigned i = 0; i < 32U; ++i) {
        if (bytes[i] != 255U) return false;
    }
    return true;
}

/** @brief Independently consume one WREN and observed WEL per exact program slot. */
static bool norSpi1_ShowAllowed(const W25Q64Frame_TypeDef *frame, bool *enabled, bool wel)
{
    static unsigned slot;
    const uint8_t *p = frame->bytes;
    unsigned length = frame->length;
    if (p[0] == 5U) return length == 2U;
    if (*enabled && p[0] != 2U) return false;
    if (p[0] == 0x35U) return length == 2U;
    if (p[0] == 0x9fU) return length == 4U;
    if (p[0] == 6U && length == 1U && slot < 35U
        && (slot != 34U || ShowProvision_CanCommit())) {
        *enabled = true;
        return true;
    }
    uint32_t address = ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    if (p[0] == 3U) {
        return length == 36U && address >= 0x79c000U && address < 0x7a0000U
               && address % 32U == 0U;
    }
    if (p[0] != 2U || !*enabled || !wel || slot >= 35U) return false;
    unsigned size = slot == 34U ? 4U : 32U;
    uint32_t expected = slot < 33U ? 0x79c000U + slot * 32U
                       : slot == 33U ? 0x79d000U : 0x79d100U;
    if (address != expected || length != size + 4U
        || (slot == 34U && !ShowProvision_CanCommit())
        || memcmp(p + 4, showPlan + slot * 32U, size)) return false;
    *enabled = false;
    ++slot;
    return true;
}

W25Q64Result_TypeDef NorSpi1_ShowTransfer(void)
{
    static bool enabled, wel, status;
    W25Q64Frame_TypeDef *frame = ShowProvision_GetFrame();
    if (showLocked || !frame || (!showPending && (receiving || offset
        || !norSpi1_ShowAllowed(frame, &enabled, wel)))) {
        showLocked = true;
        return norSpi1_Abort();
    }
    if (!showPending) {
        privateFrame = *frame;
        status = frame->bytes[0] == 5U;
        wel = false;
    }
    W25Q64Result_TypeDef result = norSpi1_Service(&privateFrame, true);
    showPending = result == W25Q64_PENDING;
    if (result == W25Q64_DONE) {
        *frame = privateFrame;
        wel = enabled && status && (frame->bytes[1] & 0x1fU) == 2U;
    } else if (!showPending) {
        showLocked = true;
    }
    return result;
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
#ifdef NOR_REPAIR_PROFILE
    bound = false;
    armedTarget = 0U;
#endif
}
