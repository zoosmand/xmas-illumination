/*
 * STM32F1 I2C1 polling transport.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "i2c1.h"
#include "board_config.h"
#include "stm32f1xx.h"

static uint32_t i2c1_Timeout;

static bool i2c1_Wait(uint32_t mask, bool set)
{
    while (i2c1_Timeout-- != 0U) {
        bool isSet = (I2C1->SR1 & mask) != 0U;
        if (isSet == set) {
            return true;
        }
    }
    return false;
}

static StorageStatus_TypeDef i2c1_Start(uint8_t address, bool read)
{
    I2C1->CR1 |= I2C_CR1_START;
    if (!i2c1_Wait(I2C_SR1_SB, true)) {
        return STORAGE_STATUS_TIMEOUT;
    }
    I2C1->DR = (uint8_t)((address << 1U) | (read ? 1U : 0U));
    if (!i2c1_Wait(I2C_SR1_ADDR, true)) {
        return STORAGE_STATUS_IO_ERROR;
    }
    (void)I2C1->SR2;
    return STORAGE_STATUS_OK;
}

void I2c1_Init(const I2c1_ConfigTypeDef *config)
{
    i2c1_Timeout = config == 0U || config->timeoutIterations == 0U
        ? 100000U : config->timeoutIterations;
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;

    BOARD_I2C1_SCL_GPIO->CRL &= ~(0xFUL << (BOARD_I2C1_SCL_PIN * 4U));
    BOARD_I2C1_SDA_GPIO->CRL &= ~(0xFUL << (BOARD_I2C1_SDA_PIN * 4U));
    BOARD_I2C1_SCL_GPIO->CRL |= 0xFUL << (BOARD_I2C1_SCL_PIN * 4U);
    BOARD_I2C1_SDA_GPIO->CRL |= 0xFUL << (BOARD_I2C1_SDA_PIN * 4U);

    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0U;
    I2C1->CR2 = 36U;
    I2C1->CCR = 180U;
    I2C1->TRISE = 37U;
    I2C1->CR1 = I2C_CR1_PE;
}

StorageStatus_TypeDef I2c1_EepromRead(uint8_t deviceAddress, uint16_t memoryAddress,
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
    if (!i2c1_Wait(I2C_SR1_TXE, true)) {
        I2C1->CR1 |= I2C_CR1_STOP;
        return STORAGE_STATUS_TIMEOUT;
    }
    status = i2c1_Start(deviceAddress, true);
    if (status != STORAGE_STATUS_OK) {
        I2C1->CR1 |= I2C_CR1_STOP;
        return status;
    }
    while (length-- != 0U) {
        if (length == 0U) {
            I2C1->CR1 &= ~I2C_CR1_ACK;
        } else {
            I2C1->CR1 |= I2C_CR1_ACK;
        }
        if (!i2c1_Wait(I2C_SR1_RXNE, true)) {
            I2C1->CR1 |= I2C_CR1_STOP;
            return STORAGE_STATUS_TIMEOUT;
        }
        *data++ = (uint8_t)I2C1->DR;
    }
    I2C1->CR1 |= I2C_CR1_STOP;
    I2C1->CR1 |= I2C_CR1_ACK;
    return STORAGE_STATUS_OK;
}

StorageStatus_TypeDef I2c1_EepromWrite(uint8_t deviceAddress, uint16_t memoryAddress,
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
    if (!i2c1_Wait(I2C_SR1_TXE, true)) {
        I2C1->CR1 |= I2C_CR1_STOP;
        return STORAGE_STATUS_TIMEOUT;
    }
    while (length-- != 0U) {
        I2C1->DR = *data++;
        if (!i2c1_Wait(I2C_SR1_TXE, true)) {
            I2C1->CR1 |= I2C_CR1_STOP;
            return STORAGE_STATUS_TIMEOUT;
        }
    }
    I2C1->CR1 |= I2C_CR1_STOP;
    return STORAGE_STATUS_OK;
}
