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
R20 no show-specific production firmware.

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
- **Gate:** maintainer approves fundamentals. No firmware or hardware changes.

### 1. Consolidate the hardware baseline — SE-01

- [ ] Review #190/#191. Preserve Mist and Rainbow as reference implementations;
  separate physical capacity from VM image length without relying on the overlay.
- [ ] Verify full-chain blanking by successful DMA completion, not just idle.
  Retry failed blank frames cooperatively. Replace indexing across RGB structure
  members, audit large framebuffer copies and record baseline memory costs.
- **Gate:** 20- and 256-pixel builds pass, including transition fault recovery;
  no regression in existing shows, HTTP, DHCP, XMUP or OLED operation.

### 2. Define image v3 and compiler support — SE-02, SE-03

- [ ] Specify explicit byte order, magic, version, lengths, flags, CRC coverage,
  metadata, entry directory, bytecode and optional pattern data. Use a count wide
  enough for 256; audit pixel indices separately from counts and range ends.
- [ ] Extend compiler and inspection tools. Add deterministic golden fixtures,
  legacy readers, malformed input, truncation and bounds tests.
- **Gate:** compile and validate 1, 20, 32, 64, 128, 255 and 256 pixels. Reject
  zero, oversized counts, invalid operands, corrupt data and invalid offsets.

### 3. Design and simulate NOR storage — SE-04, SE-05

- [ ] Audit protected/occupied regions, including boot A4/B3 and library show 8.
  Define versioned, sector-aligned independent A/B banks, generations, integrity
  checks, commit records, deletion markers and recovery rules. Evaluate catalogue
  reconstruction versus a separate index and bound startup scanning.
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
- [ ] Distinguish an operation ID and reserved show number from durable success.
  Return the assigned show number in the verified completion result.
- **Gate:** simulated restart preserves completed shows. No accidental overwrite,
  partial visibility, conflicting writers or blocking waits during playback.

### 5. Extend the VM to 256 pixels — SE-07

- [ ] Audit operand widths, logical lengths, fallback and framebuffer ownership.
  Validate `1 <= scenario pixels <= physical pixels <= 256` for playback.
- [ ] Map logical pixels to physical output. Explicitly black unused pixels on
  full-chain transmissions, including transitions from long to short scenarios.
- **Gate:** boundary tests, legacy appearance, no out-of-range access, no residual
  LEDs after transitions, no modification of buffers still owned by DMA.

### 6. Implement timing and speed — SE-08, SE-09

- [ ] Advance a virtual animation clock by elapsed real time × speed / 100.
  Keep fractional remainders. Apply speed changes at the current animation phase.
  For a nominal step T, adjusted duration is T × 100 / speed for positive speed.
- [ ] Schedule physical refresh separately. Define late-frame policy, speed limits,
  pause/resume, tick wrap, bounded catch-up and counters for missed deadlines.
  Never scale watchdog, DMA, network or storage timeouts with animation speed.
- **Gate:** 50% doubles duration and 200% halves it within execution limits.
  Test fractional drift, rollover, live changes and overload without starvation.

### 7. Unify rendering — SE-10

- [ ] Evaluate fill, set-pixel, shift, scroll, gradient, fade, pattern, repeat,
  interpolation and colour-wheel primitives. Avoid redundant opcodes.
- [ ] Implement fixed-point phase, optional interpolation, brightness, temporal
  dithering and physical mapping. Preserve deliberate flashes and discrete steps.
  Compare single/double buffering and measure rendering CPU cost.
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
- [ ] Update documentation, Postman collections and automated tests.
- **Gate:** equivalent HTTP and serial results, no unauthorized writes, safe
  conflict handling and responsive health/network services during uploads.

### 10. Persistent settings and OLED — SE-13, SE-14

- [ ] Define explicit save/restore, redundant settings records, boot selection
  and fallback. Avoid NOR writes for temporary slider changes.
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
  per 10 ms period for reset and non-overlapped work. Measure; do not promise it.

## Open decision register

All entries are proposals, not approvals. Record decisions and evidence here.

| ID | Question | Starting proposal |
|---|---|---|
| D01–02 | Show capacity and image limit | 256 shows, 8 KiB each, subject to resource and legacy-map review |
| D03 | Show vs scenario | One independent number per new upload; retain legacy multi-entry support |
| D04–05 | ID allocation and reuse | First available ID; reuse deleted IDs; resolve legacy boot ID 0 and native 9/10 conflicts |
| D06 | Show names | Up to 31 bytes; specify encoding and OLED truncation |
| D07–09 | Speed and pause | Integer percent, 100 default, 1–1000 provisional; separate pause |
| D10–11 | Refresh and interpolation | Independent physical refresh, optional scenario-controlled interpolation |
| D12 | Unused LEDs | Black |
| D13 | Play after installation | Optional, off by default |
| D14–16 | Boot, previews, settings | Explicit boot selection, separate RAM preview, explicit save only |
| D17 | Migration | Preserve existing NOR content by default |
| D18 | Pattern placement | Discuss offset, direction, repetition and active length overrides |
| D19 | Additional requirements | Await maintainer input before freezing Phase 0 |

## End-to-end completion test

Compile a new pattern for a chosen length, upload it over either transport,
receive its show number and verify durable storage. Select by number, check OLED
metadata, change speed and brightness live, then switch to a different pixel
length. Restart, confirm the catalogue and saved defaults, and install another
show without rebuilding firmware. Repeat through the other transport.
