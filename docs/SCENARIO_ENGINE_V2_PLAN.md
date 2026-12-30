# Scenario Engine 2.0 — implementation plan

**Phase 0: architecture and scope reviewed; contracts and qualification still open.**
[Issue #194](https://github.com/zoosmand/xmas-illumination/issues/194) records the
documentation milestone. No firmware phase has started. Design approval does
not change current read-only policy or authorize deployment, board access,
NOR operations, protection changes or migration.

- [Requirements R01–R42](scenario-engine-v2/REQUIREMENTS.md)
- [Decision register: D01–D71 approved](scenario-engine-v2/DECISIONS.md)
- [Feature comparisons and deferred work](scenario-engine-v2/FUTURE_FEATURES.md)
- [Architecture and vocabulary](scenario-engine-v2/ARCHITECTURE.md)
- [Execution model](scenario-engine-v2/EXECUTION_MODEL.md) and [rendering](scenario-engine-v2/RENDERING.md)
- [Storage and permissions](scenario-engine-v2/STORAGE.md)
- [Mobile manager](scenario-engine-v2/MOBILE_MANAGER.md)
- [Power management](scenario-engine-v2/POWER_MANAGEMENT.md) and [resource budget](scenario-engine-v2/RESOURCE_BUDGET.md)

## Starting point

The historical planning baseline was `dev` at `64b249d` plus the separate `issue-191`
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

## Roadmap and acceptance gates

These phase numbers are local to this plan, not the existing project milestones.
`SE-xx` labels are proposed work items, **not** GitHub issue numbers. Create scoped
issues and branches from current `dev` when work is approved. Record evidence in
the relevant issue and link it here as phases finish.

### 0. Specify the architecture — SE-00

- [x] Gather requirements, define terminology and review D01–D22, including
  writer isolation, virtual deadlines, wider IDs and persistent generations.
- [x] Resolve all nine [scope proposals](scenario-engine-v2/REQUIREMENTS.md#reviewed-scope)
  in [#196](https://github.com/zoosmand/xmas-illumination/issues/196).
- [x] Approve D30–D31: [legacy client behavior and safe installation defaults](scenario-engine-v2/COMPATIBILITY.md)
  in [#198](https://github.com/zoosmand/xmas-illumination/issues/198).
- [x] Approve [D32–D35: two-buffer ownership, per-ID generations and journal recovery](scenario-engine-v2/OWNERSHIP.md)
  in [#199](https://github.com/zoosmand/xmas-illumination/issues/199).
- [x] Approve [D36–D39: management access for HTTP and XMUP](scenario-engine-v2/ACCESS.md)
  in [#200](https://github.com/zoosmand/xmas-illumination/issues/200).
- [x] Record [D40–D42: full HTTP and XMUP management without MCU TLS](scenario-engine-v2/ACCESS.md#revision-of-d37)
  in [#204](https://github.com/zoosmand/xmas-illumination/issues/204).
- [ ] Review application-layer protocol, enrollment and resource feasibility
  during communication design. Desktop offline checks are complete; defer
  [phone qualification](scenario-engine-v2/MOBILE_FEASIBILITY.md) and live
  browser policy tests until separately authorized.
- [x] Approve [D43–D45 v3 container directions](scenario-engine-v2/IMAGE_V3.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8215748748).
- [x] Approve [D46 encoding and structured control flow](scenario-engine-v2/IMAGE_V3_ISA.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216110609).
- [x] Approve [D47 mapping and resource targets](scenario-engine-v2/IMAGE_V3_PAYLOAD.md#d47--sources-and-mapping)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216281919).
- [x] Approve [D48 logical execution](scenario-engine-v2/IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216567384).
- [x] Approve [D49 discrete presentation](scenario-engine-v2/PRESENTATION.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216985975).
- [x] Approve [D50 transitions](scenario-engine-v2/TRANSITIONS.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8217659714).
- [x] Approve [D51 deterministic rendering arithmetic](scenario-engine-v2/ARITHMETIC.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218189569).
- [x] Approve [D52 seeded sources](scenario-engine-v2/PROCEDURAL.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218361226).
- [x] Approve [D53 live parameters](scenario-engine-v2/PARAMETERS.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218709942).
- [x] Approve [D54 validator agreement](scenario-engine-v2/IMAGE_V3_REVIEW.md#d54--deterministic-acceptance)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8219495793).
- [x] Approve the [D55 binary candidate](scenario-engine-v2/IMAGE_V3_BINARY.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8219728605); no freeze.
- [x] Approve [D56 execution boundaries](scenario-engine-v2/IMAGE_V3_REVIEW.md#d56--execution-boundaries)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8220501277).
- [x] Complete [D57 Scenario Image v3 specification — V3-C1](scenario-engine-v2/IMAGE_V3_SIGNOFF.md)
  in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8222695646). Implementation and format freeze remain separate.
- [x] Approve [D58 Show Manager operation outcomes](scenario-engine-v2/STORAGE.md#d58--show-manager-operation-outcomes)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230208395).
- [x] Approve [D59 upload transactions and retries](scenario-engine-v2/STORAGE.md#d59--upload-transactions-and-retries)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230232953).
- [x] Approve [D60 catalogue reads](scenario-engine-v2/STORAGE.md#d60--catalogue-reads)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230257526).
- [x] Approve [D61 catalogue navigation](scenario-engine-v2/STORAGE.md#d61--catalogue-navigation)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230278416).
- [x] Approve [D62 catalogue rename](scenario-engine-v2/STORAGE.md#d62--catalogue-rename)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230297017).
- [x] Approve [D63 saving live parameters](scenario-engine-v2/STORAGE.md#d63--saving-live-parameters)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230334592).
- [x] Approve [D64 show playback defaults](scenario-engine-v2/STORAGE.md#d64--show-playback-defaults)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230355405).
- [x] Approve [D65 boot selection](scenario-engine-v2/STORAGE.md#d65--boot-selection)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230378747).
- [x] Approve [D66 installation changes](scenario-engine-v2/STORAGE.md#d66--installation-changes)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230407787).
- [x] Approve [D67 settings journal recovery](scenario-engine-v2/STORAGE.md#d67--settings-journal-recovery)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230431652).
- [x] Approve [D68 catalogue image banks](scenario-engine-v2/STORAGE.md#d68--catalogue-image-banks)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230457227).
- [x] Approve [D69 NOR writer isolation](scenario-engine-v2/STORAGE.md#d69--nor-writer-isolation)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230482959).
- [x] Approve [D70 storage fault handling](scenario-engine-v2/STORAGE.md#d70--storage-fault-handling)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230505523).
- [x] Complete [D71 Show Manager and storage behavioral specification — SM-C1](scenario-engine-v2/STORAGE.md#phase-0-storage-gates)
  in [#208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230532867). Storage simulation and implementation remain in phases 3–4.
- [ ] Review remaining timing and rendering contracts, migration,
  NOR erase boundaries and W25Q64 BP/SEC/TB coverage before freezing interfaces
  or assigning addresses. Preserve read-only firmware checks; plan symbol tests
  per profile and runtime rejection of out-of-region operations.

**Gate:** obtain maintainer sign-off on remaining contracts and deferred items.
Record evidence separately from targets. No policy, firmware or hardware changes
in Phase 0. Live feasibility tests require separate authorization.

### 1. Consolidate the hardware baseline — SE-01

- [ ] Review #190/#191. Preserve Mist and Rainbow as reference implementations;
  separate physical capacity from VM image length without relying on the overlay.
- [ ] Require the driver to distinguish successful completion including reset-low
  from idle after an error. Check submission results and retry full-chain blanks
  cooperatively. Inject immediate rejection and a DMA fault after acceptance.
- [ ] Replace indexing across RGB structure members, audit large framebuffer
  copies and record baseline memory costs.
- [ ] Audit 8-bit pixel counts in NorLoader_Init, StripControl, ScenarioLoader,
  ScenarioSlot, ScenarioUpdater, UploadCommand and ScenarioImage. Widen paths
  carrying physical or v3 counts to 16 bits; keep legacy field widths and
  validation. Test 256 and 512 through the VM path without truncation to zero.
  The current 256-pixel MIST_SRAM profile bypasses normal NOR playback.
- **Gate:** 20-, 256- and 512-pixel builds pass, including transition fault recovery;
  no regression in existing shows, HTTP, DHCP, XMUP or OLED operation.

### 2. Define image v3 and compiler support — SE-02, SE-03

Use the [approved V3-C1 baseline](scenario-engine-v2/IMAGE_V3_SIGNOFF.md).
The specification is complete; the following implementation work has not started.

- [ ] Implement the [binary candidate](scenario-engine-v2/IMAGE_V3_BINARY.md)
  and widened geometry checks with independent golden vectors.
- [ ] Test direct RGB compatibility, indexed references, cycling, invalid
  indices and truncated palettes.
- [ ] Verify the approved timing contract in executable fixtures.
  For v3, `WAIT` advances the previous virtual deadline; wire time and reset
  do not accumulate. Legacy v1 starts a following `WAIT` after frame completion:
  Mist’s 72 ms wait is not a chain-independent 72 ms step. Test identical v3
  deadlines on 20-, 256- and 512-pixel chains and unchanged legacy behavior.
- [ ] Extend compiler and inspection tools. Add deterministic golden fixtures,
  legacy readers, malformed input, truncation and bounds tests.
- **Gate:** compile and validate patterns of 1, 20, 32, 64, 128, 255 and 256
  pixels. Reject pattern lengths 0 and 257, invalid operands, corrupt data
  and invalid offsets. Compiler fixtures accept canvases 511 and 512 and
  reject 0 and 513. Test a one-pixel segment at offset 511 on canvas 512;
  reject length two there. The compiler checks architectural limits only.
  At activation reject a valid canvas larger than the configured chain;
  test the same 512-pixel canvas on chains of 511 and 512.

### 3. Design and simulate NOR storage — SE-04, SE-05

- [ ] Audit protected/occupied regions, including boot A4/B3 and library show 8.
  Define versioned, sector-aligned independent A/B banks, generations, integrity
  checks, commit records, deletion markers and recovery rules. Specify the
  [identity journal](scenario-engine-v2/OWNERSHIP.md#identity-journal), redundant
  checkpoints and compaction. Bound work per pass and measure worst-case scan
  time. Mark metadata-only candidates unverified. Only the bank bound by the
  authoritative journal record may be activated, and only after full CRC and
  bytecode validation. An older bank is never a fallback.
- [ ] Build host simulation, offline inspection, backup and migration tooling.
  Inject interruption at every erase, program, verify and commit boundary,
  including journal publication and checkpoint reclamation.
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
  Return the assigned show number and generation in the verified completion result.
- **Gate:** simulated restart preserves completed shows. No accidental overwrite,
  partial visibility, conflicting writers or blocking waits during playback.

### 5. Map 256-pixel patterns to chains up to 512 pixels — SE-07

- [ ] Audit operand widths, logical lengths, fallback and framebuffer ownership.
  Use 16-bit counts and indices. Validate patterns separately from
  `1 <= canvas pixels <= physical pixels <= 512`. Test chains of 1, 20, 255,
  256, 257, 511 and 512 pixels; reject 0 and 513.
- [ ] Keep the instruction budget and add a per-pass pixel-work budget. Make
  long operations such as `FILL` and `SHIFT` resumable without exposing partial
  frames. Budget expansion, palette lookup and limiting per output pixel,
  not just per source pixel. Stress repeated 256-pixel patterns expanded
  to 512 outputs alongside network services.
- [ ] Send a full-chain black frame on reset and length changes. Explicitly
  black unused pixels on subsequent full-chain transmissions.
- **Gate:** boundary tests, legacy appearance, no out-of-range access, no residual
  LEDs after transitions, no modification of buffers still owned by DMA.

### 6. Implement timing and speed — SE-08, SE-09

- [ ] Advance a virtual animation clock by elapsed real time × speed / 100.
  Keep fractional remainders. Apply speed changes at the current animation phase.
  For a nominal step T, adjusted duration is T × 100 / speed for positive speed.
- [ ] Test validated immediate and fade-through-black switches, zero-duration
  stages and rejected candidates that leave current playback uninterrupted.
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
- [ ] Expand patterns across non-overlapping segments. Test clipped repeats,
  palette cycling and black tails. Build the [desktop simulator](scenario-engine-v2/ARCHITECTURE.md#desktop-simulator-d27)
  and compare stepped and real-time frames at matching virtual times.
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
  with eight pixels per half (768 B total, 240 µs). Both 256 pixels × 100 FPS
  and 512 pixels × 50 FPS imply 25,600 vs 3,200 nominal refill events/s,
  excluding priming and drain. Qualify the 30 µs deadline across the full
  uninterrupted 15.36 ms data burst at 512 pixels, twice the 256-pixel
  burst. Test partial final halves, underruns and reset timing. Measure
  worst-case latency with DWT and an approved GPIO probe under Ethernet and
  OLED load before changing the driver or accepting a different deadline.
- **Gate:** deployable Mist and Rainbow match reference motion and colour tests
  without special show IDs or a hidden VM. Meet DMA timing under network load.

### 8. Integrate serial management — SE-11

- [ ] Expose stable controller identity and standard read-only capabilities
  from one provider. Check persistence across renames and address changes.
- [ ] Require [D41 parity](scenario-engine-v2/ACCESS.md#d41-management-parity)
  and D42 message authentication, integrity and replay protection for XMUP.
- [ ] Extend XMUP for list, info, create, replace, data, finish, status, abort,
  delete, play, stop and settings. Define response/error fields and update Python
  tools. Confirm whether the requested serial connection is existing USART/XMUP
  or requires an RS-232 transceiver; do not assume electrical compatibility.
- [ ] Carry the 16-bit show ID and 32-bit generation in versioned XMUP fields
  for installation results and handle-based operations. Preserve legacy wire formats.
- **Gate:** install and recover by ID and generation after restart, change settings without
  re-upload, and preserve committed shows across malformed/interrupted transfers.

### 9. Integrate HTTP management — SE-12

- [ ] Review existing contract and consumers. Specify authorization for writes,
  bounded request sizes, asynchronous completion, conflicts and pagination.
- [ ] Candidate API: `GET/POST /api/v1/shows`, `GET/PUT/DELETE /api/v1/shows/{id}`,
  `POST /api/v1/shows/{id}/play`, `GET /api/v1/operations/{id}`,
  `GET /api/v1/strip/0/status`, `PATCH /api/v1/strip/0/settings`.
  Routes are not frozen. Play, replace and delete require the expected
  generation in addition to the path ID. Reject stale or missing generations;
  decide how to carry this precondition before freezing the contract.
  Apply [D30](scenario-engine-v2/COMPATIBILITY.md#old-wire-requests) to legacy RAM uploads and selection.
- [ ] Apply [D36–D42](scenario-engine-v2/ACCESS.md) to HTTP without TLS. Require
  authenticated messages, integrity, replay protection and individually
  revocable credentials. Reject missing/invalid credentials
  with 401 and insufficient permissions with 403 before reserving or writing.
  Bound bytes and time, permit one installation across both transports, and
  return an operation ID for progress. Test retries, conflicts and expiry.
- [ ] Update documentation, Postman collections and automated tests.
- [ ] Verify the [standalone manager](scenario-engine-v2/MOBILE_MANAGER.md)
  on Android and iOS without persistent browser storage. Test discovery, manual
  connection, catalogue refresh and identity/capability parity with XMUP.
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
- [ ] SE-17: qualify adaptive refresh (100 FPS target on shorter chains, 50 FPS
  target at 512 pixels). Measure actual FPS, jitter, dropped frames, timing accuracy,
  CPU, stack margins, watchdog, USART occupancy and the 30 µs DMA refill deadline
  under concurrent DHCP renewal, HTTP uploads and OLED refresh. Qualify supply
  current, voltage drop, signal integrity, PWM and reset-low timing separately.
- [ ] SE-18: document operating limits, compatibility, recovery and test evidence.
- **Gate:** meet the end-to-end completion test below. Physical programming,
  destructive tests and power interruption each require appropriate authorization,
  verified backups and a controlled recovery procedure.

## Dependencies and resource checkpoints

`0 → 1 → 2`, then storage `3 → 4` and playback `5 → 6 → 7` can proceed in
parallel. Join both before interfaces `8` and `9`, then `10 → 11`.

Apply the [resource checkpoints](scenario-engine-v2/RESOURCE_BUDGET.md) at
each phase. Revisit estimates before reserving buffers or storage regions.

## End-to-end completion test

Compile a new pattern for a chosen length, upload it over either transport,
receive its show number and generation and verify durable storage. Select with
both fields, check OLED metadata, change speed and brightness live, then switch
to a different pixel length. Restart, confirm the catalogue and saved defaults,
and install another show without rebuilding firmware. Replace an inactive show
and verify the old handle cannot play, replace or delete the new generation.
Repeat through the other transport.
