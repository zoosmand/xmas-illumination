# Porting v0.0.1 to STM32F103RET6 with FreeRTOS

**Status:** Proposed implementation plan ([#95](https://github.com/zoosmand/xmas-illumination/issues/95)).
The deliverable is the existing illumination controller running on the RET6
board. Change how the firmware is scheduled, not how scenarios execute.
Keep the tagged C8T6 release as the reference for regression testing.

## Scope and prerequisites

The current `AGENTS.md`, [project concept](CONCEPT.md) and
[development rules](DEVELOPMENT_RULES.md) prohibit an RTOS. Before importing
or enabling FreeRTOS, review and merge a RET6-specific amendment to all three.
Retain static allocation, bounded processing, the 1 ms timebase and the
`App`/`Core` boundary. This plan alone does not change those rules.

Use the [RET6 hardware baseline](hardware-ret6.md) and the read-only SPI
results from issues #92 and #94. The RET6 limits are 72 MHz, 512 KiB Flash
and 64 KiB SRAM. Do not rely on additional memory. The board has 20 pixels,
a PB11 active-low heartbeat, USART1 for XMUP and an 8 MiB W25Q64 on SPI1.
Scenario selection moves from the physical button to an XMUP request.

Preserve the 512-byte version-1 image, existing tools and scenarios, VM
instruction set, four nested loops and 16-instruction processing budget.
Do not expand the image format or redesign effects as part of this port.

## Scheduling and ownership

Start with **one statically allocated application task** plus the kernel idle
task. Run the existing cooperative service sequence inside the application
task. This preserves the order of player, loader and uploader operations and
avoids sharing their state across tasks. Do not create a task per driver.

- Keep FreeRTOS headers, startup, interrupt handlers and scheduling adapters
  outside `App`. Pass elapsed time to portable modules as `uint32_t` milliseconds.
- Use a 1 kHz kernel tick and one SysTick owner. Map SVC, PendSV and SysTick to
  the Cortex-M3 port. Audit existing timeouts, including pre-scheduler startup;
  never wait for a tick that is not running. Preserve wrap-safe arithmetic.
- Wake the application task on work notifications or a deadline no later than
  the next tick. Treat notifications as wakeups, not byte counts. Drain the
  existing queues in bounded batches and recheck pending work before sleeping.
  Do not impose a 1 ms delay after every service pass.
- Keep TIM1/DMA waveform refill in its interrupt, above the kernel syscall
  priority ceiling, with no kernel calls. At 800 kbit/s a 24-slot half-buffer
  lasts only 30 microseconds. Never defer refill to a task. Keep the submitted
  framebuffer immutable until the transport releases it.
- Keep USART1 RX/TX interrupts and static queues. Only interrupts at permitted
  priorities may call `FromISR` APIs. Verify NVIC priority grouping, implemented
  priority bits and kernel interrupt masks. Audit existing PRIMASK sections.
- Service the watchdog only after the application has made progress, never
  from the tick or idle hook. Bound each peripheral operation independently.
- Allocate task stacks, control blocks, queues and buffers statically. Disable
  dynamic allocation, software timers and tickless idle initially. Link no heap
  implementation. Enable assertions and stack-overflow checks in test builds.

## Milestone 1 — Platform and playback

### 1. Establish the build target

After the policy amendment, import the unmodified vendor `stm32f103xe.h` and
high-density GCC startup. Select `STM32F103xE` in the Makefile. Use a linker
script with Flash at `0x08000000`, SRAM at `0x20000000` and initial MSP at
`0x20010000`. Exclude the old button and EEPROM drivers from the active target.

**Verify:** Inspect vectors, section addresses, startup initialization and
link map. Build from clean sources and run the existing host tests. No board
programming is needed for this step.

### 2. Integrate FreeRTOS and bring up the board

Pin a reviewed FreeRTOS-Kernel release and record its upstream source and
license. Build the GCC ARM_CM3 port and only required kernel sources. Keep
`FreeRTOSConfig.h` and static idle-task storage in project-owned code.
Set `configSUPPORT_STATIC_ALLOCATION` to 1 and
`configSUPPORT_DYNAMIC_ALLOCATION` to 0.

Preload PA4 HIGH, PA8 LOW and PB11 HIGH before enabling their output modes.
Configure the 8 MHz HSE and PLL ×9, verify the 72/36/72 MHz system/APB1/APB2
clocks and retain controlled clock-failure behavior. Start the scheduler,
heartbeat and watchdog with explicit handling of startup failure.

**Verify:** Check tick cadence, heartbeat polarity, task wakeups, watchdog
recovery and stack margins on target. Confirm the application task blocks
when idle and no allocator is linked.

### 3. Restore 20-pixel playback

Reuse TIM1_CH1 on PA8, DMA1 channel 2, the 96-byte circular waveform buffer
and the existing encoder. Configure a 60-byte RGB framebuffer. Retain the
300 microsecond reset-low interval, output timeout and safe LOW failure state.
Start with compiled-in playback; audit examples for 16-pixel assumptions.

**Verify:** Check GRB order, first and last pixels, black transitions, repeated
frames and recovery. Measure worst-case DMA refill latency under scheduler
activity and verify the 30 microsecond deadline is met.

### 4. Restore XMUP and replace the button event

Keep USART1 on PA9/PA10 at 115200 baud, 8N1. Preserve framing, CRC, tokens,
timeouts and one outstanding request. Keep storage mutation unavailable.
Add a host command and XMUP request equivalent to one button press. Route it
through the existing player transition logic, not directly into the VM.
Reject selection during maintenance. Do not persist the selection.

**Verify:** Run protocol, service and PTY regressions. Exercise fragmented and
back-to-back traffic during playback. Check queue occupancy, dropped bytes,
black transitions and DMA timing under sustained load.

## Milestone 2 — Read-only storage

### 5. Implement SPI1 and W25Q64 reads

Keep SPI1 register access in `Core` and portable command logic in `App`.
Use mode 0, software CS on PA4 and PA5/PA6/PA7 for SCK/MISO/MOSI. Begin at
1.125 MHz with a 72 MHz peripheral clock divided by 64. Use bounded transfer
steps, timeouts and CS release on failure. Expose only identification, status
and data reads. Do not link NOR mutation commands into this build.

**Verify:** Host-test address serialization, bounds, overflow and timeouts.
On target reproduce JEDEC ID `EF 40 17` and page/sector boundary reads from
#94. Test the final valid address and concurrent playback and USART traffic.

### 6. Specify the NOR container and recovery rules

Propose two independent 4 KiB sectors, each containing versioned metadata,
a generation number, the existing 512-byte image, integrity checks and a
commit record written last. Review the sector addresses before use. Specify
little-endian encoding, CRC coverage, page boundaries, generation wraparound,
ties and incomplete commits. Never erase the active slot during an update.

**Verify:** Use a host NOR model enforcing 256-byte programming pages,
one-to-zero programming and sector erasure. Inject interruption at every
update step, including partial metadata and commit writes. Boot must select
a fully valid image or the built-in fallback, never partial bytecode.

### 7. Connect the read-only loader

Validate both candidates, prefer the newest fully valid image and try the
older candidate if necessary. Publish the cache only after image validation.
Retain bounded retries and built-in fallback when storage is unavailable.

**Verify:** Test empty, corrupt, stale and valid slot combinations on the host.
Verify fallback on unprovisioned hardware. Defer physical valid-slot playback
until an authorized installation supplies a valid image.

## Milestone 3 — Safe updates and release

### 8. Implement and test NOR mutation separately

Implement bounded write-enable checks, aligned sector erase, page splitting,
BUSY polling and readback verification. Use datasheet-based timeouts. Restrict
writes to the approved inactive region. Never issue chip erase or change
protection. A timeout does not imply the device has stopped operating.

**Verify:** Host-test partial writes, stuck BUSY, failed verification and
recovery before any physical erase or program test.

### 9. Integrate the XMUP updater

Retain staging, validation, durable backup confirmation, session binding,
stopped-black ownership, the 100 ms black hold and five-second maintenance
entry bound. Define first installation when no valid slot exists. Exclude
loader and cache processing throughout `STOPPING_PLAYER` and `UPDATING`.
Program and verify the inactive image, commit last, then verify the commit.
Resume validation only after storage ownership can safely return to the loader.

**Verify:** Repeat lifecycle and host transport tests. Exercise disconnects,
failed updates and resets before and after commit. Confirm that the previous
valid image survives interrupted updates and successful updates survive reboot.

### 10. Qualify the integrated firmware

Use the [interrupted-commit qualification and restoration plan](nor-recovery-qualification.md)
before any physical interruption trial. Keep fixture recovery separate from
actual power-loss evidence.

Run cold boots, clock and peripheral failures, long playback, scenario
selection, sustained USART traffic and repeated authorized updates. Record
worst-case task stack use, interrupt stack margin, CPU idle time, DMA latency,
queue occupancy and watchdog behavior. Compare playback and protocol behavior
with v0.0.1. Publish the tested binary hash and hardware evidence for review.

## Verification and authorization gates

- Use a separate issue and `issue-<number>` branch from synchronized `dev` for
  each independently reviewable change. Keep host tests independent of the RTOS.
- Before review run `git diff --check`, `make clean && make` and `make test`.
  Review warnings and report Flash, static SRAM and stack reservations. Avoid
  double-counting statically allocated task stacks already included in BSS.
- Obtain explicit approval before MCU erase or programming. Verify the target
  identity and backup before programming. Do not modify option bytes or RDP.
- Obtain separate operation-specific approval for physical NOR erase/program
  and interruption tests. Preserve required data first. A successful read-only
  diagnostic is not authorization to write.
- Record host and target results separately. Do not mark hardware acceptance
  complete based on a simulator or a clean build alone.
