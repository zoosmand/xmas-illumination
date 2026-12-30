# Integrated controller architecture — future releases

**Planning only (#143).** Keep the current RET6 release focused on reliable
20-pixel playback and installing new scenarios in W25Q64 NOR over USART1.
Neither Ethernet nor a display is required to use the controller. See the
[20-pixel upload guide](scenario-uploader.md#ret6-replace-a-scenario-image).

## Decisions and boundaries

| Function | Decision | Release boundary |
|---|---|---|
| Strip | PA8 TIM1 PWM with DMA; 20 pixels today | Keep frame timing and black transitions independent of I/O. [Longer chains](SCALING_TO_2048_PIXELS.md) are a separate project. |
| Scenario storage | W25Q64FV on SPI1 | Preserve the [two-slot format](nor-slot-format.md), inactive-only updates and backup gate. No new partitions here. |
| Local control | XMUP on USART1 | Keep local maintenance usable without the network or display. |
| Ethernet | **WIZnet W5500 on SPI2** | Dedicated bus, separate from SPI1. Use hardware sockets; bound concurrent connections, transfers and timeouts. |
| Display | **SSD1315 on I²C1** | Show status from a snapshot. Refresh changed regions in bounded steps. Missing or stuck I²C must not stall playback. |
| Network control | **REST over HTTP**, JSON preferred for status and commands | Start read-only. No endpoints, authentication scheme or network write permissions are defined here. MQTT is not required. |
| Memory | **Bounded hybrid approach** | Start with static storage and explicitly shared workspaces. No general heap or change to current allocation rules. |

Before wiring, verify the board routing, SPI2 chip select, reset and interrupt
signals, I²C1 mapping and pull-ups, logic levels, module power, SSD1315 address
and panel geometry. Review DMA channels, interrupt priorities and pin conflicts
against the [RET6 board record](hardware-ret6.md). Preserve PA4–PA10, PB11
(active-low heartbeat), SWD and the crystal connections. Bus choices do not
confirm individual pin assignments.

## One owner for playback and storage

Keep `App/` portable. Put peripheral drivers and FreeRTOS adapters in `Core/`.
Start with the existing application task and idle task. The application task
owns playback, scenario selection, the loader cache and update lifecycle.
USART and future REST handlers submit bounded requests to that owner; the
display reads status, not mutable framebuffers. Do not let a socket callback
start a competing SPI1 transaction or override stopped-black maintenance.

A full request queue must reject work rather than grow. A silent client,
unplugged cable or failed display must not delay a frame or prevent a local
upload. Measure service latency before adding tasks. Keep DMA refill above
the kernel syscall ceiling and outside FreeRTOS calls. Do not feed the
watchdog from network or display activity alone.

For REST, first expose device health, playback and storage status. Review the
contract, access control, transport security, request size, concurrency and
timeouts before adding scenario selection or modification. A network upload
must preserve the same validation, durable backup, explicit confirmation and
uncertain-result handling as local uploads. Do not expose raw NOR writes,
erase, protection changes or recovery through the ordinary API. The W5500
provides TCP/IP sockets, not TLS or application authentication.

## SRAM planning for a single firmware

The STM32F103RET6 has 512 KiB Flash and 64 KiB SRAM. The #137 recovery build
uses 24,272 bytes Flash and 8,888 bytes static SRAM including both task stacks
and kernel objects. After the separate 1,024-byte MSP reservation, 55,624 bytes
remain **before future services and safety margin**. This is not a heap budget.

- Keep task stacks, queues, DMA buffers and other permanent state static.
- Share a workspace only when operations are mutually exclusive. Document
  who owns it, when it is released on error, and which references must expire.
  Never reuse a buffer while a DMA transfer, reply or storage audit owns it.
- If measurements justify it, propose fixed-capacity request slots or a
  bounded temporary arena. Any runtime allocation scheme requires a separate
  policy review against [the project rules](../AGENTS.md) and [the concept](CONCEPT.md).
  Define exhaustion behavior and test it before adoption. No `malloc`,
  `pvPortMalloc` or heap implementation is enabled by this roadmap.
- Use the W5500's own 32 KiB TX/RX memory for socket data. It is not MCU RAM.
  Stream requests and responses through small bounded MCU buffers. Account
  separately for protocol state and message authentication. [D40–D42](scenario-engine-v2/ACCESS.md#revision-of-d37)
  exclude TLS on the RET6.
- Size the display from the actual panel. A monochrome 128 × 64 framebuffer
  would cost 1,024 bytes; a page buffer may suffice. Keep fonts in Flash.
- Two future 2,048-pixel RGB buffers would cost 12,288 bytes. Do not reserve
  them in the current build. Measure overlapping peak use, not just each
  subsystem in isolation.

## Suggested release order

1. **Now:** stabilize strip playback, ordinary NOR replacement, reset selection
   and recovery qualification. Do not require network setup to change a show.
2. **Later:** review wiring and memory limits. Bring up SPI2/W5500 and
   I²C1/SSD1315 separately, then test together while playing and uploading.
3. **Network release:** define and test the REST contract, first read-only.
   Add controls only after reviewing authorization and storage ownership.
4. **Expansion:** qualify larger strips and procedural effects against actual
   CPU, SRAM and electrical limits. Do not assume Ethernet and display costs
   disappear while the strip is transmitting.

For each increment compare the linked map, static SRAM, task and MSP margins,
CPU idle time, queue peaks and worst-case DMA refill against the current 30 µs
half-buffer deadline. Stress slow clients, resource exhaustion, link loss,
display faults and concurrent USART traffic. Verify that local control and
playback recover without lost updates or automatic retries of uncertain writes.
