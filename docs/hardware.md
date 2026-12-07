# Confirmed target hardware

This document records inspected or measured details of the current target board.
It distinguishes the physical board from provisional assignments that remain in
`Core/Inc/board_config.h`.

## Board

The board matches the STM32 Smart V2.0 reference documented by the
[STM32-base project](https://stm32-base.org/boards/STM32F103C8T6-STM32-Smart-V2.0.html).
The installed MCU is an STM32F103C8T6 in the LQFP48 package. Firmware continues
to use the documented 64 KiB Flash limit regardless of the value reported by an
individual device's factory size register.

The SWD connection has been verified through a SEGGER J-Link at 1 MHz. The
target reference voltage measured by the probe is approximately 3.2 V.

## Oscillators and system clock

The STM32 Smart V2.0 reference schematic shows an 8 MHz HSE crystal (`X1`)
with two 22 pF load capacitors and a 32.768 kHz LSE crystal (`Y1`) with two
15 pF load capacitors. The board reference independently lists the same HSE
and LSE frequencies.

Before clock configuration, the target ran from the reset-default 8 MHz HSI:
`RCC_CR = 0x00005583`, `RCC_CFGR = 0x00000000`, `SystemCoreClock = 8000000`,
and the SysTick reload value was 7999. Enabling HSE without switching the
system clock set `HSERDY`, confirming that the fitted high-speed crystal starts
successfully.

Firmware now uses the following clock tree:

| Clock | Source or prescaler | Frequency |
|---|---|---:|
| HSE | Fitted crystal | 8 MHz |
| PLL input | HSE, undivided | 8 MHz |
| PLL / SYSCLK | HSE × 9 | 72 MHz |
| HCLK / AHB | SYSCLK ÷ 1 | 72 MHz |
| PCLK1 / APB1 | HCLK ÷ 2 | 36 MHz |
| APB1 timer clock | PCLK1 × 2 | 72 MHz |
| PCLK2 / APB2 | HCLK ÷ 1 | 72 MHz |
| APB2 timer clock | PCLK2 | 72 MHz |
| ADC clock | PCLK2 ÷ 6 | 12 MHz |
| SysTick | HCLK, reload 71999 | 1 kHz |

Target registers after startup were `RCC_CR = 0x03035583`,
`RCC_CFGR = 0x001D840A`, and `FLASH_ACR = 0x00000032`. A debugger DWT sample
counted 360,099,182 core cycles over 5,001 SysTick intervals, corresponding to
approximately 72.005 MHz. The sampling method includes debugger and halt
latency, so this is confirmation of the configured clock rather than a
precision crystal-frequency measurement.

HSE, PLL, and clock-source waits are bounded. A forced zero-iteration startup
timeout was tested on the target: firmware restored the 8 MHz HSI clock,
`RCC_CFGR = 0`, `SystemCoreClock = 8000000`, and a SysTick reload value of 7999.
The heartbeat and watchdog continued to operate in this fallback mode.

The system-clock interface exposes the active APB peripheral and timer
frequencies and whether the expected PLL tree is active. Peripheral drivers
must use these runtime values when they also need to operate in HSI fallback.
I2C1 derives its default peripheral clock this way: target tests produced
`FREQ=36`, `CCR=180`, and `TRISE=37` in the normal clock tree, and `FREQ=8`,
`CCR=40`, and `TRISE=9` in fallback. Read-only EEPROM access succeeded in both
modes.

## EEPROM bus

The installed EEPROM is marked FT24C04A. The board reference uses an AT24C04N;
the relevant 512-byte I2C organization and board connections are compatible.

| Signal | Connection | Status |
|---|---|---|
| SCL | PB6 / I2C1_SCL | Confirmed from schematic and board inspection |
| SDA | PB7 / I2C1_SDA | Confirmed from schematic and board inspection |
| A0, A1, A2 | Ground | Confirmed from reference schematic |
| Base address | `0x50` | Derived from the grounded address pins |
| WP | Ground | Hardware writes are not protected |
| VCC | 3.3 V | Confirmed from reference schematic |

Firmware must therefore keep explicit software write protection enabled by
default. No EEPROM write has been authorized or performed.

## I2C pull-ups

The reference schematic connects PB6 and PB7 directly to the EEPROM and does
not show pull-up resistors. Initial target measurements reproduced the resulting
failure: SCL and SDA floated high after power-up but decayed or remained low
after open-drain activity, leaving I2C1 busy or reporting bus errors.

The target board has been retrofitted with external pull-ups:

```text
3.3 V --- 4.7 kOhm --- PB6 / SCL
3.3 V --- 4.7 kOhm --- PB7 / SDA
```

Neither signal is connected to 5 V. With the pull-ups fitted, both lines idle
high and read-only I2C1 transactions complete successfully. Firmware bus
recovery still clocks SCL and generates STOP after transfer failures, but it is
not a substitute for the electrical pull-ups.

## Read-only diagnostic status

Read-only target diagnostics established the following:

- the MCU, SysTick, heartbeat, SWD connection, and independent watchdog operate;
- both FT24C04 256-byte blocks read successfully through hardware I2C1;
- direct reads at `0x000`, `0x0FF`, `0x100`, and `0x1FF` all return OK and
  match the corresponding bytes in the complete image;
- after successful reads, SR1 and SR2 are clear and PB6/PB7 remain high;
- failed transfers are followed by bounded GPIO bus recovery and an I2C1
  peripheral reset.

Two independent 512-byte reads matched byte-for-byte. The backup SHA-256 is:

```text
14e8fa7f96bdc4930d30251de9a945e60d52bfb70681cbdc7b4daeaee281cbf5
```

The backup is stored outside the repository with the hardware-test logs. Its
first 32 bytes contain values `0x00` through `0x1F`; the remaining bytes are
`0xFF`. No EEPROM write has been authorized or performed.
