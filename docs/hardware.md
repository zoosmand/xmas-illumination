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

## User button

The onboard S2 user button is connected from PA0 directly to ground and is
active low. This matches both the STM32 Smart V2.0 reference and the original
schematic. No external pull-up is shown. A target input-bias test configured
PA0 first with the STM32 internal pull-down and then with the internal pull-up;
the sampled level followed each internal bias, confirming that no strong
external pull resistor drives the released input. Production firmware therefore
configures PA0 as input with the internal pull-up enabled.

A read-only raw-level diagnostic sampled the released button HIGH. Four
physical presses, including a final approximately 2.6-second hold, produced
four HIGH-to-LOW press edges and four LOW-to-HIGH release edges. The input was
HIGH after the final release. Heartbeat and watchdog servicing continued during
the test.

Button polling runs in the cooperative main loop. Portable debounce state
requires 20 milliseconds of unchanged input before accepting a transition,
reports one event on a stable press, does not repeat while held, and requires a
stable release before another event. Scenario switching is intentionally not
implemented yet.

## Upload UART

The selected upload transport is the default, non-remapped USART1 pin pair. The
STM32 Smart V2.0 reference routes both MCU pins directly to Header 1, and the
installed board matches that reference. This assignment avoids every currently
used peripheral and preserves the SWD debugger.

| Signal | MCU function | Physical connection | Direction |
|---|---|---|---|
| XMUP TX | PA9 / USART1_TX | Header 1 pin 15 | Board to host adapter |
| XMUP RX | PA10 / USART1_RX | Header 1 pin 14 | Host adapter to board |
| Ground | GND | Board ground header | Common reference |

USART1 remains in its default mapping; `USART1_REMAP` must remain clear. PA8 is
the neighboring WS2812 output but is a separate GPIO and timer function. PA11
and PA12 remain the USB D-/D+ pair. PA13 and PA14 remain SWDIO/SWCLK, so normal
upload traffic does not conflict with the attached J-Link.

A live-target loading check was performed without flashing diagnostic firmware.
The core was halted through SWD, the original GPIOA registers were recorded,
and only PA9/PA10 were temporarily configured as inputs with the STM32 internal
pull resistor. With both pull-ups selected, `GPIOA_IDR = 0x0000DEFD` and PA9/PA10
both read HIGH. With both pull-downs selected, `GPIOA_IDR = 0x0000D8FD` and both
read LOW. This shows that neither selected signal has a strong external driver
or board pull resistor. The exact original values `GPIOA_CRH = 0x88844442` and
`GPIOA_ODR = 0x0000A001` were restored before the core was resumed. Target
reference voltage was 3.293 V. No Flash or EEPROM write occurred.

The electrical interface is 3.3 V UART logic, 115200 baud, 8 data bits, no
parity, one stop bit, and no hardware flow control. Connection rules are:

- connect adapter RX to Header 1 pin 15 / PA9;
- connect adapter TX to Header 1 pin 14 / PA10;
- connect adapter ground to board ground;
- use a host adapter whose TX output is 3.3 V logic;
- do not connect RS-232 voltage levels or a 5 V UART TX signal;
- do not connect the adapter's VCC/power output; the controller remains powered
  from its normal regulated supply.

USART1 uses PCLK2. At the confirmed 72 MHz PCLK2, 115200 baud has the exact
oversampling-by-16 divisor 625 and `USART_BRR = 0x0271`. In bounded HSI fallback,
PCLK2 is 8 MHz; divisor 69 gives `USART_BRR = 0x0045`, approximately 115942 baud
(+0.64 percent). A future driver must derive BRR from the active runtime clock,
not assume either value. USART1 DMA TX/RX requests map to DMA1 channels 4 and 5,
which do not conflict with the WS2812 DMA1 channel 2 assignment, but the driver
architecture remains a separate issue.

The pin assignment, unloaded electrical behavior, and physical bidirectional
byte path are confirmed. A temporary diagnostic exchanged 5,380 exact binary
bytes through `/dev/cu.usbserial-0001` and a separate 512-byte binary payload
through `/dev/tty.usbserial-0001`, with exact banners, matching target counters,
and zero transport errors. Production firmware was restored afterward with the
USART1 clock disabled. The bounded driver configures PA10 with the internal
pull-up required for idle HIGH, but normal `main` does not initialize it yet;
XMUP parser/command integration remains separate work.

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
default. The normal scenario path remains structurally read-only. On issue #34,
the maintainer explicitly authorized installation and verification of the first
compiler-generated scenario image; write support was enabled only in a temporary
diagnostic firmware and removed when production firmware was restored.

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

The pre-write backup is stored outside the repository with the hardware-test
logs. Its first 32 bytes contain values `0x00` through `0x1F`; the remaining
bytes are `0xFF`. It was captured again and matched this SHA-256 before the
maintainer-authorized issue #34 write. The first compiler-generated image
installed was the committed red-green-blue example, with complete 512-byte
SHA-256:

```text
e1915b91b2245dbe1edce00b1e705523655ec8fc7e37f54ff80362dee994bca0
```

Normal firmware now services a cooperative scenario-image loader after button,
heartbeat, and WS2812 processing. The loader performs at most one read of at
most 16 bytes per main-loop pass and retains a fixed 512-byte SRAM cache. On the
EEPROM contents at that stage it read exactly the first 16 bytes (`0x00`
through `0x0F`), then
stopped with `SCENARIO_IMAGE_STATUS_INVALID_MAGIC` without reading a body. The
storage result remained `STORAGE_STATUS_OK`; SysTick advanced beyond 3 seconds,
WS2812 remained idle with zero transfer errors, and the watchdog remained
active. This was a read-only test and did not alter the backed-up EEPROM image.

With the portable VM integrated, the same invalid EEPROM header selected the
flash-resident fallback scenario. Target state inspection after 3.5 seconds
showed the VM running the infinite fallback loop at loop depth one, brightness
255, and a 500 ms cooperative wait with no VM error. WS2812 remained healthy
with zero transfer errors while frames alternated between dim red and black.
SysTick, heartbeat, button polling, and watchdog servicing remained active.

A subsequent visual scenario-selection test confirmed that all 16 pixels now
respond, including pixel 1. The fallback alternates dim red and black every
500 ms. Pressing S2 once sends black, holds it for 100 ms, and leaves the strip
off; the next press performs the same black transition and restarts blinking.
Repeated presses toggled cleanly without stopping the heartbeat or animation.
The earlier pixel-1 symptom is therefore considered intermittent hardware
behaviour rather than a permanent exception; firmware still contains no
pixel-specific workaround.

The first compiler-generated EEPROM scenario was subsequently installed with
explicit maintainer authorization. An exact two-byte final loader read exposed
I2C issue #36, so a harmless initial `CLEAR` was added to proceed with target
verification while the driver was corrected. The rewritten image was verified
byte-for-byte, the production loader reported `SCENARIO_LOADER_STATUS_VALID`,
and the maintainer confirmed that all pixels run the intended red-green-blue
cycle at one-second intervals. Issue #36 then corrected the STM32F1 two-byte
receive ordering and verified 6,000 two-byte reads against matching three-byte
reads with no mismatch or transfer failure. Issue #38 extended the same
PRIMASK-preserving EV6_3 protection to one-byte and longer-read tails. A
read-only matrix of 16,000 reads of lengths 1, 3, 4, and 16 across both EEPROM
blocks completed with zero status failures, byte mismatches, or interrupt-mask
preservation failures. The normal scenario loader remains structurally
read-only; only the separately gated XMUP maintenance service can reach the
bounded EEPROM page-write transport.

The recorded compiler-generated image sequence is:

1. The red-green-blue image above was installed with SHA-256
   `e1915b91b2245dbe1edce00b1e705523655ec8fc7e37f54ff80362dee994bca0`.
2. On 2026-12-09, rainbow-flow was installed by a maintainer-authorized
   temporary J-Link diagnostic. The operation first backed up the exact
   red-green-blue image, programmed data with marker `0x00`, committed `0xA5`
   last, reported zero verification mismatches, read back the exact compiled
   image, and restored production firmware. It is documented in the
   [PR #43 follow-up comment](https://github.com/zoosmand/xmas-illumination/pull/43#issuecomment-7545228673)
   and the external `eeprom-rainbow-flow-20261209-102940` evidence directory,
   but did not have a dedicated issue. The installed one-scenario image had
   SHA-256
   `79176fc5252676983bd3605d1f8473888cf9a60ab22399402cb735efdba5b1b9`.
   Issue #74 later confirmed it through read-only XMUP and matched it to a fresh
   compilation of the preserved local source exactly.
3. Issue #78 activated the production backup-gated write path using that same
   rainbow-flow image. A normal authorized upload first produced an exact
   durable backup and exact committed read-back. A controlled reset after
   marker invalidation then left only completion-marker address `0x0B` changed
   to `0x00`, yielding SHA-256
   `bdcb9d1dc86e43d93d5575f6d81dbfa18bc8f3529b3d90f6339644230aa20349`.
   Normal validation rejected that state. A second authorized upload durably
   backed up the exact marker-zero bytes, restored rainbow-flow marker-last,
   and verified the original `79176fc...` image byte-for-byte.
4. The current mist image described below was uploaded later by the maintainer.

The currently installed image was confirmed by the maintainer as an intended
XMUP upload of the local mist scenario with `SHIFT 1`. It is a valid 512-byte,
16-pixel image containing one 100-byte scenario, with 120 bytes used and
complete SHA-256:

```text
989389a17b16778863c08de3c86aae9ee69f641968433e31162103bdaf872c64
```

Issue #82 observed this image through two identical read-only XMUP reads and did
not write or replace it. The installed bytes correspond to the earlier local
mist revision with `SHIFT 1`. Issue #90 later replaced the invalid local draft
with a substantially redesigned slow floating-mist scenario; that new source
has a different image hash and has not been installed on the target.

## WS2812 strip

The external strip has 16 pixels. Its DIN wire is physically connected directly
to PA8 on Header 1 pin 16. There is no series resistor, pull-down, level shifter,
or inversion stage between the MCU and DIN. The strip is powered from the
regulated 5 V source rather than through the board's AMS1117, and its ground is
connected to the MCU board ground.

The pixel packages have no accessible identifying label, so the exact WS2812
revision remains unknown. Operation from a 3.3 V DATA signal while powered at
5 V has been demonstrated in a different project, but signal margin must still
be verified on this target. Some WS2812 revisions specify an input-high
threshold above 3.3 V at a 5 V supply. Add a level shifter if timing or
temperature testing shows unreliable recognition. An approximately 330 ohm
series resistor near the source also remains recommended for signal integrity.

Historical firmware in the sibling `stm32-f103-tmpl` repository independently
uses PA8 with TIM1 channel 1 and DMA1 channel 2. The STM32F103 mapping is:

| Function | Mapping |
|---|---|
| GPIO alternate function | PA8 |
| Board connection | Header 1 pin 16 directly to strip DIN |
| Timer output | TIM1_CH1, no TIM1 remap required |
| Timer input clock | 72 MHz in the confirmed clock tree |
| DMA request | TIM1_CH1 to DMA1 channel 2 |
| Pixel count | 16 |
| Colour order | GRB confirmed; pixel 1 was previously intermittent but responded normally in the latest test |

Before the production driver was added, PA8 remained in its reset
input-floating mode and two non-driving target samples read the pin low.
Because there is no explicit pull-down, the production driver presets the GPIO
output latch low before selecting alternate-function push-pull mode, returns
PA8 to push-pull LOW after every frame, and keeps DATA low while idle.

A temporary one-shot hardware diagnostic used TIM1_CH1 at 800 kHz and DMA1
channel 2 to transmit a complete 16-pixel frame. It used a 90-tick period at
72 MHz, with compare values 29 and 58 for logical zero and one, then returned
PA8 to push-pull LOW. The first four requested colours were red, green, blue,
and white; pixels 2–4 displayed green, blue, and white correctly and pixels
5–16 remained off. This verifies timer PWM, DMA sequencing, GRB encoding,
frame propagation, and reset/idle handling on the physical strip.

Pixel 1 did not follow later colour changes. With identical red commands sent
to pixels 1–4, pixel 1 stayed green while pixels 2–4 displayed red. With
identical green commands, pixel 1 remained green while pixels 2–4 changed to
green. The stable failure is isolated to the first package and is treated as a
likely defective pixel rather than a transport failure. Production code does
not add protocol exceptions for it; replacement or bypass is a hardware matter.
The original full-frame diagnostic was temporary and was not retained.

### Production WS2812 transport

The production transport uses the same verified timer values but does not
allocate a complete strip waveform. A 48-entry circular array of 16-bit compare
values is divided into two 24-slot halves. DMA1 channel 2 requests are generated
by TIM1_CH1 compare events. Half-transfer and transfer-complete interrupts
refill the inactive half from the RGB framebuffer, in GRB order and MSB first.
The DMA array therefore occupies 96 bytes regardless of the strip length.

The first compare value is loaded directly into TIM1_CCR1; the circular DMA
stream begins with the second bit. On RET6 the final update event loads
the first compare and resets CNT to zero. At zero, PWM1 is already HIGH
even with the counter stopped. Masking interrupts alone still adds the GPIO
handoff-to-enable interval to pixel zero's green MSB. The driver now parks
CNT at ARR (89), beyond both compares (29 and 58), before connecting PA8.
The pin stays LOW until the first timer tick wraps CNT to zero. Only the
first falling edge requests the next bit from DMA.

Regression check: with PA8 initially LOW, sample GPIOA_IDR bit 8 after the
alternate-function handoff but before CEN, for both first-compare values.
Require LOW, CNT=89 and CEN=0. Check the first rising edge and the 29/58-tick
HIGH widths at strip DIN with a scope; a capture starting at CEN alone cannot
exclude an early rising edge.

Because each half contains exactly 24 slots,
the terminating zero-duty entry falls at a half boundary for every whole-pixel
frame. The corresponding DMA interrupt stops TIM1 and DMA after the final data
bit has gone low. `WS2812_Process()` uses a strict millisecond-tick comparison,
so PA8 remains low for at least one full millisecond and at most two before the
driver returns to idle. This exceeds the initial 300 microsecond reset
requirement despite the coarse timebase. A similarly bounded five-to-six
millisecond cooperative timeout forces TIM1, DMA, and PA8 to a safe low state
if completion is not observed. A target test with the DMA interrupt deliberately
disabled cleared the DMA enable bit, configured PA8 as push-pull output, left
its output latch low, incremented the transfer-error counter, and automatically
returned to idle after the fault reset interval. Re-enabling the DMA interrupt
and submitting another frame then completed successfully while the watchdog
remained serviced.

A framebuffer passed to `WS2812_StartFrame()` remains owned by the transport
until `WS2812_IsBusy()` becomes false and must not be modified during that
interval. The portable half planner fetches each GRB byte once and emits the
23 trailing bits of one pixel plus the first bit of the next without per-slot
division. DWT instrumentation measured a maximum of 547 cycles, approximately
7.6 microseconds at 72 MHz, for a production refill against the 30 microsecond
half-buffer deadline. After every refill, the driver checks DMA1_CNDTR and
reports a transfer error if DMA has already entered the half just written.

A target diagnostic using the production interrupt-driven implementation
displayed red, green, blue, and white on physical pixels 2 through 5 while
leaving pixels 6 through 16 off; the known defective first pixel remained the
only hardware exception. The frame entered reset state at tick 1 and returned
to idle at tick 2, DMA flags were clear, the transfer-error count remained zero,
the watchdog remained serviced for a five-second observation, and no watchdog
reset flag was recorded. Diagnostic code was not retained in the normal
firmware.

The driver checks the runtime APB2 timer clock before each frame. It accepts the
verified 72 MHz PLL tree and rejects the 8 MHz HSI fallback rather than emitting
invalid WS2812 timing. A forced fallback target test reported
`SystemCoreClock = 8000000`, `RCC_CFGR = 0`, `WS2812_STATUS_CLOCK_ERROR`, and
`WS2812_RESULT_CLOCK_ERROR`; DMA remained inactive and the watchdog continued
to be serviced. The normal firmware initializes the transport and services its
cooperative state without forcing a permanent illumination pattern.

The linked normal firmware grew from 1,496 to 2,536 bytes in the `size` text
column and from 1,580 to 1,700 bytes of reported SRAM compared with the issue
#20 baseline. Actual `.bss` grew from 40 to 160 bytes; the driver includes a
96-byte DMA compare array plus state and alignment. Because the normal main loop
does not yet submit a frame, section garbage collection omits
`WS2812_StartFrame()` and its generic single-slot encoder path. Those object
sections total approximately another 556 bytes before final link-time garbage
collection and must be included in the resource budget of the first frame
producer. The linker continues to reserve approximately 1.5 KiB for the
combined heap/stack area; this firmware uses no dynamic allocation, and target
stack high-water usage has not yet been instrumented.
