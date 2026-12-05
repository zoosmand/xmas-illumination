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

## Current scope

Issue #1 ports only the minimum platform foundation from the sibling STM32
project: CMSIS-based startup, linker configuration, system initialization,
SysTick support, and a minimal build. Board pin assignments, WS2812 transport,
FT24C04 access, button handling, and the scenario VM remain intentionally
unimplemented until the hardware is established.

The clock remains at the STM32 reset default because the oscillator and board
clock configuration have not yet been confirmed.

## Provisional board configuration

The current board configuration is centralized in `Core/Inc/board_config.h`:

- PC13: heartbeat LED;
- PB6/PB7: provisional I2C1 SCL/SDA assignment;
- PA8: provisional WS2812 PWM output.

The heartbeat is cooperative and produces two 50 ms flashes near the beginning
of each 1400 ms cycle, separated by a 100 ms gap. The PC13 active polarity is
also centralized and must be verified on the physical board.

## License

Project-owned code is licensed under the GNU General Public License, version 3
or later. See [`LICENSE`](LICENSE). Imported CMSIS files retain their upstream
license notices.

---

Copyright © 2026 Dmitry Slobodchikov


