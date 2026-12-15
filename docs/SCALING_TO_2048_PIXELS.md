# Scaling one WS2812 chain to 2,048 pixels

**Design plan — [issue #128](https://github.com/zoosmand/xmas-illumination/issues/128).**
The current RET6 firmware drives **20 pixels**. Finish the [RET6 port](PORTING_TO_F103RExx.md),
including interrupted-update recovery, hardware qualification and a stable
release, before implementing this plan. No new command, storage address or
wiring change is defined by this document.

## Requirements

- One extendable **5 V WS2812 chain**, one data input. Retain the
  [RET6 board](hardware-ret6.md), PA8/TIM1_CH1, DMA1 Channel 2 and 800 kbit/s.
  Pixel 0 is nearest the controller. Parallel outputs are deferred.
- Configure any integer length `N` from **1 through 2,048** without rebuilding
  or reflashing. Keep 20 for development, target 512 initially, and test 2,024
  as a real installation size distinct from the 2,048 capacity limit.
- Keep the 72 MHz STM32F103RET6 within 512 KiB Flash and 64 KiB SRAM. Use
  static allocation only. Retain the single FreeRTOS application task, idle
  task, 1 ms tick and cooperative services from the [project concept](CONCEPT.md).
- Preserve the frozen `v0.0.1` release and existing version-1 image semantics.
  Do not stretch, truncate or silently patch an incompatible scenario.

The remaining sections propose an implementation and acceptance tests. The
numbers are budgets, not measurements on an extended strip.

## Wire time and scheduling

Each pixel takes `24 / 800,000 = 30 µs`. A frame occupies the data line for
`30 × N µs` **before** reset LOW. The last column is the entire time left per
frame for reset, scheduling and work not overlapped with transmission.

| Pixels | Data time | Proposed target (frames/s) | Remaining time |
|---:|---:|---:|---:|
| 1 | 0.03 ms | 50 | 19.97 ms |
| 20 | 0.60 ms | 50 | 19.40 ms |
| 256 | 7.68 ms | 50 | 12.32 ms |
| 512 | 15.36 ms | 40 | 9.64 ms |
| 1,024 | 30.72 ms | 25 | 9.28 ms |
| 2,024 | 60.72 ms | 15 | 5.95 ms |
| 2,048 | 61.44 ms | 15 | 5.23 ms |

At 2,048 pixels, 30 frames/s is impossible on one chain. Even 15 frames/s
requires measurement under load. Keep the driver's conservative reset LOW
(more than 1 ms, exceeding 300 µs). Lower the render rate rather than shorten
reset, skip safety checks or queue stale frames.

- Replace the fixed 5 ms data timeout in `Core/Src/ws2812.c` with a deadline
  based on the **latched transfer length**: round `30 × N` up to milliseconds
  and add a measured margin for tick quantization, pipeline drain and service
  latency. Bound reset separately. Use 32-bit intermediates and wrap-safe
  elapsed time; test a completion timestamp newer than the task's snapshot.
- The 96-byte circular DMA buffer has two 24-slot halves. The refill deadline
  remains **30 µs** (2,160 cycles at 72 MHz), including interrupt latency.
  At 2,048 pixels and 15 frames/s, budget roughly 30,720 pixel refills/s.
  Measure worst-case masking and ISR time, not just average load. Keep DMA at
  priority 2 with no kernel calls. Refuse output without a valid timer clock.
- Split rendering, shifts, scaling and current estimation into bounded chunks.
  The VM's 16-instruction budget alone does not bound a long pixel operation.
  Resume a pending instruction without repeating its side effects. Keep XMUP,
  storage, heartbeat and progress-gated watchdog service running. Use elapsed
  time for new effects; preserve version-1 `SHOW` completion and `WAIT` timing.

## Frame ownership and SRAM

The VM sees logical RGB indices `0..N-1`, not GPIOs, timers or DMA halves.
Keep rendering and configuration validation in `App/`; keep peripheral and
scheduler adapters in `Core/`.

```text
logical RGB -> brightness and current scaling -> immutable transmit RGB
            -> GRB encoder -> circular PWM/DMA -> PA8 -> pixel 0 ... N-1
```

| Capacity | One RGB payload | Two payloads | Three payloads |
|---:|---:|---:|---:|
| 20 | 60 B | 120 B | 180 B |
| 512 | 1,536 B | 3,072 B | 4,608 B |
| 2,024 | 6,072 B | 12,144 B | 18,216 B |
| 2,048 | 6,144 B | 12,288 B | 18,432 B |

Reserve for **capacity**, not the active count. The #124 provisioning build
uses 8,384 B static SRAM including three 60-byte payloads, the DMA buffer and
1,024/512 B application/idle stacks. Replacing just those payloads with two
maximum-sized ones gives `8,384 - 180 + 12,288 = 20,492 B` before changes to
metadata, alignment, configuration, effect state or caches. Count the separate
1 KiB MSP reservation once. Verify the final map and measure both task stack
minima and MSP margin; do not put frame-sized temporaries on the stack.

Prefer two RGB buffers. Freeze transmit data, length and mode until the
transport releases them. For black transitions, encode `N` black pixels
without a third full-size buffer. **Black data still needs PWM pulses**;
holding PA8 LOW alone cannot clear latched LEDs. Preserve safe LOW on faults,
recovery through black, the 100 ms maintenance hold and 5 s entry bound.
Never treat a failed or incomplete black transfer as successful.

## Configuration and safe resizing

WS2812 does not report its chain length. The operator must supply the actual
length. Use a 16-bit count and indices end to end; validate before narrowing.
Reject zero, values above capacity, arithmetic overflow and out-of-range
regions. Keep physical length independent of the scenario's declared extent.

Propose XMUP operations to read, validate, apply and explicitly persist
length, brightness ceiling and current budget. Specify framing, capability
negotiation, errors and host tooling in a separate review. Do not overload
`STAGE_IMAGE` or implicitly write settings on each change.

1. Validate the entire candidate and scenario compatibility before changing
   playback. Reject concurrent configuration, discovery, maintenance, recovery
   or storage ownership conflicts. Never resize from an ISR.
2. Stop the VM and wait for any retained frame. Send black for the **old**
   length and await completion and reset before shrinking. Otherwise pixels
   beyond the new end can keep their previous colours.
3. Clear the new logical range and transmit black for the **new** length,
   including any extension. Publish only after successful completion. On
   failure retain the last valid settings, report the fault and recover
   through black before resuming; never promise unaddressed LEDs are dark.
4. Restart a compatible scenario through black. Define safe behavior for
   missing or corrupt settings before deployment: do not infer a maximum
   load or start a bright fallback on an unknown installation.

Persistent settings need a separately approved, non-overlapping NOR layout,
explicit little-endian serialization, version, length, CRC, generation and
commit-last recovery. Preserve the last valid record across resets. Test power
loss between applying and saving, including how to clear a previously longer
chain on reboot. Do not repurpose the diagnostic sector or either [scenario
slot](nor-slot-format.md). No new sectors are reserved here.

## Scenario compatibility and rendering

The [version-1 format](eeprom-image-format.md) uses a one-byte pixel count,
a 32-pixel format limit and a 512-byte image. Current RET6 validation requires
exactly 20. A larger framebuffer alone cannot change these limits. Keep v1
validation and its original instruction decoding intact. Reject mismatches
before staging, committing or playing. A 20-pixel image is not a 512-pixel
image merely because the source uses `FILL`.

The [4 KiB library image v2](show-image-v2.md) still uses exact 20-pixel
instruction set v1. Design scalable instructions separately: distinguish
exact-length scenes from length-independent
ones, use 16-bit addressing and define endpoint rounding (including `N = 1`).
Specify bounded image sizes, cache needs and migration before changing the
compiler, disassembler, VM, uploader, [XMUP](upload-protocol.md) or
[backup-gated NOR transactions](nor-upload.md). Never reinterpret old records
or bypass verified backup, inactive-slot selection and commit-last activation.

For long strips, prefer fixed-point effects evaluated from position and elapsed
time over stored frames. For example, the Mist version tested in #127 injected one
sample per 180 ms wait: 512 steps take at least 92.16 s to fill the chain and
the 32-sample pattern repeats. A new effect can render the whole spatial field
from the first frame while retaining a slow, length-independent brightness
cycle. Bound per-pass work and memory before adding layers or palettes.

## Electrical limits

One data chain does **not** imply one power feed. At an illustrative 60 mA per
pixel at full white, 512 pixels draw 30.72 A (153.6 W) and 2,048 draw 122.88 A
(614.4 W) at 5 V. These are planning examples, not measured loads or supply
ratings. Confirm the fitted LED revision, idle load, channel currents, logic
levels and voltage drop. Review distributed power injection, common signal
reference, branch protection, conductors and connectors before extending the
bench strip. Do not assume the MCU board can supply strip current.

Before enabling large-strip output, apply a brightness ceiling, estimate idle
plus channel load over the entire frame, then apply one conservative scale
factor to all channels before DMA ownership. Use at least 32-bit milliamps
and checked wider products. If idle load alone exceeds the budget, reject the
configuration and report the condition: black still consumes power. Apply the
limits to fallback and transitions too. Verify against measured current;
software limiting cannot replace independent electrical protection.

## Delivery and verification gates

Use separate issues and reviewed PRs from synchronized `dev` for each step.

1. **Release the RET6 baseline.** Complete the existing port's recovery and
   timing checks; preserve reproducible firmware, images and hardware evidence.
2. **Transport and buffers.** Host-test 1, 20, 32, 33, 255, 256, 512, 1,024,
   2,024 and 2,048, plus invalid 0 and 2,049. Check first/last GRB slots,
   exact frame length, immutable ownership, tick wrap, stall cleanup and black.
3. **Configuration and power.** Test grow/shrink, invalid settings, interrupted
   saves, incompatible images, limiter rounding and worst-case white frames
   offline. Review electrical limits before connecting longer chains.
4. **VM and tools.** Round-trip v1 fixtures unchanged. Test scalable instruction validation,
   malformed ranges, bounded rendering, backup and recovery before migration.
5. **Effects and qualification.** Compare spatial output and animation duration
   across lengths. On authorized hardware measure first/last pixel behavior,
   reset LOW, DMA latency, frame cadence, stacks, idle time, USART errors and
   watchdog progress during concurrent playback and storage traffic. Record
   actual tested lengths separately from simulated capacity.

No installation, erase, program or interruption test is authorized by this plan.
