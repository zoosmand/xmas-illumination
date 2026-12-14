# STM32F103RET6 board baseline

This document records the second hardware target intended for the post-v0.0.1
port. It is separate from the STM32F103C8T6 board described in
[`hardware.md`](hardware.md).

## Confirmed hardware

| Function | Connection |
|---|---|
| MCU | STM32F103RET6 |
| Flash | 512 KiB documented |
| SRAM | 64 KiB documented |
| HSE | 8 MHz crystal |
| WS2812 data | PA8 / TIM1_CH1 |
| LED count | 20 pixels |
| USART1 TX | PA9 |
| USART1 RX | PA10 |
| W25Q64 CS# | PA4, software-controlled GPIO |
| W25Q64 SPI1 SCK | PA5 |
| W25Q64 SPI1 MISO | PA6 |
| W25Q64 SPI1 MOSI | PA7 |
| W25Q64 WP# | Tied to 3.3 V |
| W25Q64 HOLD#/RESET# | Tied to 3.3 V |
| Status LED | PB11, active low |
| Push button | Not fitted; scenario selection will use an XMUP/USART1 command |

The maintainer reported the package marking `25Q64F VSIG` (#120).
Winbond's [W25Q64FV Rev. D, §10.1](https://media.digikey.com/pdf/Data%20Sheets/Winbond%20PDFs/W25Q64FV.pdf)
maps `25Q64FVSIG` to **W25Q64FVSSIG**, SOIC-8 (208 mil). The JEDEC ID
corroborates family and density, not the suffix or silicon revision. The #94
SR1/SR2 samples were `00 02` (QE set). Its additional `15h` sample of zero
is not evidence of a third register. See the [FV profile](nor-writer.md#fv-command-profile)
for the scope of the host implementation and remaining qualification gates.

In [#122](https://github.com/zoosmand/xmas-illumination/issues/122#issuecomment-7690576192)
an SRAM diagnostic verified eight disjoint 32-byte programs per erased page
on three scratch pages of this part, including readback after MCU reset.
Both complete slot sectors read erased before and after the test. This is
not an endurance, power-loss, retention or production updater qualification.

The W25Q64 contains no data that the maintainer requires preserving. This does
not authorize erase or programming; write testing still requires an explicit
operation-specific authorization.

## Read-only J-Link baseline

Issue #92 connected through SWD at 1 MHz without reset, erase, programming, or
option-byte modification. The core was halted only for bounded reads and was
resumed afterward.

| Item | Observed value |
|---|---:|
| J-Link target voltage | 3.283-3.285 V |
| CPUID | `0x411FC231` |
| Core | Cortex-M3 r1p1 |
| DBGMCU IDCODE | `0x10016414` |
| Device ID | `0x414`, STM32F1 high-density family |
| Revision ID | `0x1001`, revision Z |
| Flash-size register | `0x0200`, 512 KiB |
| FLASH_OBR | `0x03FFFFFC` |
| FLASH_WRPR | `0xFFFFFFFF` |
| UID words | `0x2407FF36 0x33355831 0x43226942` |
| RCC_CR | `0x03035E83` |
| RCC_CFGR | `0x001D040A` |
| GPIOA_CRL | `0xBBB34444` |
| GPIOA_CRH | `0x88844444` |
| GPIOA_IDR | `0x0000DEDF` |
| GPIOA_ODR | `0x0000A010` |
| GPIOC_CRH | `0x44444442` |
| GPIOC_IDR | `0x0000DFFF` |
| GPIOC_ODR | `0x00000100` |

With the confirmed 8 MHz HSE, the observed RCC configuration selects HSE as the
PLL source, PLL x9, AHB divide-by-1, APB1 divide-by-2, and APB2 divide-by-1. The
pre-existing firmware was therefore running the familiar 72 MHz SYSCLK / 36 MHz
PCLK1 / 72 MHz PCLK2 arrangement at the read point. These observations describe
the firmware already on the board; the port must still initialize and verify
its own clock tree.

The option-register read shows readout protection disabled, software-controlled
IWDG (`IWDG_SW` set), no option-byte error, and no Flash page write protection
(`FLASH_WRPR` is all ones). No option byte was modified.

The complete documented 512 KiB MCU Flash range was backed up before any future
port programming. The backup has SHA-256:

```text
e5ff6766545e05be010e8c5af02c1e3ec0d0c2a6f7b687b31e92de4adf78e7f7
```

Its vector table contains initial SP `0x20001698` and reset vector
`0x080001CD`; the last non-`0xFF` byte is at offset `0x9297`. The backup and
J-Link logs are stored outside the repository in:

```text
/Users/zoosman/dev/IoT/xmas-illumination-hardware-backups/
    issue-92-ret6-baseline-20261211-102452/
```

## Porting implications

- Import the unmodified vendor `stm32f103xe.h`, select the STM32F103xE CMSIS
  device variant, and use a high-density startup vector table.
- Use only the documented 512 KiB Flash and 64 KiB SRAM for STM32F103RET6.
- Keep PA8 TIM1/DMA WS2812 output and PA9/PA10 default USART1 mapping.
- Change the configured strip length from 16 to 20 pixels.
- Configure PA4 as GPIO chip select held high before SPI1 is enabled.
- Configure PA5 as SPI1 clock, PA6 as MISO input, and PA7 as MOSI output.
- Use PB11 as an active-low heartbeat LED: setting output HIGH turns it off and
  resetting output LOW turns it on. Drive PB11 HIGH before configuring it as an
  output to avoid a startup flash. PB11 is shared with I2C2_SDA (with no remap
  available), USART3_RX on its default mapping, and TIM2_CH4 under TIM2
  partial-remap 2 or full remap. Keep PB11 in general-purpose push-pull output
  mode, do not use I2C2, do not use USART3 on its default pins, and do not select
  a TIM2 remap that routes CH4 to PB11.
- Add an XMUP/USART1 command for scenario selection because no physical button
  is fitted.

The W25Q64 is NOR Flash, not a byte-writable EEPROM. Its storage integration
must account for 256-byte programming pages, 4 KiB erase sectors, one-to-zero
programming, and bounded BUSY polling. Production scenario updates should use
separate active/inactive slots with commit metadata rather than adapting the
in-place EEPROM updater directly.

## Read-only W25Q64 follow-up

Issue #94 used an authorized temporary diagnostic containing read commands only.
It identified a Winbond W25Q64-family 64-Mbit device with repeated JEDEC ID
`EF 40 17`, read valid SFDP data, and completed reads across 256-byte page and
4 KiB sector boundaries. No NOR write or erase occurred. The exact 512 KiB
pre-port MCU Flash backup was restored and verified byte-for-byte afterward.

Production NOR erase or programming remains unauthorized until a separate
operation-specific approval is given after the inactive-slot and commit-metadata
design is reviewed.

## Phase 2: FreeRTOS bring-up (issue #97, 2026-12-13)

The UID matched the baseline. Two 512 KiB reads before installation agreed
(SHA-256 `63b9fab58d76703450c34c5c54c1afad7d4be13456dc35099d936ed1876197ae`).
This was **not** the #92 image: its first 15,828 bytes matched v0.0.1.
The intervening programming between #94 and #97 is not documented. The
operator and authorization are unconfirmed. In the #97 backup, offsets
`0x3DD4–0x3FFF` were erased and bytes from `0x4000` onward matched #92.

J-Link programmed and verified the 5,160-byte heartbeat-only binary
(SHA-256 `bcc85733f4b90677092b9ed735f31a64c3f7f55bd1608b59ccee982fb4fcafd0`).
Running-core reads were inconsistent. Eight halted 64 KiB reads with a resume
between chunks confirmed the binary, 984 erased bytes to offset `0x1800`,
and an unchanged remainder. Only pages 0–2 changed. The #97 readback
therefore retained v0.0.1 bytes at `0x1800–0x3DD3` and original firmware
at `0x4000–0x9297`, outside the heartbeat binary. No NOR or option-byte
writes were issued.

| Observation | Result |
|---|---|
| Clock and SysTick | 72 MHz HCLK, 36 MHz PCLK1, 72 MHz PCLK2; LOAD 71,999 |
| Interrupts | PRIGROUP 3; PendSV and SysTick priority 15 |
| Scheduler | Two tasks, idle sampled; kernel tick and snapshot advanced 3,506 ticks during a nominal 3,500 ms host wait |
| Minimum unused stack | Application 228/256 words; idle 116/128 words (32-bit words, heartbeat only) |
| GPIO | PA4 HIGH, PA8 LOW; all 42 PB11 samples matched the active-low double flash, visually confirmed by the maintainer |
| Watchdog | PR 4, RLR 1,249, SR 0; tick reached 69,063 without an observed reset |

Evidence: `issue-97-freertos-20261213-081728/` under the external backup
root above. Use `verified-flash.bin`, `inspect.log` and `bounded.log`, not the
running-core captures. The heartbeat image was left installed. HSI fallback,
forced watchdog recovery, overflow handling, MSP margin and loaded operation
were not tested. These results do not qualify WS2812 playback.

## Phase 3 playback validation

A DMA completion may occur after the task sampled its tick. Once RESET is
observed, the driver reads a fresh tick: subtracting the newer IRQ timestamp
from an older tick would otherwise look like a long elapsed interval and
could release DATA too early.

Issue #99 restores the built-in fallback, which fills or clears the entire
configured strip. No external scenario is installed. The original
`christmas-lights.asm` and `rainbow-breathe.asm` explicitly set only indices
0–15. `snowfall.asm` shifts 16 times; `rainbow-flow.asm` fills a 20-pixel
strip in 20 steps, not 16. Keep the v0.0.1 examples unchanged for regression.

On 2026-12-13 the maintainer authorized installation. The complete MCU
backup matched the #97 readback. J-Link verified the 9,380-byte firmware
(SHA-256 `6051b8bf83dceaa22bc9c9e7864eb88cdfc5c8454d6f74a177da3ea7a5ce0ee7`).
Full readback confirmed changes only to pages 0–4. Playback was left running.
The #99 image ends at offset `0x24A3`. The readback retains v0.0.1 bytes
at `0x2800–0x3DD3` and original firmware bytes at `0x4000–0x9297`. These
ranges are outside the playback binary; compare full-device reads with
`installed.bin`, not a binary padded with erased bytes.

Two windows of 24 live samples each showed the player running with zero
transfer errors. Each window captured seven alternating frame starts 503 ms
apart. All 20 transmit pixels were uniformly black or RGB (32, 0, 0).
TIM1 PSC/ARR were 0/89 and DMA1 channel 2 priority was 2. Minimum unused
application/idle stacks were 206/116 words. Evidence is stored under the
external backup root in `issue-99-playback-20261213-083510-QxFupG/`.

The maintainer visually confirmed that all 20 LEDs blinked red simultaneously,
with no unexpected green or blue pixels. The independent PB11 double-flash
heartbeat continued normally during playback.

Remaining physical checks:

- Capture PA8 from startup. Verify LOW idle, GRB order with distinct channels,
  480 data bits per frame at 800 kbit/s, reset LOW for at least 300 µs,
  initial black, 100 ms hold and repeated dim-red/black fallback. Check both
  ends of the strip. Use a separate diagnostic for distinct colours.
- Measure DMA interrupt latency plus refill time against 30 µs per half under
  scheduler load. Do not halt the core during transmission. Confirm no growth
  in `ws2812TransferErrorCount` and recheck task and MSP margins.
- Check PA8 remains LOW without the PLL clock. Exercise a controlled transfer
  fault and verify a new black frame before playback resumes.

## Phase 4: USART1 control (issue #104)

On 2026-12-13 the authorized Phase 4 installation replaced the verified #99
image. J-Link logged successful verification and script completion before the
host commands timed out on exit. Full readback confirmed changes only to pages
0–6: the 12,304-byte binary (SHA-256
`1c0f43dd2856d5a64e3e7961bd2ab198be09cad744bc67e8fa97c61672e8d82c`),
2,032 erased bytes to offset `0x3800`, then the unchanged remainder.

The CP2102 on PA9/PA10 at 115200 8N1 returned INFO flags `0x02` and idle
STATUS. NEXT stopped playback (no new frame over 650 ms), then resumed it.
The device rejected another NEXT during the transition, a nonempty NEXT and
an unknown type. Fragmented INFO worked. Bad CRC and incomplete frames drew
no reply; the following STATUS succeeded in both cases.

- 2,000 alternating INFO/STATUS requests, one outstanding at a time: all
  responses matched in 8.995 s, including sequence wraparound.
- Heartbeat and frame timestamps advanced under load. Sampled frame starts
  were 503 ms apart. RX peak was 3 bytes; no USART or DMA errors or TX timeouts.
- Minimum free stack: application 204 words, idle 116 words. Two tasks running.

The maintainer visually confirmed the PB11 heartbeat and red strip blinking
after reset. NEXT pause/resume was verified from controller state and frame
timestamps, not visually. No waveform measurements were taken.
Evidence: `issue-104-xmup-20261213-103832/` under the
external backup root above. The decision on accepting 16-pixel images is
deferred to the NOR loader issue.

## Phase 5: read-only NOR probe (issue #106)

PA4 remains HIGH while SPI1 is configured.
PA5/PA6/PA7 carry SCK/MISO/MOSI, mode 0, MSB first, PCLK2/64 (1.125 MHz
at 72 MHz, 125 kHz on 8 MHz HSI). This is the bit clock, not the throughput:
each application pass receives at most one byte and starts at most one.
CS stays LOW across gaps in a frame until TXE and not BSY. A fault or the
500 ms whole-probe deadline releases CS and disables SPI1 without retry.
No interrupts are masked and no SPI interrupt or DMA channel is required.

Inspect these symbols in the ELF for the installed build:

- `probeResult`: 0 pending, 1 complete, 2 SPI error, 3 timeout, 4 wrong ID.
  Treat samples as valid only after completion.
- `statusRegister`: SR1 (05); BUSY causes a retry no sooner than the next tick.
- `jedecId`: require EF 40 17 (9F) before issuing any data read (03).
- `pageSample`: 32 bytes from 0x0000F0; `sectorSample`: 32 from 0x000FF0.
  Compare both with #94. `lastByte` is read at 0x7FFFFF without wrapping.

The probe does not supply playback data or implement XMUP storage commands.

### Phase 5 hardware verification (2026-12-13)

The full pre-installation backup matched #104. J-Link verification and an
independent 512 KiB readback passed. Only pages 0–6 changed: 13,176 firmware
bytes followed by 1,160 erased bytes to offset `0x3800`. SHA-256:

- Firmware: `dc28061592e32688053abfb5fe3949e4bfc8002ee0c82912a48f361946c29c70`
- Full Flash: `28728519df12014d933cd58944407a858763d8309a549948e5c1c1f8b46d1191`

On initial startup and again under USART traffic, SR1 was `00`, JEDEC ID
was `EF 40 17`, both 32-byte samples matched #94 byte for byte and the final
byte was `FF`. SPI1 CR1/CR2/SR were `036C`/`0000`/`0002` at rest, PA4 HIGH.
No NOR mutation commands were issued.

During a deliberate reset and 80 ms halt, the continuous INFO test recorded
405 valid replies and eight unanswered requests across the reset window.
Live post-reset samples showed RX activity and a first strip transfer while
the probe was pending, then completion by the sample at about 29 ms. The
separate steady-state run validated all 2,000 INFO/STATUS replies in 8.998 s.
RX peak was 3 bytes. No USART or DMA errors or TX timeouts were recorded.
Frame starts were 503 ms apart after load. Minimum unused application/idle
stack: 200/116 words. The maintainer visually confirmed that the PB11
heartbeat and red strip continued blinking. No waveform measurements were taken.

Evidence: `issue-106-readonly-20261213-191214/` under the external backup root.

## SPI1 service pacing (issue #118, host model only)

During discovery, an outstanding SPI1 receive can request up to 16 extra
application passes per millisecond tick when the task would otherwise sleep.
Every pass still services heartbeat, playback, USART and watchdog progress.
Serial work already keeps the task running and does not spend the SPI budget.
Neither a frame boundary nor a peripheral reset refills it. No interrupt,
busy-wait loop or clock change is required. Waiting for initial TXE or final
BSY alone does not request another pass. Existing deadlines still use ticks.

At PCLK2 / 64 a byte takes 512 core cycles on either supported clock tree.
The fake-register test models one 36-byte READ including command and address,
with no other wakeups. At both 72 and 8 MHz the model occupies 37 tick
intervals without extra passes, 8 with passes spaced 128 cycles apart, and
3 with passes spaced 512 cycles apart. Shorter passes can use up the budget
before the next byte arrives. These are assumed spacings, not CPU measurements
or end-to-end loader or update times. The default firmware applies this only
during discovery. The optional [NOR profiles](nor-upload.md) also apply it
during audit, maintenance and reload. Measure idle margin, DMA latency and
maintenance duration on target before deployment.

## Phase 7: read-only scenario loader (issue #110)

On 2026-12-13 the authorized MCU installation replaced the #106 image. The
full pre-installation backup matched #106 exactly. J-Link verification and
independent 512 KiB readback passed. Only pages 0–7 changed: 15,252 firmware
bytes, then 1,132 erased bytes to offset `0x4000`. SHA-256:

- Firmware: `f29de1c89e38ca2e5092bbd5020e39d24f4eea89254977a07ced076cb1a94707`
- Full Flash: `6be4e14bc312c95e2455362ef7a158d296363bb692842ae76d179aecd21f3477`

[Slot discovery](nor-slot-format.md) replaced the Phase 5 boundary samples.
SR1 was `00`, JEDEC ID `EF 40 17`, and PA4 HIGH at idle. The commit bytes at
`0x7FE300` and `0x7FF300` were each `FF FF FF FF`. Neither slot was committed;
this does not establish that either sector is empty. The loader finished with
fallback selected and no image published. No NOR mutation commands were sent.

- Both NEXT requests were acknowledged. While paused the player stayed STOPPED
  with no new frame in a 650 ms observation. On resume frame starts were
  503 ms apart. After load, samples showed all 20 transmit pixels black then
  RGB(32,0,0), and the heartbeat timestamp advanced.
- All 2,000 alternating INFO/STATUS responses matched in 8.999 s. RX peak was
  2 bytes; no recorded USART or DMA errors or TX timeouts. Minimum unused
  application/idle stack was 194/116 words in this fallback workload.

The maintainer visually confirmed the PB11 heartbeat and red strip blinking.
Valid-slot playback and its stack margin remain untested on hardware pending
separately authorized provisioning.
Evidence: `issue-110-loader-20261213-200541/` under the external backup root.
