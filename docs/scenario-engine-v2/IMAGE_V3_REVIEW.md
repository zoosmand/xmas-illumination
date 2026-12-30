# Scenario Image v3 — consistency and resource review

[Issue #206](https://github.com/zoosmand/xmas-illumination/issues/206) · [Decision register](DECISIONS.md) · [Container](IMAGE_V3.md)

**Phase 0 finding: D43–D57 establish V3-C1, not a byte freeze.**
The layouts fit the worked examples. D54 resolves the validator policy;
implementation agreement still needs independent fixtures. The largest known
SRAM risk is scaling legacy storage and framebuffer copies alongside v3.
No v3 executable exists. No deployment or implementation is authorized.

## Cross-checks

| Contract | Review result |
|---|---|
| [D43–D45 framing](IMAGE_V3.md) | Three mandatory sections give H=42. Eight sections give H=72. Minimum structural candidate with one RGB sample, one segment and END only is 62 B (dark); adding SHOW gives the 63 B red example. Maximum CODE with those minimal data sections is 8,131 B. A header length check alone cannot establish validity. |
| [D46 ISA](IMAGE_V3_ISA.md) | 15 distinct opcodes including PRESENT and RESAMPLE, widths 1–9 B. A dense table through hex 15 has 22 slots, seven invalid. All fit an empty 32-byte validation pass. Signed i16 displacement is not an unsigned pixel count. |
| [D47 mapping](IMAGE_V3_PAYLOAD.md#d47--sources-and-mapping) | Pattern size and segment count are independent of canvas and physical length. Pixel index 255 and palette index 255 are valid only against sufficiently large sources/tables. A 512-pixel canvas cannot activate on 511 LEDs. |
| [D48 execution](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution), [D49 PRESENT](PRESENTATION.md), [D50 switching](TRANSITIONS.md) | Only one VM. Ordinary SHOW need not transmit. A required frame cannot be acknowledged by a transition clear, idle status or an earlier token. Cancellation starts at takeover, not during validation. |
| [D51 arithmetic](ARITHMETIC.md), [D52 mask](PROCEDURAL.md), [D53 parameters](PARAMETERS.md) | Validate source kinds on every binding. RESAMPLE uses its own step/remainder rule, not the cyclic motion modulus. A live speed edit must preserve both. Gain controls conflict with scripted gain writers even if these occur only inside loops. |

**Limits are not additive entitlements.** Nine full RGB patterns, one full
indexed pattern, a 256-entry palette, eight segments and eight controls use
`9×772 + 260 + 770 + 96 + 64 + 60 = 8,198 B` before CODE or metadata.
Reject oversize at compilation; do not silently reduce resolution, drop
controls or truncate data. Preserve three independent checks: architectural
validity, build capabilities and installation compatibility.

## D54 — deterministic acceptance

**[Approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8219495793).**
Without a common strength of proof, an optimizing compiler and a bounded
device validator could disagree. For example, a 300 ms FADE
committed at zero followed by WAIT 100, SYNC and AT 300 is executable. A
validator adding the full duration again at SYNC computes 400 and rejects.

| Approach | Benefit | Cost |
|---|---|---|
| Simulate every iteration | Straightforward for tiny counts | Nested 65,535 counts and infinite loops make this unbounded. Reject. |
| Allow tool-specific proofs | Flexible compiler | Files may pass on the desktop and fail on an otherwise compatible controller. |
| **Common bounded rules** | Same verdict, no iteration expansion or instruction map | Requires explicit conflict rules, fixed loop summaries and some conservative rejections. |

Apply these rules to all v3 producers and consumers. They do not change v1/v2.

1. **One write per property per commit.** From the initial state or previous
   SHOW/PRESENT, allow at most one BIND, one GAIN and one effect command
   (start or STOP) per segment. Expand STOP masks for this check. BIND must
   precede a start on that segment. Reject GAIN with a new FADE or an
   outstanding fade binding; first commit STOP to release that binding,
   including after completion. BIND alone cancels the previous effect at
   commit. A GAIN and SCROLL may coexist. No last-writer-wins behavior.
   These limits apply to explicit instructions, not initial SEGMENTS values.
2. **Track source requirements through loops.** For each segment summarize
   the kind required before its first local BIND and its last bound kind,
   or unchanged. CYCLE requires indexed; RESAMPLE requires mask. Check first
   entry and, for count zero or greater than one, the last-to-first edge.
   A source-changing repeated body that uses a kind-dependent instruction
   before a local BIND must prove that kind on both edges. Compose nested
   summaries in order, never unroll. Check every BIND against geometry even
   if a later commit overwrites it.
3. **Use known finite endpoints, not elapsed time plus duration.** Outside
   loops record each committed FADE end as checked `D + duration`. Completed
   fades keep the endpoint until cancelled or replaced. SYNC advances to the
   latest selected endpoint or D, whichever is later. Reject missing or
   uncertain targets. This replaces the former whole-duration estimate
   while preserving monotonic AT. A later AT equal to the result is legal.
4. **Bound loop time and uncertainty.** Keep D46 positive-duration and depth
   rules. Track the largest relative FADE end in each loop. Check the last
   finite iteration's peak as well as total elapsed time, propagating peaks
   through nesting. Check the first infinite iteration and guard additions
   at runtime. After any loop, retain untouched slots; mark slots with effect
   starts, STOP or BIND inside it uncertain for SYNC or GAIN. A fresh FADE
   establishes a known endpoint. A committed STOP establishes idle. This
   conservative restriction also applies to count one; a compiler may emit
   a straight-line equivalent instead. No AT or SYNC in any loop.
5. **Separate verdicts.** First validate immutable sections, then CODE against
   the checked ordinal tables, then cross-check features and live controls.
   Check dependencies at pending-edit time and publish facts at commit. Use
   matching error category and image offset in fixtures. Additional authoring
   warnings must not change the portable accept/reject result. Never use a
   code path that executes a candidate to validate it.

Review cases: reject two starts, start then STOP, overlapping STOP masks,
GAIN then FADE and duplicate BIND before one commit. Accept two independent
segment starts. For indexed input, `CYCLE; SHOW; BIND RGB; SHOW; WAIT 1`
inside LOOP 1 passes the source check; LOOP 2 fails on re-entry. For the
300 ms fade above accept AT 300 and reject AT 299. Test malformed programs
with a recomputed CRC and service boundaries inside every loop summary.

## Combined resource check

Baseline: clean `make NOR_PROFILE=library W5500_HTTP=1` and matching
`check-firmware` on the existing RET6 build. This is closer to the intended
concurrent services than the default read-only build, **not** a v3 measurement.

| Existing profile | Flash | Reserved SRAM including MSP and alignment |
|---|---:|---:|
| Read-only default | 15,344 B | 5,848 B |
| HTTP library | 40,716 B | 19,048 B |

HTTP SRAM is 156 B data + 4 B alignment + 17,864 B BSS + 1,024 B MSP.
The 1,024 B application and 512 B idle stacks are already in BSS. Flash
headroom is 90,356 B to the 128 KiB target, not a prediction of compiler,
engine or management costs. Host tools do not occupy MCU Flash.

| Planning scenario, not linked | SRAM change | Running total |
|---|---:|---:|
| HTTP library baseline | +19,048 | 19,048 |
| Replace, do not duplicate, [two 4 KiB legacy images](../../App/Src/show_bank.c) | −8,192 | 10,856 |
| [Two 8 KiB images, output pair, identity rows, indexes and three descriptor sets](IMAGE_V3_PAYLOAD.md#cost-and-verification-gates) | +23,984 | 34,840 |
| Raw VM and validation loop fields (16 + 40), PRESENT (12), transition (24), control sets (48) | +140 | 34,980 |

**14,172 B remain to the provisional 48 KiB target in this model only.**
This is not a worst case. It retains small legacy state and assumes the
new buffers also serve legacy images under their original exact extents,
validators and timing. Prove ownership and cancellation before taking the
8,192 B credit. It assumes phase, frozen positions and RESAMPLE state fit
inside the illustrative 48 B descriptors; measure actual aligned structures.
Every extra 16 B per descriptor costs 384 B across 24 copies. D54 summaries,
validation cursors, revision tokens, security, journals, management buffers,
stack growth and other changes are **not priced**. D54 alone needs space for
eight u64 endpoints (64 B) and four u64 loop peaks (32 B) if stored directly,
plus masks and source summaries. No heap or additional tasks.

### Sensitivity to legacy copies

The HTTP map contains six 20-pixel RGB stores: [main framebuffer](../../Core/Src/scenario_ws2812.c),
[VM transmit](../../App/Inc/scenario_vm.h), [player black](../../App/Inc/scenario_player.h),
[strip control](../../App/Src/strip_control.c) and [two test buffers](../../App/Src/strip_test.c).
A blanket increase from 20 to 512 adds `6 × 492 × 3 = 8,856 B` of pixel
payload before alignment if all remain. Keeping the separate 8,192 B bank
cache **and** growing all six alongside the new pair would give 52,028 B,
2,876 B over target even before unpriced items. This is a counterexample,
not a proposed third image or a measured link failure. The RET6 hard ceilings
remain 64 KiB SRAM and 512 KiB Flash.

Prefer explicitly sized legacy state, shared active/staging roles and a
single physical output pair. Budget optional dither (+1,536 B), full Q8.8
scratch (+3,072 B) and larger DMA halves (+672 B) separately, not by default.
At 512 pixels two full rendering passes of 32 pixels per service pass need
at least 32 passes per sample, more than one per tick at the 50 FPS target.
The 15.36 ms data burst and 30 µs DMA refill deadline are separate constraints.
Measure concurrency; neither a memory estimate nor the simulator proves FPS.

## D56 — execution boundaries

**[Approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8220501277).** The final review found two cases where identical
bytes could produce different results without changing any D55 assignment.

### Gain after a loop back-edge

[D54](#d54--deterministic-acceptance) checks source kinds at loop re-entry.
Gain also depends on the state left by the preceding iteration. Consider an
initially idle segment, no live controls, and this semantic example:

```text
LOOP 2
    GAIN 0 128
    SHOW
    FADE 0 0 10 LINEAR
    SHOW
    WAIT 10
END_LOOP
END
```

The first GAIN is legal. The second sees a completed but still bound FADE.
A single forward scan would miss the conflict. LOOP 1 has no re-entry and
passes. LOOP 2 and LOOP 0 must reject. Inserting a committed STOP after the
WAIT and before END_LOOP makes all three pass. STOP and GAIN in the same
commit would not release the binding in time.

Extend the bounded D54 summary instead of simulating iterations or
banning GAIN in all loops. For each segment record whether an incoming
gain-safe slot is required before the first committed slot change. Summarize
the exit as unchanged, safe, fade-bound or uncertain. Check first entry and
every possible back-edge against the requirement. A pending edit never
counts as a prior commit. Compose nested summaries, propagating requirements
through unchanged slots. Apply D54's conservative uncertainty **after** a
loop, not in place of its own back-edge check. A required safe slot rejects
fade-bound or uncertain input. Eight requirement bits and two exit bits per
segment cost three raw bytes per level, 12 B at depth four, before alignment
or reuse. Keep the existing per-pass limits.

### Same-time actions split across service passes

[D48](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution) orders live edits
after program actions at the same virtual instant. A service yield is not
necessarily the end of that instant. An unbounded input queue would preserve
requests but violate bounded service. Applying an edit immediately between
instructions would make results depend on the scheduler.

Return busy for a [D53](PARAMETERS.md) edit while actions due
at the sampled virtual now remain unfinished. Accept at a clean boundary:
no pending commit, no outstanding PRESENT or switch takeover, and either
END reached or next deadline strictly later than the sampled virtual now.
Check target and revision again at acceptance. Busy changes neither value
nor revision. Do not retain the edit. Order accepted edits at equal virtual
time by acceptance sequence.

| Program or event | Expected result |
|---|---|
| SHOW; WAIT 0; SHOW; WAIT 100 at V=0 | Busy after WAIT 0. After the second SHOW and WAIT 100, apply at V=0 if time has not advanced. |
| Pass budget ends with AT equal to V | Busy until the remaining due actions finish. |
| PRESENT completes with another action due at V | Completion releases the VM, not the live-edit gate. |
| Paused at a clean boundary | Gain can change; local speed takes effect on resume. |
| Paused with unfinished due work | Edit stays busy until a clean boundary. Never advance virtual time or run the VM just to accept an edit. |

These rules affect author-declared parameters, not stop, resume, safety
intervention or the separate global brightness path. No new instruction,
message, persistent field or image version is proposed.

## Verification matrix

Traceability for the D55 candidate. **Reviewed** means static document
checks only. All v3 tool, simulator and device verdicts are future work.
The [detailed case list](IMAGE_V3_PAYLOAD.md#cost-and-verification-gates)
and specialist reviews supply the inputs; this table specifies the evidence.

| Group | Required comparison | Evidence now / still needed |
|---|---|---|
| V01 framing | Independent bytes → compiler and canonical disassembly round trip. Compare full extent, odd offsets, CRC and opaque sections. | Reviewed [63 B](IMAGE_V3.md#worked-candidate) and [109 B](IMAGE_V3_BINARY.md#six-section-review-vector) examples. Add exact 512, 4,096 and 8,192 B v3 files and reject 8,193 B. |
| V02 malformed data | Compare host and cooperative C verdict, error category and image offset. No execution, publication or playback change. | Four resealed mutation CRCs documented. Add every truncation, bad UTF-8, section, mask, opcode and operand class. Apply [D57 diagnostic precedence](IMAGE_V3_SIGNOFF.md#portable-validation-diagnostics). |
| V03 control flow | Same PC, deadline and commit trace for valid inputs; reject invalid loops without expansion. | Cover D54 and D56, depth 4/5, duration overflow, unreachable tails and all validation yield boundaries. |
| V04 mapping | Compare compiler geometry and device activation separately. Compare intermediate scene samples with the portable simulator. | Require 255/256 and 511/512 boundaries, mirror centers, clipped repeats, singleton scaling, reversed placement and black tails. |
| V05 motion | Compare exact phase, palette indices and fractional colors at equal V under stepped and late refresh. | Pin [Mist and Rainbow](ARITHMETIC.md#review-vectors-and-cost-gates), easing endpoints and [seeded samples](PROCEDURAL.md#candidate-visual-sample-rule); compare final RGB only with matching safety and frame history. |
| V06 management and transport | Fake clock and transport: verify frame ownership, fault and cancellation traces, parameter revisions and save isolation. | Exercise pause, takeover, stale completion, PRESENT timeout, failed black clear, concurrent edits and rejected settings. |
| V07 compatibility | Preserve v1/v2 exact bytes, independent namespaces, multi-entry selection and post-frame timing. | Existing host tests are baseline evidence, not proof of mixed-version dispatch or integrated v3 playback. |
| V08 resources | Integrated link maps, stack margins, worst-case service time and DMA measurements under concurrent load. | [Budget review](#combined-resource-check) is an estimate. No v3 fit, FPS or electrical qualification yet. |

## Remaining gates

[D57 specification sign-off](IMAGE_V3_SIGNOFF.md) is complete. It does not
close Phase 0 or authorize implementation.

1. **Portable conformance, separately authorized:** implement independent
   fixtures and compare real tool and simulator results for V01–V07. Keep
   the candidate revisable until this comparison passes. A format freeze
   requires separate explicit sign-off.
2. **Target release, separately authorized:** qualify V08 including
   [message protection](ACCESS.md), stack and timing margins, sustained lag,
   presentation and transition timeouts, current limiting and recovery.
   These measured limits are not portable file fields. Hardware and storage
   operations require their own permissions.
