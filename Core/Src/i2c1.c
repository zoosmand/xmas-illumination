/*
 * STM32F1 I2C1 polling transport.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "i2c1.h"
#include "board_config.h"
#include "stm32f1xx.h"
#include "system_clock.h"

#define I2C1_STATUS_FLAGS                (I2C_SR1_BERR | I2C_SR1_ARLO \
                                          | I2C_SR1_AF | I2C_SR1_OVR)
#define I2C1_ERROR_FLAGS                 (I2C_SR1_BERR | I2C_SR1_ARLO \
                                          | I2C_SR1_OVR)
#define I2C1_BUS_RECOVERY_CLOCKS         9U
#define I2C1_BUS_RECOVERY_DELAY_ITERATIONS 128U

static uint32_t i2c1_TimeoutIterations;
static uint32_t i2c1_PeripheralClockHz;

_Static_assert(BOARD_I2C1_SCL_PIN < 8U, "I2C1 SCL must use GPIO CRL");
_Static_assert(BOARD_I2C1_SDA_PIN < 8U, "I2C1 SDA must use GPIO CRL");

/**
 * @brief Configure I2C1 registers after reset or transfer recovery.
 */
static void i2c1_ConfigurePeripheral(void)
{
    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0U;
    I2C1->CR2 = (i2c1_PeripheralClockHz / 1000000U) & I2C_CR2_FREQ;
    I2C1->OAR1 = 1UL << 14U;
    I2C1->CCR = i2c1_PeripheralClockHz / (2U * 100000U);
    I2C1->TRISE = (i2c1_PeripheralClockHz / 1000000U) + 1U;
    I2C1->CR1 = I2C_CR1_PE | I2C_CR1_ACK;
}

/**
 * @brief Check whether the external open-drain bus is released high.
 * @retval (bool) true when both SCL and SDA sample high.
 */
static bool i2c1_AreLinesReleased(void)
{
    uint32_t sclMask = 1UL << BOARD_I2C1_SCL_PIN;
    uint32_t sdaMask = 1UL << BOARD_I2C1_SDA_PIN;

    return (BOARD_I2C1_SCL_GPIO->IDR & sclMask) != 0U
        && (BOARD_I2C1_SDA_GPIO->IDR & sdaMask) != 0U;
}

/**
 * @brief Provide a short bounded delay for GPIO bus-recovery edges.
 */
static void i2c1_BusRecoveryDelay(void)
{
    uint32_t remaining = I2C1_BUS_RECOVERY_DELAY_ITERATIONS;

    while (remaining != 0U) {
        __NOP();
        --remaining;
    }
}

/**
 * @brief Drive or release one GPIO open-drain bus line.
 * @param gpio (GPIO_TypeDef*) GPIO port containing the line.
 * @param pin (uint32_t) GPIO pin number, 0 through 7.
 * @param high (bool) true to release the line, false to drive it low.
 */
static void i2c1_SetLine(GPIO_TypeDef *gpio, uint32_t pin, bool high)
{
    if (high) {
        gpio->BSRR = 1UL << pin;
    } else {
        gpio->BRR = 1UL << pin;
    }
    i2c1_BusRecoveryDelay();
}

/**
 * @brief Configure SCL and SDA as general-purpose open-drain outputs.
 */
static void i2c1_ConfigurePinsForRecovery(void)
{
    uint32_t sclShift = BOARD_I2C1_SCL_PIN * 4U;
    uint32_t sdaShift = BOARD_I2C1_SDA_PIN * 4U;

    BOARD_I2C1_SCL_GPIO->BSRR = 1UL << BOARD_I2C1_SCL_PIN;
    BOARD_I2C1_SDA_GPIO->BSRR = 1UL << BOARD_I2C1_SDA_PIN;
    BOARD_I2C1_SCL_GPIO->CRL &= ~(0xFUL << sclShift);
    BOARD_I2C1_SDA_GPIO->CRL &= ~(0xFUL << sdaShift);
    BOARD_I2C1_SCL_GPIO->CRL |= 0x6UL << sclShift;
    BOARD_I2C1_SDA_GPIO->CRL |= 0x6UL << sdaShift;
    i2c1_BusRecoveryDelay();
}

/**
 * @brief Configure SCL and SDA for I2C1 alternate-function open-drain use.
 */
static void i2c1_ConfigurePinsForPeripheral(void)
{
    uint32_t sclShift = BOARD_I2C1_SCL_PIN * 4U;
    uint32_t sdaShift = BOARD_I2C1_SDA_PIN * 4U;

    BOARD_I2C1_SCL_GPIO->CRL &= ~(0xFUL << sclShift);
    BOARD_I2C1_SDA_GPIO->CRL &= ~(0xFUL << sdaShift);
    BOARD_I2C1_SCL_GPIO->CRL |= 0xFUL << sclShift;
    BOARD_I2C1_SDA_GPIO->CRL |= 0xFUL << sdaShift;
}

/**
 * @brief Pulse SCL and generate STOP to release a slave-held SDA line.
 * @retval (bool) true when both bus lines are high after recovery.
 */
static bool i2c1_RecoverBus(void)
{
    uint32_t pulseCount = 0U;
    uint32_t sdaMask = 1UL << BOARD_I2C1_SDA_PIN;

    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0U;
    i2c1_ConfigurePinsForRecovery();

    while ((BOARD_I2C1_SDA_GPIO->IDR & sdaMask) == 0U
           && pulseCount < I2C1_BUS_RECOVERY_CLOCKS) {
        i2c1_SetLine(BOARD_I2C1_SCL_GPIO, BOARD_I2C1_SCL_PIN, false);
        i2c1_SetLine(BOARD_I2C1_SCL_GPIO, BOARD_I2C1_SCL_PIN, true);
        ++pulseCount;
    }

    i2c1_SetLine(BOARD_I2C1_SDA_GPIO, BOARD_I2C1_SDA_PIN, false);
    i2c1_SetLine(BOARD_I2C1_SCL_GPIO, BOARD_I2C1_SCL_PIN, true);
    i2c1_SetLine(BOARD_I2C1_SDA_GPIO, BOARD_I2C1_SDA_PIN, true);

    i2c1_ConfigurePinsForPeripheral();
    return i2c1_AreLinesReleased();
}

/**
 * @brief Wait for an SR1 condition while watching peripheral error flags.
 * @param mask (uint32_t) SR1 condition mask.
 * @param set (bool) Required condition state.
 * @retval (bool) true when the condition was reached without an error.
 */
static bool i2c1_WaitSr1(uint32_t mask, bool set)
{
    uint32_t remaining = i2c1_TimeoutIterations;

    while (remaining != 0U) {
        uint32_t status = I2C1->SR1;
        if ((status & I2C1_STATUS_FLAGS) != 0U) {
            return false;
        }
        if (((status & mask) != 0U) == set) {
            return true;
        }
        --remaining;
    }
    return false;
}

/**
 * @brief Wait until I2C1 and both external bus lines are idle.
 * @retval (bool) true when a new START can be generated.
 */
static bool i2c1_WaitBusIdle(void)
{
    uint32_t remaining = i2c1_TimeoutIterations;

    while (remaining != 0U) {
        if ((I2C1->SR2 & I2C_SR2_BUSY) == 0U && i2c1_AreLinesReleased()) {
            return true;
        }
        --remaining;
    }
    return false;
}

/**
 * @brief Convert and clear current I2C1 error flags.
 * @retval (StorageStatus_TypeDef) BUSY for address NACK, IO_ERROR for bus faults,
 *         or OK when no error flag is set.
 */
static StorageStatus_TypeDef i2c1_Status(void)
{
    uint32_t status = I2C1->SR1;

    if ((status & I2C1_ERROR_FLAGS) != 0U) {
        I2C1->SR1 &= ~I2C1_ERROR_FLAGS;
        return STORAGE_STATUS_IO_ERROR;
    }
    if ((status & I2C_SR1_AF) != 0U) {
        I2C1->SR1 &= ~I2C_SR1_AF;
        return STORAGE_STATUS_BUSY;
    }
    return STORAGE_STATUS_OK;
}

/**
 * @brief Restore receiver control bits and reset I2C1 after a failed transfer.
 * @param status (StorageStatus_TypeDef) Failure status to return.
 * @retval (StorageStatus_TypeDef) The supplied failure status.
 */
static StorageStatus_TypeDef i2c1_Abort(StorageStatus_TypeDef status)
{
    I2C1->CR1 |= I2C_CR1_STOP;
    I2C1->CR1 &= ~I2C_CR1_POS;
    I2C1->CR1 |= I2C_CR1_ACK;
    (void)i2c1_RecoverBus();
    i2c1_ConfigurePeripheral();
    return status;
}

/**
 * @brief Convert a failed wait to an error or timeout and recover I2C1.
 * @retval (StorageStatus_TypeDef) Transfer failure result.
 */
static StorageStatus_TypeDef i2c1_FailedWait(void)
{
    StorageStatus_TypeDef status = i2c1_Status();

    if (status == STORAGE_STATUS_OK) {
        status = STORAGE_STATUS_TIMEOUT;
    }
    return i2c1_Abort(status);
}

/**
 * @brief Finish a successful transfer and restore receiver defaults.
 */
static void i2c1_Stop(void)
{
    I2C1->CR1 |= I2C_CR1_STOP;
    I2C1->CR1 &= ~I2C_CR1_POS;
    I2C1->CR1 |= I2C_CR1_ACK;
}

/**
 * @brief Generate START and send one seven-bit device address.
 * @param deviceAddress (uint8_t) Seven-bit device address.
 * @param read (bool) true for receiver direction, false for transmitter.
 * @retval (StorageStatus_TypeDef) Address-phase result; ADDR remains set on success.
 */
static StorageStatus_TypeDef i2c1_Start(uint8_t deviceAddress, bool read)
{
    if (!i2c1_WaitBusIdle()) {
        return i2c1_Abort(STORAGE_STATUS_TIMEOUT);
    }
    I2C1->CR1 |= I2C_CR1_START;
    if (!i2c1_WaitSr1(I2C_SR1_SB, true)) {
        return i2c1_FailedWait();
    }
    I2C1->DR = (uint8_t)((deviceAddress << 1U) | (read ? 1U : 0U));
    if (!i2c1_WaitSr1(I2C_SR1_ADDR, true)) {
        return i2c1_FailedWait();
    }
    return STORAGE_STATUS_OK;
}

/**
 * @brief Clear ADDR by performing the required SR1/SR2 read sequence.
 */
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
        ? SystemClock_GetPclk1Hz() : config->peripheralClockHz;

    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    (void)RCC->APB2ENR;
    (void)RCC->APB1ENR;

    (void)i2c1_RecoverBus();
    i2c1_ConfigurePeripheral();
}

StorageStatus_TypeDef I2C1_PollAddress(uint8_t deviceAddress, uint32_t timeoutIterations)
{
    uint32_t remaining = timeoutIterations;

    while (remaining != 0U) {
        StorageStatus_TypeDef status = i2c1_Start(deviceAddress, false);
        if (status == STORAGE_STATUS_OK) {
            i2c1_ClearAddress();
            i2c1_Stop();
            return STORAGE_STATUS_OK;
        }
        if (status != STORAGE_STATUS_BUSY) {
            return status;
        }
        --remaining;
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
    i2c1_ClearAddress();
    I2C1->DR = (uint8_t)memoryAddress;
    if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
        return i2c1_FailedWait();
    }

    I2C1->CR1 |= I2C_CR1_START;
    if (!i2c1_WaitSr1(I2C_SR1_SB, true)) {
        return i2c1_FailedWait();
    }
    I2C1->DR = (uint8_t)((deviceAddress << 1U) | 1U);
    if (!i2c1_WaitSr1(I2C_SR1_ADDR, true)) {
        return i2c1_FailedWait();
    }

    if (length == 1U) {
        uint32_t primask;

        I2C1->CR1 &= ~I2C_CR1_ACK;

        /* ADDR clearing and STOP are the STM32F1 EV6_3 atomic sequence. */
        primask = __get_PRIMASK();
        __disable_irq();
        i2c1_ClearAddress();
        I2C1->CR1 |= I2C_CR1_STOP;
        __set_PRIMASK(primask);

        if (!i2c1_WaitSr1(I2C_SR1_RXNE, true)) {
            return i2c1_FailedWait();
        }
        *data = (uint8_t)I2C1->DR;
    } else if (length == 2U) {
        uint32_t primask;

        I2C1->CR1 |= I2C_CR1_POS;

        /*
         * On STM32F1, ADDR clearing starts reception immediately. ACK must be
         * cleared directly afterward with no SysTick interruption; clearing it
         * before ADDR caused the second byte to be replaced by the following
         * EEPROM byte on the confirmed target.
         */
        primask = __get_PRIMASK();
        __disable_irq();
        i2c1_ClearAddress();
        I2C1->CR1 &= ~I2C_CR1_ACK;
        __set_PRIMASK(primask);

        if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
            return i2c1_FailedWait();
        }

        /* STOP and the first DR read form the second atomic receiver step. */
        primask = __get_PRIMASK();
        __disable_irq();
        I2C1->CR1 |= I2C_CR1_STOP;
        *data++ = (uint8_t)I2C1->DR;
        __set_PRIMASK(primask);
        *data = (uint8_t)I2C1->DR;
    } else {
        I2C1->CR1 |= I2C_CR1_ACK;
        i2c1_ClearAddress();
        while (length > 3U) {
            if (!i2c1_WaitSr1(I2C_SR1_RXNE, true)) {
                return i2c1_FailedWait();
            }
            *data++ = (uint8_t)I2C1->DR;
            --length;
        }
        if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
            return i2c1_FailedWait();
        }
        {
            uint32_t primask = __get_PRIMASK();

            /* Complete the final three-byte EV7 sequence without ISR delay. */
            __disable_irq();
            I2C1->CR1 &= ~I2C_CR1_ACK;
            *data++ = (uint8_t)I2C1->DR;
            I2C1->CR1 |= I2C_CR1_STOP;
            *data++ = (uint8_t)I2C1->DR;
            __set_PRIMASK(primask);
        }
        if (!i2c1_WaitSr1(I2C_SR1_RXNE, true)) {
            return i2c1_FailedWait();
        }
        *data = (uint8_t)I2C1->DR;
    }

    I2C1->CR1 &= ~I2C_CR1_POS;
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
    i2c1_ClearAddress();
    I2C1->DR = (uint8_t)memoryAddress;
    if (!i2c1_WaitSr1(I2C_SR1_TXE, true)) {
        return i2c1_FailedWait();
    }

    while (length != 0U) {
        I2C1->DR = *data++;
        if (!i2c1_WaitSr1(I2C_SR1_TXE, true)) {
            return i2c1_FailedWait();
        }
        --length;
    }
    if (!i2c1_WaitSr1(I2C_SR1_BTF, true)) {
        return i2c1_FailedWait();
    }
    i2c1_Stop();
    return STORAGE_STATUS_OK;
}
