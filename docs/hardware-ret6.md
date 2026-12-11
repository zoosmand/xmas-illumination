# STM32F103RET6 board baseline

This document records the second hardware target intended for the post-v0.0.1
port. It is separate from the STM32F103C8T6 board described in
[`hardware.md`](hardware.md).

## Confirmed hardware

| Function | Connection |
|---|---|
| MCU | STM32F103RET6 |
| HSE | 8 MHz crystal |
| WS2812 data | PA8 / TIM1_CH1 |
| LED count | 20 pixels |
| USART1 TX | PA9 |
| USART1 RX | PA10 |
| W25Q64 CS# | PA4, software-controlled GPIO |
| W25Q64 SPI1 SCK | PA5 |
| W25Q64 SPI1 MISO | PA6 |
| W25Q64 SPI1 MOSI | PA7 |
| W25Q64 WP# | Tied to 3.3 V |
| W25Q64 HOLD#/RESET# | Tied to 3.3 V |
| Status LED | PB11, active low |
| Push button | Not fitted; emulation method not yet defined |

The W25Q64 contains no data that the maintainer requires preserving. This does
not authorize erase or programming; write testing still requires an explicit
operation-specific authorization.

## Read-only J-Link baseline

Issue #92 connected through SWD at 1 MHz without reset, erase, programming, or
option-byte modification. The core was halted only for bounded reads and was
resumed afterward.

| Item | Observed value |
|---|---:|
| J-Link target voltage | 3.283-3.285 V |
| CPUID | `0x411FC231` |
| Core | Cortex-M3 r1p1 |
| DBGMCU IDCODE | `0x10016414` |
| Device ID | `0x414`, STM32F1 high-density family |
| Revision ID | `0x1001` |
| Flash-size register | `0x0200`, 512 KiB |
| UID words | `0x2407FF36 0x33355831 0x43226942` |
| RCC_CR | `0x03035E83` |
| RCC_CFGR | `0x001D040A` |
| GPIOA_CRL | `0xBBB34444` |
| GPIOA_CRH | `0x88844444` |
| GPIOA_IDR | `0x0000DEDF` |
| GPIOA_ODR | `0x0000A010` |
| GPIOC_CRH | `0x44444442` |
| GPIOC_IDR | `0x0000DFFF` |
| GPIOC_ODR | `0x00000100` |

With the confirmed 8 MHz HSE, the observed RCC configuration selects HSE as the
PLL source, PLL x9, AHB divide-by-1, APB1 divide-by-2, and APB2 divide-by-1. The
pre-existing firmware was therefore running the familiar 72 MHz SYSCLK / 36 MHz
PCLK1 / 72 MHz PCLK2 arrangement at the read point. These observations describe
the firmware already on the board; the port must still initialize and verify
its own clock tree.

The complete documented 512 KiB MCU Flash range was backed up before any future
port programming. The backup has SHA-256:

```text
e5ff6766545e05be010e8c5af02c1e3ec0d0c2a6f7b687b31e92de4adf78e7f7
```

Its vector table contains initial SP `0x20001698` and reset vector
`0x080001CD`; the last non-`0xFF` byte is at offset `0x9297`. The backup and
J-Link logs are stored outside the repository in:

```text
/Users/zoosman/dev/IoT/xmas-illumination-hardware-backups/
    issue-92-ret6-baseline-20261211-102452/
```

## Porting implications

- Select the STM32F103xE CMSIS device variant and a high-density startup vector
  table.
- Use only the documented 512 KiB Flash and documented SRAM for STM32F103RET6.
- Keep PA8 TIM1/DMA WS2812 output and PA9/PA10 default USART1 mapping.
- Change the configured strip length from 16 to 20 pixels.
- Configure PA4 as GPIO chip select held high before SPI1 is enabled.
- Configure PA5 as SPI1 clock, PA6 as MISO input, and PA7 as MOSI output.
- Use PB11 as an active-low heartbeat LED: setting output HIGH turns it off and
  resetting output LOW turns it on. Drive PB11 HIGH before configuring it as an
  output to avoid a startup flash. PB11 is the default I2C2 SDA pin, so the port
  must keep I2C2 disabled or remap it.
- Define how scenario selection is emulated when no physical button is fitted.

The W25Q64 is NOR Flash, not a byte-writable EEPROM. Its storage integration
must account for 256-byte programming pages, 4 KiB erase sectors, one-to-zero
programming, and bounded BUSY polling. Production scenario updates should use
separate active/inactive slots with commit metadata rather than adapting the
in-place EEPROM updater directly.

## Next authorized hardware step

After explicit permission to overwrite MCU Flash, use a temporary diagnostic to
perform only read-only W25Q64 operations:

1. initialize SPI1 and hold CS# high while idle;
2. read JEDEC ID and status registers;
3. read bytes across page and sector boundaries;
4. leave all program, erase, status-register write, and protection commands
   unreachable;
5. restore or replace the pre-existing MCU firmware as directed by the
   maintainer.
