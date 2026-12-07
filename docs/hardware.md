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
