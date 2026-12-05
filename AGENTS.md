# AGENTS.md

Project-specific rules for automated coding assistants working in this
repository. Read these documents before making changes:

- [`docs/CONCEPT.md`](docs/CONCEPT.md) — project objectives, hardware, and
  architecture.
- [`docs/DEVELOPMENT_RULES.md`](docs/DEVELOPMENT_RULES.md) — issue, branch,
  verification, and publication workflow.
- [`docs/NAMING_CONVENTIONS.md`](docs/NAMING_CONVENTIONS.md) — identifier and
  documentation style.

## Project summary

Bare-metal firmware for an STM32F103C8T6 (Cortex-M3, 72 MHz maximum, 64 KiB
Flash, 20 KiB SRAM) driving a WS2812 LED strip. Illumination scenarios are
compact bytecode stored in a 512-byte FT24C04 I2C EEPROM and executed by a
portable virtual machine. A single push button selects the scenario.

## Hard constraints

- No RTOS. No dynamic memory allocation. Statically allocated buffers only.
- Cooperative, non-blocking execution on a 1 ms SysTick timebase; bounded
  timeouts for all peripheral operations.
- Do not migrate to a more capable MCU or rely on undocumented extra Flash.
- Do not exceed or relax documented resource limits without approval.
- Do not invent hardware details. Pin assignments in
  `Core/Inc/board_config.h` are provisional until confirmed on the board.
- WS2812 output uses timer PWM with DMA; no software bit-banging without
  explicit approval.

## Repository layout

- `Core/` — startup support, board configuration, hardware-dependent drivers.
- `App/` — portable application logic; must not include STM32 or CMSIS
  headers.
- `Tests/` — host-side unit tests.
- `Drivers/CMSIS/` — imported CMSIS headers; do not modify.
- Build with `make`; output goes to `build/`.

## Workflow

- Work on `issue-<number>` branches created from `dev`; do not mix unrelated
  changes.
- Do not modify `.vscode/` without asking.
- Do not commit or push until the maintainer requests it.
- Before review: `git diff --check`, a clean `make`, review warnings, report
  Flash and SRAM usage, and run host tests.
- Never report hardware verification that did not actually run.

## Hardware safety

- Do not erase, overwrite, or disable readout protection of the MCU without
  explicit approval.
- Back up EEPROM contents before any write; do not write without
  authorization.
