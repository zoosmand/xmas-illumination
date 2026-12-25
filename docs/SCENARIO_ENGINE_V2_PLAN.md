# Scenario Engine 2.0 — implementation plan

**Status: draft, gathering requirements. No implementation phase has started.**
The maintainer expects to add requirements. Resume at Phase 0: collect additions,
review the open decisions below, and get approval before freezing formats,
interfaces or storage addresses. This plan is not authorization to flash a board,
program or erase NOR, change protections, or migrate installed content.

## Starting point

The planning baseline is `dev` at `64b249d` plus the separate `issue-191`
prototype at `07a78ad`. Check the current branches, issues and PRs before work.
Read [project status](PROJECT_STATUS.md), [concept](CONCEPT.md),
[development rules](DEVELOPMENT_RULES.md) and [naming](NAMING_CONVENTIONS.md).

The prototype distinguishes a 256-LED physical chain from 20-pixel VM images.
Its optional native shows 9 and 10 run compiled renderers over a hidden boot VM.
They are motion references, not the proposed production architecture. The last
reported 256-pixel installation had native shows **disabled**. Do not assume the
prototype is merged, the board is unchanged or the tail LEDs were visually checked.
See [#190](https://github.com/zoosmand/xmas-illumination/issues/190) and
[#191](https://github.com/zoosmand/xmas-illumination/issues/191).

Existing references: [NOR library](NOR_SHOW_LIBRARY.md), [bank format](show-bank-format.md),
[boot slots](nor-slot-format.md), [instruction set](instruction-set.md),
[scenarios](scenarios.md), [HTTP API](http-api.md) and [RAM upload](http-scenario-upload.md).

## Requirements

| ID | Required outcome |
|---|---|
| R01–02 | Support up to 256 physical LEDs. A scenario may use fewer LEDs than the chain contains. |
| R03 | Extend NOR storage and the image format to accommodate 256-pixel patterns. |
| R04–06 | Persist new HTTP and serial uploads in NOR. Allocate and return a show number to the uploader. |
| R07–08 | Add playback speed as a show parameter. Recalculate animation timing and frame deadlines when speed changes. |
| R09–10 | Preserve brightness control and smooth playback within measured hardware limits. |

Proposed additions, not yet approved: R11 stored names and metadata; R12 live
settings without restart; R13 list, replace and delete; R14 persistent defaults;
R15 separate RAM preview; R16 configurable boot show; R17 legacy image readers;
R18 reusable interpolation and rendering primitives; R19 playback diagnostics;
R20 no show-specific production firmware; R21 a configurable estimated-current
limit on all physical output paths, including legacy shows and tests.

## Proposed architecture

```text
HTTP API ─────┐
              ├─ Show Manager ── Storage Manager ── W25Q64 NOR
USART/XMUP ───┘       │           (validated images, catalogue, recovery)
                      └─ Playback Manager ── virtual clock ── Scenario VM
                                                                │
OLED ← unified status                  renderer ← pattern state ─┘
                                           │
                            physical framebuffer → WS2812 PWM/DMA
```

Both transports use one manager for validation, ID allocation, installation and
playback. Keep the loader read-only and writes in a separately authorized writer.
Use one physical output owner. Show identity belongs to storage, not to the
portable image. New shows should normally require no firmware rebuild.

Keep `App/` portable and hardware/scheduler adapters in `Core/`. Preserve static
allocation, no heap, one application task plus idle, cooperative 1 ms services,
bounded peripheral operations and VM execution budgets. No changes to the frozen
v0.0.1 target.

## Roadmap and acceptance gates

These phase numbers are local to this plan, not the existing project milestones.
`SE-xx` labels are proposed work items, **not** GitHub issue numbers. Create scoped
issues and branches from current `dev` when work is approved. Record evidence in
the relevant issue and link it here as phases finish.

### 0. Specify the architecture — SE-00

- [ ] Define show, scenario, pattern, frame, effect and playlist. Resolve the
  decision register, including compatibility, recovery and resource budgets.
- [ ] Specify engine, image v3, NOR map, Show Manager, timing and rendering
  contracts. Review migration before assigning physical addresses.
#### Four decisions required before Phase 0 closes

1. **NOR write authority (D20).** R04–06 cannot ship under today's read-only HTTP
   profile. Operation-specific authorization remains mandatory. Decide whether
   to approve a separate installation profile with a Show Manager writer confined
   to an allowlisted catalogue region. Decide settings-write authority separately.
   Exclude legacy A4/B3 and library banks. Evaluate whether W25Q64 BP/SEC/TB
   protection can cover them before assigning addresses. Preserve read-only
   [firmware checks](../Tests/check_ret6_firmware.py); test allowed/forbidden
   symbols per profile and reject out-of-region operations at runtime.
2. **Timing (D21).** Approve v3 `WAIT` semantics before designing the compiler.
   Prefer deadlines on a virtual timeline anchored at scenario start; preserve
   legacy post-frame waits.
3. **ID width (D01).** Boot ID 0 leaves only 255 nonzero IDs in eight bits.
   Cap capacity at 255 or widen storage, manager, HTTP parsing, tooling and
   versioned XMUP fields to represent 256. Test 0, 255, 256 and overflow
   without truncation. Preserve legacy wire formats.
4. **Stale IDs (D04–05).** Decide whether a number denotes a slot or an exact
   installation. Prefer returning ID plus generation and checking both on play,
   replace and delete. Retain generation history through deletion and reboot;
   specify wrap handling and reject stale handles. Delaying reuse until the
   free list wraps only reduces, not eliminates, stale-number risk.

**Gate:** record maintainer decisions on all four blockers, including how legacy
clients behave. No policy, firmware or hardware changes in Phase 0.

### 1. Consolidate the hardware baseline — SE-01

- [ ] Review #190/#191. Preserve Mist and Rainbow as reference implementations;
  separate physical capacity from VM image length without relying on the overlay.
- [ ] Require the driver to distinguish successful completion including reset-low
  from idle after an error. Check submission results and retry full-chain blanks
  cooperatively. Inject immediate rejection and a DMA fault after acceptance.
- [ ] Replace indexing across RGB structure
  members, audit large framebuffer copies and record baseline memory costs.
- **Gate:** 20- and 256-pixel builds pass, including transition fault recovery;
  no regression in existing shows, HTTP, DHCP, XMUP or OLED operation.

### 2. Define image v3 and compiler support — SE-02, SE-03

- [ ] Specify explicit byte order, magic, version, lengths, flags, CRC coverage,
  metadata, entry directory, bytecode and optional pattern data. Use a count wide
  enough for 256; audit pixel indices separately from counts and range ends.
- [ ] Encode the approved timing contract in the v3 specification and fixtures.
  Proposed: `WAIT` advances the previous virtual deadline; wire time and reset
  do not accumulate. Legacy v1 starts a following `WAIT` after frame completion:
  Mist’s 72 ms wait is not a chain-independent 72 ms step. Test identical v3
  deadlines on 20- and 256-pixel chains and unchanged legacy behavior.
- [ ] Extend compiler and inspection tools. Add deterministic golden fixtures,
  legacy readers, malformed input, truncation and bounds tests.
- **Gate:** compile and validate 1, 20, 32, 64, 128, 255 and 256 pixels. Reject
  0, 257, invalid operands, corrupt data and invalid offsets. Separately reject
  a valid image at selection if it needs more pixels than the physical chain.

### 3. Design and simulate NOR storage — SE-04, SE-05

- [ ] Audit protected/occupied regions, including boot A4/B3 and library show 8.
  Define versioned, sector-aligned independent A/B banks, generations, integrity
  checks, commit records, deletion markers and recovery rules. Evaluate catalogue
  reconstruction from headers and commit records rather than a second persistent
  index. Bound work per pass and measure worst-case scan time. Mark metadata-only
  candidates unverified; fully validate CRC and bytecode before activation and
  try the older committed bank if the newer candidate fails validation.
- [ ] Build host simulation, offline inspection, backup and migration tooling.
  Inject interruption at every erase, program, verify and commit boundary.
- **Gate:** no overlapping erase boundaries, no damaged record can win, and the
  last valid generation survives interrupted replacement. No physical NOR writes.

### 4. Implement persistent Show Manager — SE-06

- [ ] Reuse existing modules where practical. Define create, install, replace,
  delete, list, inspect, load, verify, recover and operation status interfaces.
- [ ] Reserve an ID, validate incoming chunks, write only the inactive bank,
  read back and validate the full image, then commit. Handle cancellation,
  disconnects, timeouts, concurrent requests, retries and full storage.
- [ ] Poll write-in-progress cooperatively with datasheet-based timeouts for each
  permitted operation. Measure erase latency and watchdog margin with playback
  active. Keep SPI1 polled; future SPI DMA must account for DMA1 channel 2
  serving TIM1. Test stale handles across deletion and reinstallation.
- [ ] Distinguish an operation ID and reserved show number from durable success.
  Return the assigned show number in the verified completion result.
- **Gate:** simulated restart preserves completed shows. No accidental overwrite,
  partial visibility, conflicting writers or blocking waits during playback.

### 5. Extend the VM to 256 pixels — SE-07

- [ ] Audit operand widths, logical lengths, fallback and framebuffer ownership.
  Validate `1 <= scenario pixels <= physical pixels <= 256` for playback.
- [ ] Keep the instruction budget and add a per-pass pixel-work budget. Make
  long operations such as `FILL` and `SHIFT` resumable without exposing partial
  frames. Stress repeated 256-pixel operations alongside network services.
- [ ] Send a full-chain black frame on reset and length changes. Explicitly
  black unused pixels on subsequent full-chain transmissions.
- **Gate:** boundary tests, legacy appearance, no out-of-range access, no residual
  LEDs after transitions, no modification of buffers still owned by DMA.

### 6. Implement timing and speed — SE-08, SE-09

- [ ] Advance a virtual animation clock by elapsed real time × speed / 100.
  Keep fractional remainders. Apply speed changes at the current animation phase.
  For a nominal step T, adjusted duration is T × 100 / speed for positive speed.
- [ ] Schedule physical refresh separately. Define late-frame policy, speed limits,
  pause/resume, tick wrap, bounded catch-up and counters for missed deadlines.
  Never scale watchdog, DMA, network or storage timeouts with animation speed.
- [ ] Have the VM update pattern state and the renderer sample continuous phase
  on refresh. Skip obsolete samples rather than queuing them. Test Mist above
  830% at 10 ms refresh, where steps become shorter than one refresh. Specify
  separate handling for intentional discrete flashes.
- **Gate:** within execution limits, v3 at 50% doubles nominal duration and
  200% halves it, each within one physical refresh period of the expected
  endpoint. Test fractional drift, rollover, live changes and overload without
  starvation. Check legacy post-frame waits separately.

### 7. Unify rendering — SE-10

- [ ] Evaluate fill, set-pixel, shift, scroll, gradient, fade, pattern, repeat,
  interpolation and colour-wheel primitives. Avoid redundant opcodes.
- [ ] Test one periodic palette plus fixed-point scroll primitive with fractional
  phase and optional interpolation. Mist: 44 entries, 44-pixel period, 83 ms/pixel.
  Rainbow: generated six-segment wheel, 256 pixels per 60 s. Preserve fractional
  velocity. Compare golden frames at fixed times and gains from #190 and #191.
- [ ] Apply brightness to fractional Q8 targets **before** temporal dithering,
  not to rounded VM output. Check low-level smoothness at gain 128/255. Evaluate
  an optional perceptual curve separately. Compare buffering and CPU costs.
- [ ] R21: estimate whole-chain current from calibrated channel levels and
  idle draw. Limit gain to the configured supply budget before quantization;
  account for rounding, dither and fade history in the final transmitted frame.
  Simulate full white, abrupt changes and invalid budgets. Software estimates
  do not replace adequate wiring, supply sizing or electrical protection.
- [ ] Compare the current one-pixel DMA half (96 B total, 30 µs refill window)
  with eight pixels per half (768 B total, 240 µs). At 256 pixels × 100 FPS,
  nominal data refill events drop from 25,600/s to 3,200/s, excluding priming
  and drain. Test partial final halves, underruns and reset timing. Measure
  worst-case latency with DWT and an approved GPIO probe under Ethernet and
  OLED load before changing the driver or accepting a different deadline.
- **Gate:** deployable Mist and Rainbow match reference motion and colour tests
  without special show IDs or a hidden VM. Meet DMA timing under network load.

### 8. Integrate serial management — SE-11

- [ ] Extend XMUP for list, info, create, replace, data, finish, status, abort,
  delete, play, stop and settings. Define response/error fields and update Python
  tools. Confirm whether the requested serial connection is existing USART/XMUP
  or requires an RS-232 transceiver; do not assume electrical compatibility.
- **Gate:** install and recover by number after restart, change settings without
  re-upload, and preserve committed shows across malformed/interrupted transfers.

### 9. Integrate HTTP management — SE-12

- [ ] Review existing contract and consumers. Specify authorization for writes,
  bounded request sizes, asynchronous completion, conflicts and pagination.
- [ ] Candidate API: `GET/POST /api/v1/shows`, `GET/PUT/DELETE /api/v1/shows/{id}`,
  `POST /api/v1/shows/{id}/play`, `GET /api/v1/operations/{id}`,
  `GET /api/v1/strip/0/status`, `PATCH /api/v1/strip/0/settings`.
  Decide how existing RAM uploads and selection endpoints remain compatible.
- [ ] LAN access alone is not write authorization. Evaluate serial provisioning
  of a revocable write credential, protected storage and transport (a bearer
  token over plaintext HTTP can be copied). Reject missing/invalid credentials
  with 401 and insufficient permissions with 403 before reserving or writing.
  Bound bytes and time, permit one installation across both transports, and
  return an operation ID for progress. Test retries, conflicts and expiry.
- [ ] Update documentation, Postman collections and automated tests.
- **Gate:** equivalent HTTP and serial results, no unauthorized writes, safe
  conflict handling and responsive health/network services during uploads.

### 10. Persistent settings and OLED — SE-13, SE-14

- [ ] Define explicit save/restore, redundant settings records, boot selection
  and fallback. Avoid NOR writes for temporary slider changes. Evaluate an
  append-only settings log with redundant erase units, safe rollover and a
  wear budget; test loss of power during compaction. Never erase per adjustment.
- [ ] Show stored name and ID, IP address, playback state, active/physical pixel
  counts, speed and brightness. Remove image-specific name fingerprints.
- **Gate:** newly uploaded names appear without rebuilding. Only saved changes
  survive restart. Missing shows or bad settings do not prevent startup.

### 11. Migrate and qualify — SE-15 through SE-18

- [ ] SE-15: migrate Slow Smooth Mist, Smooth Mist 256, Slow Rainbow 256,
  Rainbow Flow, Snowfall and existing library entries. Verify boot/fallback.
- [ ] SE-16: test both transports, numbering, replacement, deletion, reboot,
  invalid records, full catalogue, unavailable NOR and interrupted transactions.
- [ ] SE-17: measure actual FPS, jitter, dropped frames, timing accuracy, CPU,
  stack margins, watchdog, USART occupancy and the 30 µs DMA refill deadline
  under concurrent DHCP renewal, HTTP uploads and OLED refresh. Qualify supply
  current, voltage drop, signal integrity, PWM and reset-low timing separately.
- [ ] SE-18: document operating limits, compatibility, recovery and test evidence.
- **Gate:** meet the end-to-end completion test below. Physical programming,
  destructive tests and power interruption each require appropriate authorization,
  verified backups and a controlled recovery procedure.

## Dependencies and resource checkpoints

`0 → 1 → 2`, then storage `3 → 4` and playback `5 → 6 → 7` can proceed in
parallel. Join both before interfaces `8` and `9`, then `10 → 11`.

- STM32F103RET6 hard limits: 512 KiB Flash, 64 KiB SRAM. Provisional planning
  targets: at most 128 KiB Flash and 48 KiB SRAM including reservations. Justify
  each allocation. Review warnings, clean builds, `make check-firmware`, host
  tests, `git diff --check` and resource changes before review.
- Candidate NOR sizing only: 256 shows × 2 banks × 12 KiB = 6 MiB of 8 MiB,
  leaving 2 MiB **before** accounting for legacy regions and configuration.
  An 8 KiB image ceiling needs SRAM and storage-map validation. No addresses set.
- 256 RGB pixels cost 768 B of payload per buffer. A second buffer and one byte
  of dither state per channel each cost another 768 B. Compare streaming or buffer
  reuse before reserving separate 8 KiB active and staging caches.
- 256 × 24 bits at 800 kHz = 7.68 ms data time. A proposed 100 FPS leaves 2.32 ms
  per 10 ms period for reset and non-overlapped work. The native
  [Mist](https://github.com/zoosmand/xmas-illumination/issues/190#issuecomment-8060892903)
  and [Rainbow](https://github.com/zoosmand/xmas-illumination/issues/191#issuecomment-8061307609)
  samples each recorded 301 frames in 3,013 ms (~10 ms/frame). These are
  prototype baselines, not timing guarantees under concurrent load.

## Open decision register

All entries are proposals, not approvals. Record decisions and evidence here.

| ID | Question | Starting proposal |
|---|---|---|
| D01–02 | Show capacity and image limit | 256 needs wider IDs; otherwise 255. Evaluate 8 KiB images against SRAM and legacy map |
| D03 | Show vs scenario | One independent number per new upload; retain legacy multi-entry support |
| D04–05 | ID allocation and reuse | Prefer ID + generation; specify reuse, stale clients, boot 0 and native 9/10 conflicts |
| D06 | Show names | Up to 31 bytes; specify encoding and OLED truncation |
| D07–09 | Speed and pause | Integer percent, 100 default, 1–1000 provisional; separate pause |
| D10–11 | Refresh and interpolation | Independent physical refresh, optional scenario-controlled interpolation |
| D12 | Unused LEDs | Full-chain black on reset and length changes; keep unused LEDs black |
| D13 | Play after installation | Optional, off by default |
| D14–16 | Boot, previews, settings | Explicit boot selection, separate RAM preview, explicit save only |
| D17 | Migration | Preserve existing NOR content by default |
| D18 | Pattern placement | Discuss offset, direction, repetition and active length overrides |
| D19 | Additional requirements | Await maintainer input before freezing Phase 0 |
| D20 | NOR write authority | Explicit policy decision, isolated profile, bounded regions; no change yet |
| D21 | Image timing | Virtual deadlines for v3; preserve legacy post-frame waits |
| D22 | Output current | Establish measured limits, safety margin and fail-safe behavior before full-chain tests |

## End-to-end completion test

Compile a new pattern for a chosen length, upload it over either transport,
receive its show number and verify durable storage. Select by number, check OLED
metadata, change speed and brightness live, then switch to a different pixel
length. Restart, confirm the catalogue and saved defaults, and install another
show without rebuilding firmware. Repeat through the other transport.
