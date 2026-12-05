/*
 * STM32F1 I2C1 polling transport.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "i2c1.h"
#include "board_config.h"
#include "stm32f1xx.h"

#define I2C1_STATUS_FLAGS (I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_AF | I2C_SR1_OVR)

static uint32_t i2c1_TimeoutIterations;
static uint32_t i2c1_PeripheralClockHz;

static bool i2c1_WaitSr1(uint32_t mask, bool set)
{
    uint32_t remaining = i2c1_TimeoutIterations;
    while (remaining-- != 0U) {
        uint32_t status = I2C1->SR1;
        if ((status & I2C1_STATUS_FLAGS) != 0U) {
            return false;
        }
        if (((status & mask) != 0U) == set) {
            return true;
        }
    }
    return false;
}

static bool i2c1_WaitBusIdle(void)
{
    uint32_t remaining = i2c1_TimeoutIterations;
    while (remaining-- != 0U) {
        if ((I2C1->SR2 & I2C_SR2_BUSY) == 0U) {
            return true;
        }
    }
    return false;
}

static StorageStatus_TypeDef i2c1_Status(void)
{
    uint32_t status = I2C1->SR1;
    if ((status & (I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_OVR)) != 0U) {
        I2C1->SR1 &= ~(I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_OVR);
        return STORAGE_STATUS_IO_ERROR;
    }
    if ((status & I2C_SR1_AF) != 0U) {
        I2C1->SR1 &= ~I2C_SR1_AF;
        return STORAGE_STATUS_IO_ERROR;
    }
    return STORAGE_STATUS_OK;
}

static void i2c1_Stop(void)
{
    I2C1->CR1 |= I2C_CR1_STOP;
    I2C1->CR1 |= I2C_CR1_ACK;
}

static StorageStatus_TypeDef i2c1_Start(uint8_t deviceAddress, bool read)
{
    if (!i2c1_WaitBusIdle()) {
        return STORAGE_STATUS_TIMEOUT;
    }
    I2C1->CR1 |= I2C_CR1_START;
    if (!i2c1_WaitSr1(I2C_SR1_SB, true)) {
        return STORAGE_STATUS_TIMEOUT;
    }
    I2C1->DR = (uint8_t)((deviceAddress << 1U) | (read ? 1U : 0U));
    if (!i2c1_WaitSr1(I2C_SR1_ADDR, true)) {
        StorageStatus_TypeDef status = i2c1_Status();
        i2c1_Stop();
        return status == STORAGE_STATUS_OK ? STORAGE_STATUS_TIMEOUT : status;
    }
    return STORAGE_STATUS_OK;
}

static void i2c1_ClearAddress(void)
{
    (void)I2C1->SR1;
    (void)I2C1->SR2;
}

void I2C1_Init(const I2C1_ConfigTypeDef *config)
{
    i2c1_TimeoutIterations = config == 0U || config->timeoutIterations == 0U
        ? 100000U : config->timeoutIterations;
    i2c1_PeripheralClockHz = config == 0U || config->peripheralClockHz == 0U
        ? 8000000U : config->peripheralClockHz;
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;

    BOARD_I2C1_SCL_GPIO->CRL &= ~(0xFUL << (BOARD_I2C1_SCL_PIN * 4U));
    BOARD_I2C1_SDA_GPIO->CRL &= ~(0xFUL << (BOARD_I2C1_SDA_PIN * 4U));
    BOARD_I2C1_SCL_GPIO->CRL |= 0xFUL << (BOARD_I2C1_SCL_PIN * 4U);
    BOARD_I2C1_SDA_GPIO->CRL |= 0xFUL << (BOARD_I2C1_SDA_PIN * 4U);

    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0U;
    I2C1->CR2 = (i2c1_PeripheralClockHz / 1000000U) & I2C_CR2_FREQ;
    I2C1->CCR = (i2c1_PeripheralClockHz / (2U * 100000U));
    I2C1->TRISE = (i2c1_PeripheralClockHz / 1000000U) + 1U;
    I2C1->CR1 = I2C_CR1_PE;
}

StorageStatus_TypeDef I2C1_PollAddress(uint8_t deviceAddress, uint32_t timeoutIterations)
{
    uint32_t remaining = timeoutIterations;

    while (remaining-- != 0U) {
        StorageStatus_TypeDef status = i2c1_Start(deviceAddress, false);
        if (status == STORAGE_STATUS_OK) {
            i2c1_ClearAddress();
            i2c1_Stop();
            return STORAGE_STATUS_OK;
        }
        i2c1_Stop();
    }
    return STORAGE_STATUS_TIMEOUT;
}

StorageStatus_TypeDef I2C1_MemoryRead(uint8_t deviceAddress, uint16_t memoryAddress,
                                       uint8_t *data, uint16_t length)
{
    StorageStatus_TypeDef status;
    if (data == 0U || length == 0U) {
        return STORAGE_STATUS_INVALID_ARGUMENT;
    }
    status = i2c1_Start(deviceAddress, false);
    if (status != STORAGE_STATUS_OK) {
        return status;
    }
    I2C1->DR = (uint8_t)memoryAddress;
    if (!i2c1_WaitSr1(I2C_SR1_TXE, true)) {
        status = i2c1_Status();
        i2c1_Stop();
        return status == STORAGE_STATUS_OK ? STORAGE_STATUS_TIMEOUT : status;
    }
    I2C1->CR1 |= I2C_CR1_START;
    if (!i2c1_WaitSr1(I2C_SR1_SB, true)) {
        i2c1_Stop();
        return STORAGE_STATUS_TIMEOUT;
    }
    I2C1->DR = (uint8_t)((deviceAddress << 1U) | 1U);
    if (!i2c1_WaitSr1(I2C_SR1_ADDR, true)) {
        status = i2c1_Status();
        i2c1_Stop();
        return status == STORAGE_STATUS_OK ? STORAGE_STATUS_TIMEOUT : status;
    }

    if (length == 1U) {
        I2C1->CR1 &= ~I2C_CR1_ACK;
        i2c1_ClearAddress();
        I2C1->CR1 |= I2C_CR1_STOP;
        if (!i2c1_WaitSr1(I2C_SR1_RXNE, true)) {
            I2C1->CR1 |= I2C_CR1_ACK;
            return STORAGE_STATUS_TIMEOUT;
        }
        *data = (uint8_t)I2C1->DR;
    } else if (length == 2U) {
        I2C1->CR1 |= I2C_CR1_POS;
        I2C1->CR1 &= ~I2C_CR1_ACK;
        i2c1_ClearAddress();
        if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
            I2C1->CR1 &= ~I2C_CR1_POS;
            i2c1_Stop();
            return STORAGE_STATUS_TIMEOUT;
        }
        I2C1->CR1 |= I2C_CR1_STOP;
        *data++ = (uint8_t)I2C1->DR;
        *data = (uint8_t)I2C1->DR;
        I2C1->CR1 &= ~I2C_CR1_POS;
    } else {
        I2C1->CR1 |= I2C_CR1_ACK;
        i2c1_ClearAddress();
        while (length > 3U) {
            if (!i2c1_WaitSr1(I2C_SR1_RXNE, true)) {
                i2c1_Stop();
                return STORAGE_STATUS_TIMEOUT;
            }
            *data++ = (uint8_t)I2C1->DR;
            --length;
        }
        if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
            i2c1_Stop();
            return STORAGE_STATUS_TIMEOUT;
        }
        I2C1->CR1 &= ~I2C_CR1_ACK;
        *data++ = (uint8_t)I2C1->DR;
        I2C1->CR1 |= I2C_CR1_STOP;
        *data++ = (uint8_t)I2C1->DR;
        if (!i2c1_WaitSr1(I2C_SR1_RXNE, true)) {
            return STORAGE_STATUS_TIMEOUT;
        }
        *data = (uint8_t)I2C1->DR;
    }
    I2C1->CR1 |= I2C_CR1_ACK;
    return STORAGE_STATUS_OK;
}

StorageStatus_TypeDef I2C1_MemoryWrite(uint8_t deviceAddress, uint16_t memoryAddress,
                                        const uint8_t *data, uint16_t length)
{
    StorageStatus_TypeDef status;
    if (data == 0U || length == 0U) {
        return STORAGE_STATUS_INVALID_ARGUMENT;
    }
    status = i2c1_Start(deviceAddress, false);
    if (status != STORAGE_STATUS_OK) {
        return status;
    }
    I2C1->DR = (uint8_t)memoryAddress;
    if (!i2c1_WaitSr1(I2C_SR1_TXE, true)) {
        status = i2c1_Status();
        i2c1_Stop();
        return status == STORAGE_STATUS_OK ? STORAGE_STATUS_TIMEOUT : status;
    }
    while (length-- != 0U) {
        I2C1->DR = *data++;
        if (!i2c1_WaitSr1(I2C_SR1_TXE, true)) {
            status = i2c1_Status();
            i2c1_Stop();
            return status == STORAGE_STATUS_OK ? STORAGE_STATUS_TIMEOUT : status;
        }
    }
    if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
        status = i2c1_Status();
        i2c1_Stop();
        return status == STORAGE_STATUS_OK ? STORAGE_STATUS_TIMEOUT : status;
    }
    i2c1_Stop();
    return STORAGE_STATUS_OK;
}
