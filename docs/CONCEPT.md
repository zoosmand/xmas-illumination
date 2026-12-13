# Xmas LED — Resource-Constrained Programmable Illumination Controller

## 1. Project objective

Develop a programmable Christmas illumination controller based on the STM32F103C8T6 microcontroller, WS2812 individually addressable RGB LEDs and an external FT24C04 EEPROM.

The project is deliberately a resource-constrained proof of concept.

The primary objective is to separate illumination scenarios from firmware implementation. Scenarios shall be represented by compact bytecode instructions stored in external EEPROM.

The firmware shall implement a lightweight virtual machine capable of interpreting these instructions and generating illumination effects.

New illumination scenarios shall be deployable without recompiling or reflashing the MCU firmware.

The physical button shall allow the user to switch between stored scenarios.

### 1.1 Target status after v0.0.1

The STM32F103C8T6/FT24C04/button implementation above is complete and preserved
as the frozen v0.0.1 release baseline. It is not required to remain an active
build target during the approved port.

Active development targets a second board with these hard limits and confirmed
changes:

- STM32F103RET6, using no more than its documented 512 KiB Flash and 64 KiB
  SRAM;
- W25Q64 8 MiB SPI NOR replacing the FT24C04 for scenario storage;
- 20 WS2812 pixels on the existing timer-PWM-plus-DMA architecture;
- no physical button, with scenario selection provided by an XMUP/USART1
  command.

The port uses FreeRTOS for scheduling as described in §7. It retains static
allocation without a heap, cooperative services on a 1 ms timebase, bounded
peripheral operations, a portable `App` layer, a validated
read-only scenario loader, and immutable framebuffer while WS2812 transport is
busy. The W25Q64 update design must use NOR-safe inactive-slot programming and
commit metadata rather than adapting the EEPROM updater in place.

Except where this subsection and [`hardware-ret6.md`](hardware-ret6.md)
explicitly override a target detail, the remainder of this document records the
v0.0.1 architecture and constraints that carry forward to the port.

## 2. Engineering philosophy

The objective is to demonstrate how much functionality can be implemented within rigorous hardware constraints.

Do not migrate to a more capable MCU merely to simplify implementation. The
STM32F103RET6 migration recorded above is an explicitly approved second-board
port, not permission to relax resource discipline or introduce another target.

Treat each target's documented hardware limitations as fundamental
architectural requirements.

Development principles:

- Bare-metal v0.0.1 baseline; FreeRTOS scheduling only for STM32F103RET6.
- No dynamic memory allocation.
- Statically allocated buffers.
- Cooperative, non-blocking execution.
- Hardware-assisted communication using timers, DMA and peripheral controllers.
- Integer and fixed-point arithmetic where practical.
- Compact bytecode representation.
- Minimal external dependencies.
- Deterministic execution.
- Modular and maintainable implementation.
- Portable and independently testable application logic.
- Measurable resource consumption.
- Incremental development and hardware testing.

Do not relax resource constraints without explicit approval.

## 3. Confirmed hardware

| Component | Specification |
|---|---|
| MCU | STM32F103C8T6 |
| CPU architecture | ARM Cortex-M3 |
| Maximum CPU frequency | 72 MHz |
| HSE oscillator | 8 MHz crystal, confirmed operational on target |
| LSE oscillator | 32.768 kHz crystal shown by the reference schematic |
| Configured system clock | 72 MHz from HSE × 9 PLL |
| Flash | 64 KiB |
| SRAM | 20 KiB |
| DMA | 7 channels |
| External EEPROM | FT24C04 |
| EEPROM capacity | 4 Kbit / 512 bytes |
| EEPROM interface | I²C |
| LED strip | WS2812 |
| LED communication | Single-wire, 800 kbit/s |
| Voltage regulator | AMS1117 |
| User interface | One physical push button |
| Power source | Common regulated 5 V DC supply |
| Programming interface | SWD, physical connections to be established |

Do not rely on undocumented additional flash capacity sometimes available on STM32F103C8T6 devices.

The following hardware details remain to be established:

- Remaining PCB pin assignments.
- Available timer channels.
- DMA channel mapping.
- EEPROM I²C address.
- EEPROM write-protection configuration.
- Exact WS2812 revision.
- Actual AMS1117 output voltage.

Do not invent hardware pin assignments.

## 4. Electrical architecture

The controller board and LED strip shall be powered from the same regulated 5 V source.

The LED strip shall receive power directly from the power source, bypassing the onboard AMS1117 voltage regulator.

The STM32 shall operate at its nominal 3.3 V supply voltage.

The initial prototype shall use a 3.3 V push-pull GPIO signal to communicate with the WS2812 strip. The available strip is reported to recognize 3.3 V logic levels.

However, reliable operation across different supply voltages, temperatures and cable lengths must be verified.

Recommended initial electrical configuration:

- Common ground between MCU and LED strip.
- Approximately 330 Ω series resistor on the DATA line.
- Optional 10 kΩ pull-down resistor on DATA to prevent floating signals during MCU reset.
- Appropriate bulk decoupling capacitor at the LED strip power input.
- Power supply capacity appropriate for the actual number of pixels.

Do not connect a 5 V pull-up resistor to a push-pull GPIO output.

A dedicated logic-level shifter may be introduced if testing demonstrates insufficient signal integrity.

## 5. Development environment

Preferred development tools:

- Visual Studio Code.
- Automated coding assistants.
- C programming language.
- ARM GNU Toolchain (`arm-none-eabi-gcc`).
- GNU Make (the repository `Makefile`).
- CMSIS.
- STM32CubeF1 HAL or LL drivers.
- Python 3 for host-side utilities.
- Git.
- SWD debugger and programmer.
- GDB and OpenOCD or STM32CubeProgrammer, depending on available hardware.

Prefer a reproducible command-line build process.

The project must not depend exclusively on a graphical IDE.

Inspect the existing development environment before introducing additional tools or dependencies.

Evaluate HAL, LL and direct register access based on implementation complexity, performance and resource consumption.

## 6. Firmware architecture

Separate hardware-dependent code from portable application logic.

### Hardware-dependent modules

- Board initialization.
- System clock configuration.
- GPIO configuration.
- SysTick timebase (kernel-owned on RET6 after scheduler integration).
- Timer configuration.
- DMA configuration.
- I²C configuration.
- WS2812 transport driver.
- FT24C04 EEPROM driver.
- Button driver.
- Optional UART driver.

### Portable application modules

- Scenario virtual machine.
- Scenario storage manager.
- Bytecode decoder.
- RGB framebuffer.
- Illumination effect engine.
- Application configuration.
- Error handling.
- Integrity validation.

The virtual machine shall not depend directly on STM32, CMSIS, HAL, LL or any operating system.

Hardware operations shall be exposed through a minimal, well-defined interface.

## 7. Execution model

Implement a cooperative, event-driven architecture.

Use a 1 ms SysTick timebase for application timing.

### STM32F103RET6 scheduling

Use a pinned FreeRTOS-Kernel release with the GCC ARM_CM3 port. Start with
one application task and the idle task. The application task runs the existing
cooperative services in order and owns playback, loader, cache and update
state. Preserve loader exclusion during maintenance. Keep kernel calls in
`Core`; pass wrap-safe millisecond timestamps to portable `App` services.

Enable static allocation and disable dynamic allocation. Provide static
storage for both tasks, including idle, and all kernel objects. Link no heap.
Start with software timers and tickless idle disabled.

Give the kernel sole ownership of SysTick at 1 kHz, SVC and PendSV. Bound
startup waits independently of the scheduler. When no work is pending, the
application task may wait for a notification or the next tick. Treat queues
as the source of pending work; do not delay every service pass by a tick.
Service the watchdog only after application progress, not from idle or tick.

Keep WS2812 DMA refill in an ISR above the kernel syscall priority ceiling.
It must not call FreeRTOS. Verify the 30 microsecond half-buffer deadline
under load, including interrupt masking. Only interrupts at kernel-safe
priorities may call permitted `FromISR` APIs.

Start the scheduler only after clock selection. Set `configCPU_CLOCK_HZ` to
`SystemCoreClock`, not a constant: a 1 kHz tick needs SysTick LOAD 71999 on
the 72 MHz PLL and 7999 on 8 MHz HSI when using the core clock.

Use PRIGROUP 3 and `configPRIO_BITS = 4`. CMSIS takes the logical priorities
below. Shift the FreeRTOS priority constants left by four bits exactly once.

| Interrupt or limit | Logical | Encoded | Constraint |
|---|---:|---:|---|
| DMA1 channel 2 | 2 | 0x20 | No kernel calls |
| Maximum syscall priority | 5 | 0x50 | `configMAX_SYSCALL_INTERRUPT_PRIORITY` |
| USART1 | 6 | 0x60 | Only permitted ISR APIs |
| PendSV and SysTick | 15 | 0xF0 | `configKERNEL_INTERRUPT_PRIORITY` |

Enable `configASSERT` and `configCHECK_FOR_STACK_OVERFLOW = 2`. The overflow
hook must stop watchdog refresh and put PA8 into a safe LOW state without
blocking or relying on a damaged task stack. LOW alone does not clear
latched pixels: send a black frame on recovery once the transport is safe.

### STM32F103C8T6 reference loop

The v0.0.1 bare-metal loop is illustrated below:

```c
int main(void)
{
    System_TickInit();
    Board_Init();

    Button_Init();
    Eeprom_Init();
    WS2812_Init();
    Scenario_Init();

    while (1)
    {
        uint32_t nowMs = System_GetTick();

        Button_Process(nowMs);
        Scenario_Process(nowMs);
        Effects_Process(nowMs);
        WS2812_Process(nowMs);
    }
}
```

This is a conceptual example rather than a mandatory implementation.

Requirements:

- All normal application processing functions shall return promptly.
- Do not use blocking delays during scenario execution.
- Do not use unbounded busy-wait loops.
- Implement delays using timestamps and state machines.
- Handle system tick counter overflow correctly.
- Limit VM instruction execution per main-loop iteration.
- Keep interrupt handlers short and deterministic.
- Protect shared state accessed by interrupt handlers.
- Use bounded timeouts for peripheral operations.
- Ensure button processing remains responsive during illumination effects.
- Avoid unnecessary interrupt disabling.

The C8T6 reference build does not include FreeRTOS.

## 8. WS2812 communication

The WS2812 uses a single-wire, timing-sensitive communication protocol.

Initial protocol parameters:

| Parameter | Value |
|---|---|
| Data rate | 800 kbit/s |
| Bit duration | 1.25 µs |
| Bits per pixel | 24 |
| Bit order | MSB first |
| Default colour order | GRB |
| Reset interval | Initially 300 µs |
| Idle state | LOW |

Verify timing requirements against the datasheet of the actual WS2812 revision where possible.

### Preferred implementation

Use hardware timer PWM with DMA.

With the confirmed 72 MHz TIM1 input clock, the implemented configuration is:

```c
#define WS2812_TIM_PSC  0
#define WS2812_TIM_ARR  89
#define WS2812_BIT_0    29
#define WS2812_BIT_1    58
```

Resulting nominal timings:

- PWM frequency: 800 kHz.
- Bit period: 1.25 µs.
- Logical zero HIGH duration: approximately 403 ns.
- Logical one HIGH duration: approximately 806 ns.

The driver verifies the active APB2 timer clock before transmission and refuses
a frame in the 8 MHz HSI fallback mode. Any future support for another timer
clock shall derive valid parameters from that active clock rather than assuming
that the timer clock equals the CPU clock.

### DMA strategy

Use the implemented 48-entry circular DMA buffer with half-transfer and
transfer-complete interrupts. Its two 24-slot halves occupy 96 bytes and are
independent of the configured strip length.

Encode RGB framebuffer data into PWM compare values incrementally. Fetch each
GRB byte once and encode a complete 24-slot half without per-slot division so
the 30 microsecond half-buffer deadline is met at 800 kHz. After refilling an
inactive half, verify through the DMA remaining-count register that DMA has not
already entered it.

Requirements:

- Avoid allocating a complete PWM buffer for the entire LED strip unless justified.
- Ensure DMA buffer refill deadlines are met.
- Prevent DMA buffer underruns.
- Ensure correct transmission termination.
- Hold DATA LOW throughout the reset interval.
- Prevent unintended pulses during initialization and transmission termination.
- Prevent framebuffer modification while it is being consumed by the DMA encoding process.
- Report transmission state to the application layer.

Evaluate SPI with DMA as an alternative if timer or DMA mapping makes PWM implementation impractical.

Avoid software bit-banging unless explicitly approved for a temporary hardware diagnostic.

### Driver interface

Provide operations for:

- Driver initialization.
- Setting individual pixels through the portable framebuffer.
- Filling and clearing the portable framebuffer.
- Applying global brightness through the portable framebuffer.
- Starting frame transmission.
- Cooperative timeout and reset-low processing.
- Checking transmission state.
- Obtaining the configured LED count.

The confirmed strip uses GRB channel order. If runtime-configurable channel
order is required by a later hardware variant, add it to the portable encoder
without coupling the framebuffer to STM32 peripherals.

## 9. RGB framebuffer

Use a compact RGB framebuffer requiring three bytes per pixel.

A possible representation is:

```c
typedef struct
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
} RgbColor_TypeDef;
```

The maximum supported LED count shall be configurable at build time.

The actual LED count may be configurable through the EEPROM image header, provided it does not exceed the allocated framebuffer capacity.

Avoid floating-point calculations.

Global brightness scaling should be performed using integer arithmetic without unnecessarily destroying the original framebuffer colour values.

Use a single framebuffer initially.

Introduce double buffering only if measurements demonstrate a clear requirement.

## 10. FT24C04 EEPROM driver

The FT24C04 provides 512 bytes of non-volatile storage.

Implement a dedicated I²C EEPROM driver.

Requirements:

- Correct device addressing.
- Correct memory block selection.
- Correct handling of page boundaries.
- Sequential reads where supported.
- Write-cycle completion detection.
- Bounded ACK polling.
- Peripheral error handling.
- Address-range validation.
- Protection against unintended writes.
- Read-back verification after programming.

Verify the actual FT24C04 datasheet before implementing addressing and page-write logic.

Do not assume that all 24C04-compatible EEPROM devices behave identically.

Back up the original EEPROM contents before performing write operations.

Avoid unnecessary EEPROM writes.

## 11. EEPROM image format

Do not store complete RGB animation frames in EEPROM.

Store compact instructions describing how to generate illumination effects.

Storage format version 1 is finalized in
[`eeprom-image-format.md`](eeprom-image-format.md). It uses a 16-byte header, a
variable-length directory of four-byte offset/length entries, and packed
scenario bytecode. The directory supports 1 through 16 scenarios without
reserving space for unused entries. The header records the storage and
instruction-set versions, pixel and scenario counts, total image length, a
completion marker, and CRC-32/ISO-HDLC.

All multi-byte values are explicitly serialized little-endian. The CRC covers
the header outside its CRC field plus the complete directory and bytecode.
Implementations must not rely on compiler-specific structure padding or
alignment and need not buffer the complete image in SRAM.

### Validation

Validate the entire EEPROM image before execution.

Reject images containing:

- Incorrect magic numbers.
- Unsupported format versions.
- Invalid checksums.
- Invalid scenario counts.
- Out-of-range offsets.
- Invalid scenario lengths.
- Overlapping or otherwise invalid memory regions.
- Unsupported LED counts.
- Truncated bytecode.

Provide a built-in fallback scenario stored in MCU flash.

The controller must remain operational when EEPROM is empty, corrupted or unavailable.

## 12. Scenario virtual machine

Develop a compact, extensible and versioned bytecode instruction set.

The virtual machine should maintain:

- Program counter.
- Current scenario identifier.
- Scenario start and end boundaries.
- Execution state.
- Loop context.
- Timing state.
- Global brightness.
- Active effect context.
- Error state.

The VM execution context shall have a fixed, bounded memory footprint.

### Instruction set version 1

Instruction-set version 1 is finalized in
[`instruction-set.md`](instruction-set.md). It defines exact encodings and
semantics for `END`, `CLEAR`, `FILL`, `SET_PIXEL`, `SHOW`, `WAIT`, `SHIFT`,
`LOOP`, `END_LOOP`, and `BRIGHTNESS`. Multi-byte arguments are little-endian,
loop nesting is limited to four levels, and each interpreter process call may
execute at most 16 instructions.

`LOOP` with zero repetitions represents infinite repetition. `SHOW` and `WAIT`
yield cooperatively; neither may block peripheral servicing. The submitted
framebuffer remains immutable until WS2812 transport completion. Complex native
effects are deferred to a later instruction-set version so version 1 remains
small, deterministic, and fully specified.

### Execution safety

The VM must protect against:

- Invalid opcodes.
- Truncated instructions.
- Out-of-range pixel indices.
- Invalid jump or loop destinations.
- Invalid loop nesting.
- Execution outside scenario boundaries.
- Arithmetic overflow where relevant.
- Infinite execution without yielding.
- Corrupted scenario data.

The VM shall remain interruptible during delays, loops and long-running effects.

An infinite scenario loop must not prevent button processing or peripheral servicing.

## 13. Illumination effect engine

Implement illumination effects incrementally.

Initial effects may include:

- Static colour.
- Alternating colours.
- Running lights.
- Colour shifting.
- Smooth fading.
- Rainbow.
- Random sparkle.
- Snowfall.
- Breathing.
- Christmas-themed colour patterns.

Prefer algorithmically generated effects over stored animation frames.

Effects shall operate as non-blocking state machines.

Each effect shall support:

- Initialization.
- Incremental processing.
- Completion detection.
- Cancellation.
- Configurable parameters.

Use integer or fixed-point arithmetic.

Avoid unnecessarily large lookup tables.

Any pseudo-random number generator shall be lightweight and appropriate for visual effects.

Cryptographic randomness is not required.

## 14. Scenario selection

The physical button shall switch to the next available scenario.

After the last scenario, selection shall return to the first one.

The confirmed S2 button uses active-low PA0 with the internal pull-up. Poll it
from the cooperative main loop and debounce transitions using the system
timebase. The initial implementation requires 20 milliseconds of stable input,
emits one event per press, and requires a stable release before rearming.

When switching scenarios:

1. Cancel the currently running effect.
2. Reset the VM execution context.
3. Safely complete or terminate pending LED transmission.
4. Initialize the framebuffer.
5. Select the next valid scenario.
6. Start scenario execution.

The application must remain responsive regardless of the current scenario.

Long-press functionality may be introduced later.

Persisting the last selected scenario is optional.

Do not write to EEPROM on every button press without considering EEPROM endurance.

## 15. Scenario source language

Develop a simple assembly-like domain-specific language.

Example:

```asm
LOOP 0
    FILL 255 0 0
    SHOW
    WAIT 1000

    FILL 0 255 0
    SHOW
    WAIT 1000
END_LOOP
END
```

Another version-1 example:

```asm
CLEAR
SET_PIXEL 0 0 0 255
BRIGHTNESS 128
LOOP 0
    SHOW
    WAIT 100
    SHIFT 1
END_LOOP
END
```

The source language shall prioritize:

- Human readability.
- Compact compiled representation.
- Straightforward parsing.
- Predictable execution.
- Meaningful validation errors.

Avoid introducing unnecessary general-purpose programming language features.

## 16. Scenario compiler

Develop a Python command-line utility that converts scenario source files into binary EEPROM images.

The compiler shall:

- Parse scenario source files.
- Validate instruction names.
- Validate instruction arguments.
- Validate loop structures.
- Generate compact bytecode.
- Require an explicit target pixel count and use 16 for the confirmed board.
- Generate the EEPROM image header.
- Generate the scenario directory.
- Calculate the integrity checksum.
- Verify EEPROM capacity.
- Produce meaningful compilation errors.
- Report individual scenario sizes.
- Report total EEPROM utilization.
- Generate a binary EEPROM image.

A generated EEPROM image should be exactly 512 bytes, using a documented padding convention.

The compiler and firmware must implement the same instruction-set and storage-format specifications.

Develop a disassembler to inspect and diagnose compiled EEPROM images.

Consider a shared machine-readable opcode definition if it simplifies synchronization between C and Python implementations.

## 17. Scenario uploading

The project shall eventually support scenario deployment without reflashing the MCU firmware.

An optional UART-based communication protocol may be implemented if the hardware exposes suitable pins.

The uploader shall support:

- Reading EEPROM contents.
- Uploading a compiled EEPROM image.
- Validating the received image.
- Programming EEPROM.
- Reading back programmed data.
- Verifying image integrity.
- Reporting errors.

During EEPROM updates, prevent execution of partially written scenario data.

Consider power-loss recovery during image programming.

Given the limited EEPROM capacity, version 1 uses a completion marker written
last, CRC verification, and a built-in fallback scenario instead of a complete
redundant image. The exact storage ordering is defined in
[`scenario-updating.md`](scenario-updating.md). Version-1 byte-stream framing
and its backup-confirmation barrier are defined in
[`upload-protocol.md`](upload-protocol.md). The portable command processor that
connects those commands to bounded reads and `ScenarioUpdater` is described in
[`upload-command.md`](upload-command.md). The dependency-free POSIX host client
and durable backup workflow are described in
[`scenario-uploader.md`](scenario-uploader.md).

The upload UART pin assignment is confirmed as default-mapped USART1 on PA9
(TX, Header 1 pin 15) and PA10 (RX, Header 1 pin 14), using 3.3 V logic. A
bounded interrupt-driven byte transport and backup-gated XMUP service are
active in normal firmware. Explicitly authorized updates remain paused after
confirmation until playback has stopped through a completed black frame and
100 ms hold. Portable lifecycle logic bounds that transition to five seconds
and cancels only before the first write if output cannot stop safely. The loader
keeps a read-only storage descriptor and is not serviced while maintenance owns
EEPROM, while the upload service alone owns the bounded write callback and
restarts validation at a terminal state. Missing lifecycle callbacks preserve
read/playback operation but cannot release update maintenance.

## 18. Host-side simulator

Develop a host-side simulator at a later stage.

The simulator shall interpret the same compiled bytecode as the embedded firmware.

Prefer compiling the same portable C virtual machine for both STM32 and the host environment.

Do not maintain independent VM implementations unless there is a compelling reason.

The simulator should eventually support:

- Visual representation of LED pixels.
- Scenario selection.
- Adjustable simulation speed.
- Frame-by-frame execution.
- VM instruction tracing.
- Bytecode debugging.
- Invalid-image testing.

The simulator must not become a dependency of the embedded firmware.

## 19. Resource management

The following hardware limits are mandatory:

| Resource | C8T6 (v0.0.1) | RET6 port |
|---|---:|---:|
| Flash | 64 KiB | 512 KiB |
| SRAM | 20 KiB | 64 KiB |
| External storage | 512 bytes EEPROM | 8 MiB NOR |
| CPU frequency | 72 MHz | 72 MHz |
| Dynamic memory allocation | None | None |
| RTOS | None | Static FreeRTOS |

Do not treat the entire available SRAM as application buffer space.

Reserve sufficient memory for:

- Main stack (MSP), used for startup and then interrupt handling on RET6.
  The initial 1 KiB reservation is provisional. Check nested interrupt and
  handler call depth separately from task stack measurements.
- Static task stacks and kernel objects on RET6. Record application and idle
  minima under load with `uxTaskGetStackHighWaterMark` in StackType_t units.
- Global variables.
- Peripheral driver state.
- RGB framebuffer.
- DMA buffer.
- Fixed 512-byte EEPROM image cache.
- VM execution context.
- Effect execution context.

The embedded version-1 VM shall execute from a fixed 512-byte SRAM image cache,
not from repeated I²C instruction reads. Load the cache cooperatively in bounded
chunks, then validate and execute the same immutable bytes. Include the cache in
static SRAM reporting.

### Resource verification

For every firmware build:

- Generate a linker map file.
- Report flash utilization.
- Report static SRAM utilization.
- Report configured stack reservation.
- Report remaining memory.
- Fail the build if configured resource limits are exceeded.

During hardware testing:

- Measure stack consumption.
- Measure DMA interrupt execution time.
- Measure DMA refill latency.
- Measure LED frame transmission time.
- Measure button response latency.
- Verify signal timing using available measurement equipment.

Document measured results separately from theoretical estimates.

## 20. Repository structure

The established layout is shown below. Directories marked *planned* do not
exist yet.

```text
xmas-illumination/
├── AGENTS.md
├── README.md
├── LICENSE
├── Makefile
├── .gitignore
├── .vscode/                  maintainer-owned editor configuration
├── startup_stm32f103xe.s
├── stm32f103retx_flash.ld
├── Drivers/FreeRTOS-Kernel/  pinned upstream kernel and Cortex-M3 port
├── Drivers/CMSIS/            imported CMSIS headers (upstream style)
├── Core/                     hardware-dependent code
│   ├── Inc/                  board_config.h, main.h, drivers
│   └── Src/                  main.c, system, interrupts, drivers
├── App/                      portable application logic
│   ├── Inc/                  framebuffer, effects, VM, image
│   └── Src/
├── Tests/                    host-side unit tests
├── tools/
│   ├── scenario_compiler.py
│   ├── scenario_disassembler.py
│   ├── scenario_uploader.py  XMUP serial backup/upload client
│   └── simulator/            planned
├── scenarios/
│   ├── red-green-blue.asm
│   ├── christmas-lights.asm
│   ├── rainbow-breathe.asm
│   └── snowfall.asm
└── docs/
    ├── CONCEPT.md
    ├── DEVELOPMENT_RULES.md
    ├── NAMING_CONVENTIONS.md
    ├── hardware.md
    ├── architecture.md       planned
    ├── instruction-set.md
    ├── eeprom-image-format.md
    ├── scenario-compiler.md
    ├── scenario-disassembler.md
    ├── scenario-updating.md
    ├── scenarios.md
    ├── memory-budget.md      planned
    └── testing.md            planned
```

Hardware-dependent drivers (WS2812, FT24C04, button) belong in `Core`. The
portable VM, framebuffer, effects and image validation belong in `App` and must
not include STM32 or CMSIS headers.

Inspect the existing workspace before creating or reorganizing files.

Avoid unnecessary directory hierarchies for small modules.

## 21. Testing strategy

Implement host-side tests wherever possible.

Test cases shall include:

- Valid bytecode execution.
- Invalid opcodes.
- Truncated instructions.
- Invalid pixel indices.
- Nested loops.
- Infinite loops.
- Scenario cancellation.
- Timing counter overflow.
- Invalid EEPROM headers.
- Corrupted checksums.
- Invalid directory entries.
- EEPROM capacity overflow.
- Compiler and disassembler consistency.
- Framebuffer operations.
- Brightness scaling.

Use deterministic test inputs.

Provide hardware tests for:

- System clock.
- GPIO.
- SysTick cadence (on RET6, verify the kernel tick on PLL and HSI).
- Button handling.
- I²C communication.
- EEPROM addressing.
- WS2812 signal timing.
- DMA transmission.
- Individual pixel addressing.
- Scenario switching.

Do not proceed to complex application functionality before establishing reliable hardware communication.

## 22. Development roadmap

### Phase 1 — Hardware investigation

- Confirm PCB connections.
- Identify SWD pins.
- Identify the oscillator configuration.
- Identify EEPROM I²C connections.
- Identify the WS2812 DATA connection.
- Identify the button GPIO.
- Identify available UART pins. Confirmed: USART1 PA9/PA10 on Header 1.
- Confirm supply voltages.
- Establish debugger communication.
- Back up original firmware where readout protection permits.
- Back up original EEPROM contents.

Do not disable MCU readout protection without explicit approval. Doing so may erase the original firmware.

### Phase 2 — Project initialization

- Establish repository structure.
- Configure the ARM toolchain.
- Configure the Makefile build.
- Integrate CMSIS and STM32CubeF1 drivers as appropriate.
- Configure startup code and linker script.
- Establish a minimal buildable firmware.
- Establish flashing and debugging procedures.
- Verify clock configuration.
- Establish the initial memory budget.

### Phase 3 — WS2812 driver

- Configure timer PWM.
- Verify pulse timing.
- Configure DMA.
- Implement the reusable DMA buffer.
- Test transmission termination and reset timing.
- Illuminate the strip in red, green and blue.
- Test individual pixel addressing.
- Verify signal integrity.
- Measure resource consumption.

### Phase 4 — EEPROM and button

- Implement EEPROM read operations.
- Verify addressing.
- Back up original EEPROM contents.
- Implement and test write operations after approval.
- Implement button handling.
- Implement button debouncing.
- Verify non-blocking application execution.

### Phase 5 — Scenario engine

- Finalize the instruction-set specification.
- Finalize the EEPROM image format.
- Implement the portable virtual machine.
- Implement the scenario compiler.
- Implement the scenario disassembler.
- Implement host-side unit tests.
- Integrate the VM with the embedded application.
- Implement scenario selection.
- Implement fallback behaviour.

### Phase 6 — Advanced functionality

- Implement additional illumination effects.
- Implement scenario uploading.
- Implement the host-side simulator.
- Optimize resource utilization.
- Complete documentation.
- Perform extended stability testing.

## 23. Documentation requirements

Maintain documentation alongside implementation.

Document:

- Confirmed hardware characteristics.
- PCB pin assignments.
- Clock configuration.
- Timer and DMA configuration.
- EEPROM addressing.
- Instruction-set specification.
- EEPROM binary format.
- VM execution semantics.
- Resource budgets.
- Measured resource consumption.
- Build instructions.
- Flashing instructions.
- Debugging procedures.
- Hardware testing procedures.
- Architectural decisions.
- Known limitations.

Clearly distinguish confirmed facts, assumptions, proposed designs and measured results.

Use Markdown for project documentation.

## 24. Development rules for coding assistants

See also [`AGENTS.md`](../AGENTS.md) and
[`DEVELOPMENT_RULES.md`](DEVELOPMENT_RULES.md).

- Inspect the existing workspace before modifying files.
- Preserve existing user changes.
- Do not invent hardware details.
- Limit FreeRTOS to the RET6 scheduling model in §7.
- Do not migrate beyond the approved RET6 target.
- Do not exceed documented hardware limits.
- Do not introduce dynamic memory allocation.
- Do not introduce unnecessary dependencies.
- Do not perform destructive hardware operations without explicit approval.
- Do not overwrite original firmware or EEPROM contents without authorization.
- Do not implement the entire project in a single iteration.
- Prefer small, independently testable implementation steps.
- Explain significant architectural decisions.
- Report assumptions, blockers and limitations.
- Keep documentation synchronized with implementation.
- Report build and test results after each implementation stage.

## 25. Initial assignment

Begin by inspecting the existing workspace.

Do not implement the complete firmware yet.

Perform the following initial tasks:

1. Review this project specification.
2. Evaluate the feasibility of the proposed architecture.
3. Identify missing hardware information.
4. Evaluate STM32F103C8T6 timer and DMA capabilities.
5. Propose a memory-efficient WS2812 transmission strategy.
6. Evaluate the proposed EEPROM layout and identify possible improvements.
7. Propose an initial flash and SRAM budget.
8. Review the proposed repository structure.
9. Identify technical risks and potential implementation difficulties.
10. Create an initial `AGENTS.md` containing project-specific development rules.
11. Prepare initial architecture documentation.
12. Produce a phased implementation plan.

Present the proposed architecture, assumptions, memory budget and implementation plan for discussion.

Wait for approval before proceeding with firmware implementation.

The project shall be developed incrementally, with each major component verified on physical hardware before proceeding to the next stage.
