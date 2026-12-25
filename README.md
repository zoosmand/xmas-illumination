# Xmas Illumination Project

The default build is a **STM32F103RET6 bring-up image**, not the complete
illumination firmware. See the [roadmap](docs/PORTING_TO_F103RExx.md) and
[board pinout](docs/hardware-ret6.md). For the original STM32F103C8T6
firmware and build instructions use the `v0.0.1` tag.

The bring-up image preloads PA4 HIGH (NOR deselected), PA8 LOW (strip idle)
and PB11 HIGH (heartbeat off) before enabling outputs. It requests 72 MHz
with 8 MHz HSI fallback. FreeRTOS owns SysTick (1 kHz), PendSV and SVC.
The application task services the heartbeat, 20-pixel playback and XMUP
control on USART1. At boot the [read-only NOR loader](docs/nor-slot-format.md)
checks both W25Q64 slots and selects the newest fully valid 20-pixel image.
If neither qualifies, the built-in scenario runs. Recompile older sources
with `--pixels 20`; 16-pixel images are not stretched or patched. XMUP
storage commands remain disabled, and the board has no physical button.

The [inactive-slot writer](docs/nor-writer.md) and [NOR XMUP update profile](docs/nor-upload.md)
are excluded from the default image. For offline qualification, build
`make NOR_PROFILE=update` (replacement only) or `make NOR_PROFILE=provision`
(also allow first installation on a verified erased pair). Outputs go to
`build/update/` and `build/provision/` respectively. These profiles are not
hardware-qualified. Building does not authorize flashing or NOR changes.
For offline qualification of [interrupted commit recovery](docs/nor-repair.md),
`make NOR_PROFILE=recovery` builds `build/recovery/` with replacement and
explicit recovery, **without** first provisioning. The [#137 recovery image](docs/nor-recovery-qualification.md)
is no longer installed. Physical interrupted-commit recovery remains untested.

## RET6 serial control

Connect a 3.3 V serial adapter RX to PA9, TX to PA10 and ground to ground.
Leave adapter VCC disconnected. Use 115200 baud, 8N1, no flow control.

```sh
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 info
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 status
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 next
```

Replace the example port with your device. Each accepted `next` acts like
one button press: cycle stored scenarios or pause/resume the fallback.
Wait for discovery to finish before the first request and for the
transition before sending another. The ACK means accepted, not finished.
Do not retry automatically after a timeout. `status` describes the inactive
updater, not the current LED colour. See [XMUP](docs/upload-protocol.md).

For an update-capable profile, see the [20-pixel NOR upload guide](docs/scenario-uploader.md#ret6-replace-a-scenario-image).
The [4 KiB show tools](docs/scenario-compiler.md#build-a-v2-show-offline)
compile and disassemble v2 images offline. [General v2 installation](docs/show-install.md)
remains simulated. A separate [controlled first-use profile](docs/show-provision.md)
programmed the fixed six-entry show into blank bank 8A. **Do not repeat
provisioning.** The inventoried board runs the [W5500 HTTP build](docs/http-api.md)
with read-only show storage. It boots v1 A4; select Show 8
explicitly for v2 playback.
Neither build supports replacement or repair.
The [future controller architecture](docs/INTEGRATED_CONTROLLER_ARCHITECTURE.md)
covers W5500 Ethernet, SSD1315 display, REST and memory planning. None is
required for normal strip operation.

## SSD1315 status display

The RET6 HTTP library build (`make NOR_PROFILE=library W5500_HTTP=1`)
drives an optional 128×64 SSD1315 at **7-bit address 0x3C** on I2C1.
With power off, connect PB6 to SCL, PB7 to SDA, common ground and 3.3 V.
Check that both bus lines have pull-ups to 3.3 V.

The panel shows link speed and duplex, DHCP address, LED count, playback
state, source and one-based scenario position. For the 20-pixel
`scenarios/mist.asm` boot image or RAM upload, the source line reads
**Slow Smooth Mist**. This label uses the validated packed length and CRC;
library shows still display their number. The opt-in native-show evaluation build shows
**Smooth Mist 256** or **Slow Rainbow 256** while a [native show](docs/http-api.md#native-256-pixel-shows) plays.
The 5×7 and 10×14 glyphs and controller setup come from
[stm32-f103-tmpl](https://github.com/zoosmand/stm32-f103-tmpl/tree/f04d5e4e5e057bceac144bc7dcd92cfb7a0c4a3c/Periph).

The application task samples status every 500 ms and sends changed pages
at 100 kHz using DMA1 channel 6. A write times out after 40 ms; faults
schedule reinitialization after five seconds. In the debugger, compare
`ssd1315AbortCount` (all bus aborts since boot) with `ssd1315TimeoutCount`
(aborts that reached the 40 ms deadline) when testing under load.

Retries reset I2C1 but do not pulse SCL to release a stuck slave. If SDA
stays low or the STM32F1 BUSY flag remains set, the display can stay dark
while playback continues. Power-cycle both board and panel to recover.
If only the panel loses power while text is unchanged, restart the board
to force a full redraw. The default firmware does not use I2C1.

## HTTP API

The optional [HTTP build and API guide](docs/http-api.md) covers read-only
`GET` and `HEAD` on `/health` and `/api/v1/rtc` (port 80), plus automatic
NTP synchronization through the DHCP-provided DNS resolver. A bodyless
`POST /api/v1/strip/test` with `X-Strip-Test: 1` temporarily overrides the LED output.
`POST /api/v1/strip/scenario` with `X-Strip-Control: 1` selects a show entry
with optional brightness and visible pixel count.
[Upload a compiled scenario](docs/http-scenario-upload.md) for RAM-only
playback with `POST /api/v1/strip/scenario/upload`. Use only on a
trusted, isolated network. Import the
[Postman collection](postman_collection.json) and set `base_url` to the
controller's HTTP origin. POST requests are skipped unless their respective
`run_strip_test`, `run_strip_control` or `run_scenario_upload` variable is `true`. The DHCP-only build has no listener.

## RET6 playback

The current target is 20 pixels. The [single-chain scaling plan](docs/SCALING_TO_2048_PIXELS.md)
describes future runtime configuration for 1–2,048 pixels after the RET6 release.

At 72 MHz, the strip stays black during the boot scan (up to 4 s). The
selected source starts through a black frame and 100 ms hold. With no valid
slot, expect alternating dim red (RGB 32, 0, 0) and black with a 500 ms VM wait after
each transfer. On HSI fallback the heartbeat runs but PA8 stays LOW. A
transfer fault restarts playback through black after reset-low recovery.

TIM1_CH1 drives PA8. DMA1 channel 2 refills the 96-byte circular buffer at
priority 2 without calling the kernel. Each of the logical, transmit and
black framebuffers has a 60-byte RGB payload. The driver conservatively holds
DATA LOW for more than a millisecond after completion, exceeding the 300 µs
minimum. See [target checks](docs/hardware-ret6.md#phase-3-playback-validation)
before treating the new build as hardware-qualified.

## RET6 scheduler

The vendored [FreeRTOS-Kernel V11.3.3](https://github.com/FreeRTOS/FreeRTOS-Kernel/tree/89592801dd8b73329a7583719b7e3567b50910e5)
subset in `Drivers/FreeRTOS-Kernel/` contains the unmodified upstream
`include/*.h`, `tasks.c`, `list.c`, GCC ARM_CM3 port and
[MIT license](Drivers/FreeRTOS-Kernel/LICENSE.md). There is no heap, timer
task or tickless idle. Configuration and hooks live in `Core/`.

The application and idle stacks reserve 256 and 128 words respectively.
After one second, inspect `applicationStackFreeWords` and `idleStackFreeWords`
with a debugger for the minimum unused stack in 32-bit words. The separate
1 KiB MSP reservation covers startup and interrupts; task metrics do not
measure it. Verify all margins on target under load before accepting them.

Check SysTick LOAD (71999 on PLL, 7999 on HSI), heartbeat cadence and watchdog
recovery on hardware. Assertions and stack overflow force PA8 LOW, PA4 HIGH
and PB11 HIGH and stop watchdog servicing. A LOW data line alone does not
clear previously latched pixels.

## Build

The unmodified `stm32f103xe.h` and GCC `startup_stm32f103xe.s` are from
STM32CubeF1 v1.8.7 (CMSIS device Include and Source/Templates/gcc).

The project uses the ARM GNU Toolchain, Make and Python 3.10+ (standard
library only). The default build runs `make check-firmware` to validate the
RET6 vectors, memory limits and absence of linked heap functions. It also
runs `make check-core` to compile every `Core/Src/*.c` against the RET6 board
configuration. Only explicitly selected sources are linked. The C8-only
startup, linker script, button GPIO and I2C1 EEPROM transport remain available
at `v0.0.1`:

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

## v0.0.1 reference functionality (not in the bring-up image)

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

## v0.0.1 board configuration

The v0.0.1 STM32F103C8T6 target is recorded in
[`docs/hardware.md`](docs/hardware.md). The read-only baseline and confirmed
pinout for the STM32F103RET6/W25Q64 port are recorded separately in
[`docs/hardware-ret6.md`](docs/hardware-ret6.md).

The following assignments apply only to the original C8T6 board:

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

## Watchdog (both targets)

On RET6 the independent watchdog starts after board initialization and before
task creation. Only the application task refreshes it, after service progress
and a tick change. The v0.0.1 loop refreshes it after a complete service pass.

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


