# Phase 0 decision register

[Requirements](REQUIREMENTS.md) · [Roadmap and gates](../SCENARIO_ENGINE_V2_PLAN.md)

The maintainer approved D01–D57. They do not grant operational
authority, freeze binary or wire formats, or establish measured performance.

| ID | Decision | Detail |
|---|---|---|
| D01 | 256 catalogue IDs, 1–256 in 16 bits; reserve 0 for boot selection. | [Storage](STORAGE.md) |
| D02 | Target 8 KiB images in fixed sector-aligned A/B banks. | [Budget](RESOURCE_BUDGET.md) |
| D03 | One installation per upload; identity belongs to storage. | [Architecture](ARCHITECTURE.md) |
| D04 | Sequential allocation with delayed reuse. | [Storage](STORAGE.md) |
| D05 | Persistent 32-bit generations reject stale references. | [Storage](STORAGE.md) |
| D06 | UTF-8 names, independent rename and optional descriptive metadata. | [Storage](STORAGE.md) |
| D07 | Integer speed 1–1000%, default 100%. | [Execution](EXECUTION_MODEL.md) |
| D08 | Scale animation time only; preserve phase. | [Execution](EXECUTION_MODEL.md) |
| D09 | Explicit playback controls, including pause separate from speed. | [Execution](EXECUTION_MODEL.md) |
| D10 | Independent refresh (refined by D23): target 100 FPS where feasible; at 512 pixels target 50 FPS, not 100. | [Rendering](RENDERING.md) |
| D11 | Selectable interpolation, fractional rendering and optional dithering. | [Rendering](RENDERING.md) |
| D12 | Separate chain, canvas and pattern lengths; clear unused output. | [Rendering](RENDERING.md) |
| D13 | Install without interrupting playback unless play is requested. | [Storage](STORAGE.md) |
| D14 | Configurable startup, safe dark fallback. | [Storage](STORAGE.md) |
| D15 | Temporary RAM preview with explicit promotion. | [Storage](STORAGE.md) |
| D16 | Explicit saves in a redundant journal. | [Storage](STORAGE.md) |
| D17 | Preserve legacy content and timing; separate identity namespace. | [Storage](STORAGE.md) |
| D18 | Placement, direction, repetition, mirroring, scaling and segmentation. | [Rendering](RENDERING.md) |
| D19 | Requirements gathering complete; see the scope review below. | [Scope](REQUIREMENTS.md) |
| D20 | Isolated writers, build profiles and permission groups. | [Storage](STORAGE.md) |
| D21 | Deadline-based v3 execution and logical commits. | [Execution](EXECUTION_MODEL.md) |
| D22 | Mandatory calibrated current limiting and safe failure. | [Power](POWER_MANAGEMENT.md) |

## Scope review

These decisions refine D01–D22. See the [nine outcomes](REQUIREMENTS.md#reviewed-scope).

| ID | Decision | Detail |
|---|---|---|
| D23 | RET6: expand 1–256 source pixels at runtime onto a 1–512 pixel chain. Adapt refresh without changing v3 animation time. | [Rendering](RENDERING.md) |
| D24 | R27, R28: one active scenario, disjoint segments and validated immediate or fade-through-black switches. | [Execution](EXECUTION_MODEL.md) |
| D25 | R29, R34b: manual navigation, no playlist or seeking. | [Alternatives](FUTURE_FEATURES.md) |
| D26 | R31: one optional embedded palette with indexing and cycling. | [Rendering](RENDERING.md) |
| D27 | R36: basic visual simulator using the same portable C engine. | [Architecture](ARCHITECTURE.md) |
| D28 | R39b, R40: UID-derived device identity and shared standard capability report. | [Architecture](ARCHITECTURE.md) |
| D29 | R41: manual entry and on-demand discovery without persistent device memory. | [Mobile](MOBILE_MANAGER.md) |

## Legacy compatibility and installation defaults

[Review #198](https://github.com/zoosmand/xmas-illumination/issues/198) refines D14, D17, D20 and D22.

| ID | Decision | Detail |
|---|---|---|
| D30 | Preserve read-only v1/v2 content and timing separately from the catalogue. Disable old controls by default; any opt-in adapter requires security review. | [Compatibility](COMPATIBILITY.md#d30-legacy-compatibility) |
| D31 | Default to off. Require confirmed installation and validated safety settings before color output. Never infer a boot selection. | [Commissioning](COMPATIBILITY.md#d31-safe-installation-defaults) |

## Image ownership and durable handles

[Review #199](https://github.com/zoosmand/xmas-illumination/issues/199) refines
D02, D04, D05, D13 and D15.

| ID | Decision | Detail |
|---|---|---|
| D32 | Keep an immutable active image in SRAM independent of NOR, even across consecutive replacements. | [Playback](OWNERSHIP.md#keep-playback-independent-of-storage) |
| D33 | Share one exclusive staging buffer across transports, preview and navigation. Reject conflicts as busy. | [Arbitration](OWNERSHIP.md#one-staging-owner) |
| D34 | Persist per-ID 32-bit generations and tombstones. Never wrap or silently reset counters. | [Identity](OWNERSHIP.md#per-id-generations) |
| D35 | Publish identity changes through a separate authoritative journal with redundant checkpoints and power-loss-safe compaction. | [Recovery](OWNERSHIP.md#identity-journal) |

## Management access

[Review #200](https://github.com/zoosmand/xmas-illumination/issues/200) refines
D20 for HTTP and XMUP.

| ID | Decision | Detail |
|---|---|---|
| D36 | Enforce the same device-side permissions on both transports. | [Roles](ACCESS.md#d36-one-authorization-decision-for-both-transports) |
| D37 | Originally required protected channels. D40–D42 replace the channel requirement with message protection. | [Revision](ACCESS.md#revision-of-d37) |
| D38 | Require trusted local enrollment and individually revocable credentials. No default passwords. | [Enrollment](ACCESS.md#d38-controlled-enrollment-and-revocable-access) |
| D39 | Bound sessions and recheck authority before activation and durable publication. | [Lifetime](ACCESS.md#d39-session-and-operation-lifetime) |

## RET6 management without TLS

[Review #204](https://github.com/zoosmand/xmas-illumination/issues/204) revises
D37. D36, D38 and D39 remain in force.

| ID | Decision | Detail |
|---|---|---|
| D40 | Do not implement TLS or HTTPS on STM32F103RET6. | [Scope](ACCESS.md#revision-of-d37) |
| D41 | Provide full, equivalent device management over HTTP and USART/XMUP. | [Parity](ACCESS.md#d41-management-parity) |
| D42 | Require application-layer authentication, integrity and replay protection on both paths. Traffic confidentiality is not required. | [Protection](ACCESS.md#d42-message-protection) |

## Scenario Image v3 container

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8215748748)
approved these architectural directions, not a byte-level freeze.

| ID | Decision | Detail |
|---|---|---|
| D43 | One portable scenario per exact-length file, at most 8 KiB. | [Container](IMAGE_V3.md) |
| D44 | 24-byte fixed header and packed six-byte section entries. | [Layout](IMAGE_V3.md#d44--section-layout) |
| D45 | Whole-image CRC excluding its field, exact feature mask and staged validation. | [Acceptance](IMAGE_V3.md#d45--integrity-and-acceptance) |

## Scenario Image v3 instruction encoding

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216110609)
approved the control-flow rules, not the opcode assignments or rendering semantics.

| ID | Decision | Detail |
|---|---|---|
| D46 | One-byte opcode, fixed operands per opcode, structured loops with proven time progress and bounded validation. | [Encoding](IMAGE_V3_ISA.md) |

## Scenario Image v3 sources and mapping

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216281919)
approved the architecture and resource planning targets, not measured capacity.

| ID | Decision | Detail |
|---|---|---|
| D47 | Share immutable RGB, indexed, gradient and wheel sources across disjoint segments. Use explicit transforms, local palette rotation and bounded typed controls. | [Mapping](IMAGE_V3_PAYLOAD.md#d47--sources-and-mapping) |

## Scenario Image v3 logical execution

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216567384)
approved logical execution, not physical presentation or measured budgets.

| ID | Decision | Detail |
|---|---|---|
| D48 | Atomic non-blocking SHOW, effects continuing after END, one effect per segment, finite-only SYNC and bounded phase-preserving playback. | [Execution](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution) |

## Discrete presentation

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216985975)
approved the transmission contract, not optical visibility or pulse duration.

| ID | Decision | Detail |
|---|---|---|
| D49 | Optional PRESENT commits one required sample and yields the VM until matching full-frame completion or bounded failure. | [Presentation](PRESENTATION.md) |

## Scenario transitions

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8217659714)
approved the switch policy; timing limits remain unqualified.

| ID | Decision | Detail |
|---|---|---|
| D50 | Default to immediate switching. Use real-time stages, a frozen outgoing scene, confirmed black for non-immediate switches and one safe handoff. | [Transitions](TRANSITIONS.md) |

## Rendering arithmetic

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218189569)
approved the arithmetic architecture, not a generator or new source record.

| ID | Decision | Detail |
|---|---|---|
| D51 | Preserve rational phase, use five fixed-point curves, Q8.8 colors, whole-entry cycling and explicit per-source seeds sampled by logical coordinates. | [Arithmetic](ARITHMETIC.md) |

## Procedural sources

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218361226)
approved the primitives, not final generator or encoding assignments.

| ID | Decision | Detail |
|---|---|---|
| D52 | One seeded two-color mask, moved with SCROLL or regenerated at logical steps with RESAMPLE. Defer particles and show-specific instructions. | [Procedural sources](PROCEDURAL.md) |

## Live parameters

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218709942)
approved the live-control policy, not wire fields or persistent record layouts.

| ID | Decision | Detail |
|---|---|---|
| D53 | Expose up to eight opt-in gain and local-speed controls with author ranges. Apply phase-preserving RAM edits atomically with instance and revision checks. Save explicitly; defer other types. | [Live parameters](PARAMETERS.md) |

## Validator agreement

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8219495793)
approved the common acceptance rules, superseding the earlier SYNC estimate.

| ID | Decision | Detail |
|---|---|---|
| D54 | Use one deterministic acceptance policy for commit conflicts, loop dependencies and absolute FADE deadlines across all tools. | [Validation](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance) |

## Binary assignments

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8219728605)
approved the specification candidate, not a format freeze.

| ID | Decision | Detail |
|---|---|---|
| D55 | Use the consolidated v3 header, section, feature, record, opcode and reserved-value assignments. | [Binary candidate](IMAGE_V3_BINARY.md) |

## Deterministic execution edge cases

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8220501277)
approved these refinements without changing the D55 assignments.

| ID | Decision | Detail |
|---|---|---|
| D56 | Check gain conflicts on loop re-entry and keep live edits outside unfinished same-time instruction groups. | [Final review](IMAGE_V3_REVIEW.md#d56--execution-boundaries) |

## Scenario Image v3 specification sign-off

[Review #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8222695646)
completes the image specification milestone only. Phase 0 remains open.

| ID | Decision | Detail |
|---|---|---|
| D57 | Adopt V3-C1: seeded visual sampling, fixed-point rounding, diagnostic precedence and V01–V08 acceptance criteria. Defer format freeze pending portable conformance and separate approval. | [Sign-off](IMAGE_V3_SIGNOFF.md) |

Before closing Phase 0, review
[security feasibility](ACCESS.md#feasibility-and-verification-gates), the remaining manager and storage contracts,
the mobile feasibility plan and the resource and electrical assumptions.
Implementation and physical qualification are separate milestones.
