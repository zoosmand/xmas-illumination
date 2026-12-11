# Xmas Illumination Project

Minimal STM32F103C8T6 firmware foundation for the resource-constrained
programmable illumination controller described in [`docs/CONCEPT.md`](docs/CONCEPT.md).

## Build

The project uses the ARM GNU Toolchain and Make:

```sh
make
```

The generated firmware files are placed in `build/`:

- `xmas_illumination.elf`
- `xmas_illumination.hex`
- `xmas_illumination.bin`

Use `make clean` to remove build products. Set `PREFIX` if the toolchain prefix
is not on `PATH`, for example `make PREFIX=/opt/arm-none-eabi/bin/arm-none-eabi-`.

## Host tests

Run the portable unit tests with the host C compiler:

```sh
make test
```

Set `HOST_CC` to select another host compiler. The EEPROM tests use an injected,
deterministic fake transport and do not access physical I2C hardware or write an
EEPROM.

## Current scope

The repository contains the CMSIS-based platform foundation, cooperative
heartbeat service, portable RGB framebuffer and effects, the FT24C04 storage
layer, a non-blocking WS2812 timer-PWM/DMA transport, and polled user-button
handling with portable debounce state. A cooperative read-only loader fills a
fixed 512-byte scenario cache in chunks of at most 16 bytes and validates it
before exposure. A portable cooperative virtual machine executes version-1
bytecode and uses a flash-resident red/off fallback when EEPROM data is invalid.
Portable EEPROM, scenario loading, validation and execution, WS2812 encoding,
and button debounce logic are separated from their STM32 peripheral transports
so they can be host tested. Storage format version
1 and instruction-set version 1 are specified in
[`docs/eeprom-image-format.md`](docs/eeprom-image-format.md)
and [`docs/instruction-set.md`](docs/instruction-set.md). The debounced S2 event
cycles validated EEPROM scenarios with a cooperative black-frame transition. If
the fallback is active, S2 toggles between blinking and fully off. The
standard-library-only version-1 scenario compiler and disassembler are
documented in [`docs/scenario-compiler.md`](docs/scenario-compiler.md) and
[`docs/scenario-disassembler.md`](docs/scenario-disassembler.md). A tested
four-scenario Christmas library is described in
[`docs/scenarios.md`](docs/scenarios.md). A portable cooperative marker-last
update core is documented in
[`docs/scenario-updating.md`](docs/scenario-updating.md). Portable bounded UART
framing is specified in
[`docs/upload-protocol.md`](docs/upload-protocol.md), and the portable
backup-gated command processor is described in
[`docs/upload-command.md`](docs/upload-command.md). The dependency-free POSIX
host client is documented in
[`docs/scenario-uploader.md`](docs/scenario-uploader.md). The upload transport
uses confirmed 3.3 V USART1 pins PA9/PA10 on Header 1. The bounded interrupt
transport and backup-gated production XMUP service are documented in
[`docs/uart-transport.md`](docs/uart-transport.md). Explicitly authorized EEPROM
updates stop playback through a completed 100 ms black transition, preserve an
exact durable host backup, commit the completion marker last, verify all bytes,
and reload the validated image before playback resumes. Portable lifecycle
logic bounds black-maintenance entry to five seconds, excludes loader/cache
access while the updater owns EEPROM, and cancels safely before the first write
if output cannot stop cleanly. Missing maintenance callbacks degrade to normal
read/playback service without enabling updates.

The confirmed 8 MHz HSE crystal feeds the PLL for a 72 MHz system and timer
clock. APB1 runs at 36 MHz, while APB2 runs at 72 MHz. Clock startup waits are
bounded and restore the 8 MHz HSI clock if HSE or PLL startup fails. The WS2812
transport uses PA8/TIM1_CH1 and DMA1 channel 2 at 800 kHz, incrementally fills
a 96-byte circular compare buffer, and refuses frames when the verified 72 MHz
PLL timer clock is unavailable. Measured register values and target evidence
are recorded in `docs/hardware.md`.

## Provisional board configuration

The v0.0.1 STM32F103C8T6 target is recorded in
[`docs/hardware.md`](docs/hardware.md). The read-only baseline and confirmed
pinout for the planned STM32F103RET6/W25Q64 port are recorded separately in
[`docs/hardware-ret6.md`](docs/hardware-ret6.md).

The current board configuration is centralized in `Core/Inc/board_config.h`:

- PC13: heartbeat LED;
- PB6/PB7: confirmed onboard EEPROM I2C1 SCL/SDA assignment;
- PA8/TIM1_CH1: confirmed direct WS2812 DATA connection for the 16-pixel strip;
- PA0: confirmed active-low S2 user button with the internal pull-up enabled.

The STM32 Smart V2.0 schematic omits I2C pull-ups on the onboard EEPROM bus.
The target board has therefore been fitted with 4.7 kΩ from PB6/SCL to 3.3 V
and 4.7 kΩ from PB7/SDA to 3.3 V. Neither signal is pulled to 5 V. The firmware
verifies that both open-drain lines are released before START and recovers the
peripheral after bounded transfer failures.

The heartbeat is cooperative and produces two 50 ms flashes near the beginning
of each 1400 ms cycle, separated by a 100 ms gap. The main loop also services
the WS2812 reset interval and its bounded transfer timeout. The PC13 active
polarity is also centralized and must be verified on the physical board.

## Watchdog

The STM32 independent watchdog is started after board and heartbeat
initialization. It is refreshed only after a complete cooperative main-loop
service pass, so a stalled service path eventually resets the MCU.

The configured timeout is approximately 2 seconds when the LSI clock is at its
nominal 40 kHz value. The STM32F1 LSI is uncalibrated, so the actual watchdog
interval varies with device and operating conditions and must not be used as a
precision timebase.

## License

Project-owned code is licensed under the GNU General Public License, version 3
or later. See [`LICENSE`](LICENSE). Imported CMSIS files retain their upstream
license notices.

---

Copyright © 2026 Dmitry Slobodchikov


