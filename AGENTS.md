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

Firmware driving a WS2812 LED strip through a portable scenario
virtual machine. The released v0.0.1 baseline targets STM32F103C8T6 (64 KiB
Flash, 20 KiB SRAM) with a 512-byte FT24C04 I2C EEPROM and physical button. It
is preserved as frozen release history. Active development targets the approved
STM32F103RET6 port (512 KiB Flash, 64 KiB SRAM) with an 8 MiB W25Q64 SPI NOR,
20 pixels, and XMUP/USART scenario selection instead of a physical button.

## Hard constraints

- Keep v0.0.1 bare-metal. Only the RET6 port may use FreeRTOS, initially
  with one application task and the idle task. See docs/CONCEPT.md §7.
- No dynamic allocation. Statically allocate all buffers, kernel objects and
  task stacks. Do not link a heap implementation.
- Keep application services cooperative and non-blocking on a 1 ms timebase.
  Bound all peripheral operations and keep the scenario loader read-only.
- Do not introduce another MCU migration. The STM32F103RET6 port is the
  explicitly approved exception; use at most its documented 512 KiB Flash and
  64 KiB SRAM and do not consume the larger capacity merely for convenience.
- Do not exceed or relax either target's documented resource limits without
  approval.
- Do not invent hardware details. Pin assignments in
  `Core/Inc/board_config.h` are provisional until confirmed on the board.
- WS2812 output uses timer PWM with DMA; no software bit-banging without
  explicit approval.

## Repository layout

- `Core/` — startup support, board configuration, hardware-dependent drivers.
- `App/` — portable application logic; must not depend on STM32, CMSIS or
  FreeRTOS. Keep scheduler integration in `Core/`.
- `Tests/` — host-side unit tests.
- `Drivers/CMSIS/` — imported CMSIS headers; do not modify vendor files. Add
  required device variants as unmodified vendor imports.
- `Drivers/FreeRTOS-Kernel/` — reserved for pinned, unmodified upstream
  kernel files and MIT license. Keep project configuration and hooks in `Core/`.
- Build with `make`; output goes to `build/`.

## Workflow

- Work on `issue-<number>` branches created from `dev`; do not mix unrelated
  changes.
- Do not modify `.vscode/` without asking.
- Do not commit or push until the maintainer requests it.
- Before review: `git diff --check`, a clean `make`, review warnings, report
  Flash and SRAM usage, and run host tests.
- Never report hardware verification that did not actually run.

## Session handoff and token efficiency

- Read [`docs/PROJECT_STATUS.md`](docs/PROJECT_STATUS.md) for the current
  milestone and next steps. Verify branch and PR state before acting.
- Keep that handoff short at milestone boundaries. Link to evidence instead
  of copying logs, historical hashes or completed roadmaps. Prefer a fresh
  session for the next milestone.
- Inspect relevant sections and filter verbose output locally. Preserve full
  verification, review warnings and investigate failures before summarizing.
- Record detailed evidence in the issue. Keep routine replies concise: outcome,
  test totals, exceptions, links and any decision needed from the maintainer.
  Expand when requested or needed for correctness or safety.
- These preferences never relax project rules or approval requirements.

## Hardware safety

- Do not erase, overwrite, or disable readout protection of the MCU without
  explicit approval.
- Back up external non-volatile storage before any write when its contents must
  be preserved; do not write EEPROM or NOR Flash without authorization.
- NOR erase, program, status-register write, and protection changes require
  explicit operation-specific authorization.
