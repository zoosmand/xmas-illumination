# USART1 upload byte transport

## Scope

`Core/Src/upload_usart1.c` provides the hardware byte transport for the
confirmed PA9/PA10 XMUP interface. It does not parse XMUP, run upload commands,
change scenario ownership, or enable EEPROM writes. On RET6 the application
task starts `XmupControl` after playback. The USART ISR wakes it on RX queue
entry or line error. Only the application task parses frames and requests
transitions. DMA refill never calls the kernel.

Each pass consumes up to 64 bytes and accepts at most one frame. A queued
continuation takes precedence over the 20 ms inter-byte timeout. In the default build one encoded
reply (at most 29 bytes) is retained until queued, or dropped after 20 ms
of TX backpressure without re-executing the command. Monitor
`uploadUsart1RxPeak`, `transportErrors` and `txTimeouts` during load tests.

The optional [NOR profiles](nor-upload.md) retain a 533-byte frame plus
space for a pending 29-byte control reply. They feed the same 128-byte TX
queue in idle batches of at most 127 bytes. The 20 ms stall timer restarts
only on queue progress. A full frame alone takes about 46 ms at 115200 baud;
a single 20 ms deadline across that frame would truncate valid backups.

## Configuration

- USART1, default mapping (`USART1_REMAP` clear)
- PA9 alternate-function push-pull TX
- PA10 input with the STM32 internal pull-up
- 115200 baud, 8 data bits, no parity, one stop bit
- no hardware flow control
- runtime PCLK2 divisor calculation
- RET6 interrupt priority 6 (kernel-safe); WS2812 DMA priority 2 preempts it

The PA10 pull-up is required because the board has no external RX bias. UART idle
is HIGH; leaving an unplugged RX pin floating would create false start bits and
framing noise. PA9/PA10 `GPIOA_CRH` read-modify-writes preserve PRIMASK so the
PA8 WS2812 stop ISR cannot be overwritten by a stale shared-register snapshot.

At 72 MHz PCLK2 the calculated BRR is `0x0271`. At the 8 MHz HSI fallback it is
`0x0045`. Initialization fails instead of programming an unrepresentable or
zero divisor.

## Cooperative API

`UploadUsart1_ReadByte()` removes at most one received byte and never waits.
`UploadUsart1_Write()` queues only the bytes that immediately fit and returns
the accepted count. A short write latches `TX_OVERFLOW`; the caller retains and
retries the unaccepted suffix. `UploadUsart1_IsTxIdle()` becomes true only after
the software queue is empty and the USART transmission-complete flag shows that
the final stop bit left PA9.

RX uses a 1,024-byte static ring with 1,023 usable bytes; TX uses a 128-byte
ring with 127 usable bytes. The RX capacity covers one maximum 533-byte XMUP
frame plus 490 bytes of scheduling margin, approximately 89 ms at 115200 baud.
The queues are single-producer/single-consumer and use C11 compiler fences when
publishing indices between main and interrupt context:

| Queue | Producer | Consumer |
|---|---|---|
| RX | USART1 ISR | application task |
| TX | application task | USART1 ISR |

The ISR processes at most one received/error data-register read and at most one
transmit-register write per invocation. It contains no wait loop.

## Errors

The transport latches these flags until `UploadUsart1_TakeErrors()` atomically
returns and clears them:

- parity;
- framing;
- noise;
- hardware overrun;
- RX queue overflow;
- TX queue overflow/short write.

A byte accompanied by a hardware receive error is discarded, including the
otherwise valid byte present in DR when overrun is reported; the stream is
already incomplete and must resynchronize. On RX queue fullness, the newly
arrived byte is discarded and overflow is latched. XMUP integration treats any
transport error as stream corruption by resetting incomplete parser state and
requiring a fresh complete frame rather than authorizing from partial bytes.

## Electrical and hot-plug rules

Connect common ground first, then adapter RX/TX. The adapter TX connected to
PA10 must use 3.3 V logic. Keep the existing conservative prohibition on 5 V TX
and RS-232 levels even though PA9/PA10 are listed as 5 V-tolerant MCU I/Os. The
adapter VCC pin remains disconnected. An optional approximately 1 kOhm series
resistor between adapter TX and PA10 can limit hot-plug or mis-wiring current
without affecting 115200-baud operation.

PA9/PA10 are also used by the STM32F1 ROM USART1 bootloader when BOOT0 is HIGH.
If BOOT0 is accidentally left HIGH, XMUP requests time out because the ROM
bootloader, not this firmware, owns the pins. The same wiring can support an
explicitly requested recovery-flashing workflow, but that is not part of XMUP.

When repeating debugger GPIO procedures, keep each halt below the watchdog
window unless `DBGMCU_CR.DBG_IWDG_STOP` has deliberately been configured.

## Physical connectivity verification (original C8T6 board)

A temporary target echo diagnostic initialized the real driver and communicated
with the attached adapter exposed as both `/dev/cu.usbserial-0001` and
`/dev/tty.usbserial-0001` at 115200 8N1. The target emitted the exact banner
`XMUP-UART1-READY\r\n` and echoed deterministic binary payloads.

The `cu` test verified exact 4-, 256-, 1024-, and 4096-byte cases, totaling 5,380
received and echoed payload bytes. Target counters reported RX 5,380 and TX
5,398 including the 18-byte banner, with zero sticky transport errors. A
separate test through the requested `tty` path verified an exact 512-byte binary
payload; target counters reported RX 512, TX 530 including the banner, and zero
errors. Payloads included NUL, high-bit, and every possible byte value.

After both tests, normal firmware was restored. USART1's APB2 clock was disabled,
`USART1_CR1` was zero, GPIOA configuration returned to `0x88844442`, and the
core resumed. No EEPROM operation occurred. Evidence is retained outside the
repository under
`issue-72-usart-connectivity-20261210-121401/`.

## Read-only XMUP integration (original C8T6 board)

Normal firmware initializes this transport and cooperatively joins it to
`UploadProtocolParser` and `UploadCommand`. Each main-loop call consumes at most
64 RX bytes, performs at most one command storage operation, and sends response
frames in at most 127-byte chunks after the preceding chunk reaches hardware
transmission complete. An incomplete frame resets after 20 ms only on a pass
that consumes no already-buffered RX byte, so a delayed main loop cannot expire
bytes that arrived on time. Transport errors also reset parser assembly.

The production command processor advertises backup-gated update capability. If
a stage arrives while another command is active, it receives the normal
`INVALID_STATE` response. A valid idle stage performs diversified backup reads
but cannot write. After `CONFIRM_BACKUP`, command processing remains paused
until main stops the VM, transmits black, waits for transport completion, and
holds black for 100 ms. Portable lifecycle coordination bounds entry to five
seconds; timeout or output failure cancels only the pristine pre-write command
and restarts loading. Only successful stopped-black readiness permits one
bounded updater storage operation per main-loop pass. Terminal completion or
failure restarts normal loader validation before playback resumes.
