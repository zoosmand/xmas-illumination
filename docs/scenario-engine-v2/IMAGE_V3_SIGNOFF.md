# D57 — Scenario Image v3 specification sign-off

**[Approved in #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8222695646).** · [D55 binary candidate](IMAGE_V3_BINARY.md) · [D56 boundaries](IMAGE_V3_REVIEW.md#d56--execution-boundaries)

**V3-C1** is the approved Phase 0 image specification baseline. This label
identifies the linked specification and expected results, not a file field.
Keep storage version 3 and ISA 2. A change to an expected byte, verdict or
trace requires a reviewed revision of this set, never a silent fixture edit.

## Visual sampling

Use the [D52 integer sample rule and five vectors](PROCEDURAL.md#candidate-visual-sample-rule)
exactly, including modulo 2³² arithmetic, unsigned shifts and strict threshold.
A platform random library cannot guarantee matching results. Baking frames
would avoid the mixer but lose the bounded source size and arbitrary step
access. Keep the candidate mixer for visual variation, not independent streams
or management security.

Offline arithmetic check: seeds 0, 1, 123 and 4,294,967,295, each with steps
0–255 and source pixels 0–255. All five reference words matched. For each
threshold count foreground samples and immediate foreground neighbors, keeping
other coordinates fixed. Exclude the last pixel or step from the corresponding
neighbor denominator; never wrap or cross seeds.

| Threshold | Foreground / all | Next pixel foreground given foreground | Next step foreground given foreground |
|---:|---:|---:|---:|
| 16 | 16,480 / 262,144 | 1,031 / 16,413 | 1,064 / 16,415 |
| 128 | 131,204 / 262,144 | 65,561 / 130,698 | 65,554 / 130,672 |

Both neighbor rates are within 0.25 percentage points of the nominal rates
in this sample. That is a limited adjacent-sample check, not a proof of
independence or visual quality. Because the input is additive, changing a
seed by hex 9E3779B9 reproduces the next step of the old seed. Authors must
not assume that different seeds guarantee unrelated sequences. Check visual
repetition in the simulator before freeze.

## Rounding and timing

Adopt the exact [D51 arithmetic](ARITHMETIC.md#curves-and-color), not a
floating-point approximation. For finite fades normalize elapsed virtual
hundredths by flooring `elapsed × 65536 / (durationMs × 100)` after clamping.
Use the full weight 65,536 at completion. Use nearest with ties up only at
the specified interpolation, gain and output conversions, not for clock or
phase accumulation. Keep dither off in reference traces. Current estimation
and safety checks retain their own conservative rules.

Two discriminating cases:

- At normalized x = 65,535 the step, linear, ease-in, ease-out and ease-in-out
  weights are 0, 65,535, 65,534, 65,536 and 65,536 respectively. Rounded
  color can reach its target early. SYNC still uses the scheduled FADE end,
  never color equality. The next whole periodic step is not counted twice.
- At half intensity between channel codes 0 and 1, Q8.8 gives 128. Gain
  128/255 yields 64, then output code 0. Early conversion to RGB888 would
  give a different result. Compare intermediate values, not just output.

## Portable validation diagnostics

Report one deterministic primary diagnostic rather than collecting every
error on the MCU. Report a symbolic category and zero-based
absolute image byte offset. These are comparison keys for complete, immutable
v3 candidates, not HTTP statuses, XMUP numbers or source line numbers. Tools
may add context. Separate unsupported device capabilities, authorization,
resource availability, activation and runtime faults from malformed files.

Use the first failing phase below. Within a phase visit records in the stated
order, then fields in serialized order. Check available length before reading.
No need to scan past a fatal error for a smaller offset in another phase.

| Order | Category and check | Reported offset |
|---:|---|---|
| 1 | EXTENT: actual size below 24 or above 8,192 | First missing byte or 8,192 respectively |
| 2 | HEADER: fixed fields and declared bounds, excluding checksum value and feature equality | Start of offending field; 8 for L mismatch, 10 for invalid H, 20 for reserved feature bits |
| 3 | CRC: checksum mismatch | 12 |
| 4 | DIRECTORY: type, flags, offset, length in entry order | Offending entry field; last length field for unclaimed tail |
| 5 | RECORD: PALETTE, PATTERNS, SEGMENTS, PARAMETERS, META in dependency order | Record start for invalid shape, range or relationship; exact byte for bad palette index or reserved byte |
| 6 | CODE: unknown opcode, truncation, invalid operands, control flow, time or commit conflicts | Opcode start; END_LOOP for a failed re-entry or expanded duration check; exclusive CODE end if final END is absent |
| 7 | CONTROL: scripted writer or missing periodic use discovered after CODE | First conflicting parameter record start |
| 8 | FEATURES: declared mask differs from derived union | 20 |

For record truncation use the incomplete record start. An offset at an
exclusive end is a diagnostic position, never permission to read there.
At a given instruction check opcode and width before operands, then state
and timing. A CRC mismatch takes precedence over a malformed operand, but
not over an invalid fixed header. A build may decline an unsupported profile
early; compare full portable verdicts only with the full profile available.

### V3-C1 diagnostic vectors

**V3-C1 erratum 1 — [PR #207 review](https://github.com/zoosmand/xmas-illumination/pull/207#pullrequestreview-6561117494).**
SCROLL starts at 60, segment is at 61 and signed distance occupies 62–63.
The original edit at 61–62 produced −256, a valid distance. This revision
corrects the test input, not the encoding or diagnostic precedence.

Use the [109-byte example and its four resealed mutations](IMAGE_V3_BINARY.md#six-section-review-vector).
Offsets below are decimal. Each edit starts with the unmodified example.

| Mutation | Expected primary diagnostic |
|---|---|
| Extra feature at 20, resealed | FEATURES at 20 |
| Zero distance at 62–63, resealed | CODE at 60 (SCROLL) |
| Index 2 at 88, resealed | RECORD at 88 |
| Gain property at 98 with incompatible bounds, resealed | RECORD at 97 (parameter start) |
| Any of these without resealing | CRC at 12 |
| Bad H and bad CRC | HEADER at 10 |
| Index 2 at 88 and zero distance at 62–63, resealed together (CRC 9C6FB08F) | RECORD at 88 before CODE at 60 |

## Evidence and gate boundaries

The [V01–V08 matrix](IMAGE_V3_REVIEW.md#verification-matrix) supplies the
acceptance scope. V3-C1 pins these review inputs by reference:

- **V01–V02:** [63-byte red](IMAGE_V3.md#worked-candidate), [109-byte indexed](IMAGE_V3_BINARY.md#six-section-review-vector)
  and the diagnostic cases above.
- **V03–V04:** [loop traces](IMAGE_V3_ISA.md#review-vectors), [D54 verdicts](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance),
  [D56 re-entry and edit ordering](IMAGE_V3_REVIEW.md#d56--execution-boundaries)
  and [mapping vectors](IMAGE_V3_PAYLOAD.md#mapping-review-vectors).
- **V05–V06:** [phase and color](ARITHMETIC.md#review-vectors-and-cost-gates),
  seeded results above, [fade synchronization](IMAGE_V3_PAYLOAD.md#worked-timeline),
  [PRESENT](PRESENTATION.md#example-and-verification-gates), [switching](TRANSITIONS.md#review-vectors)
  and [parameter conflicts](PARAMETERS.md#acceptance-cases-for-later-implementation).
- **V07:** [v1 format](../eeprom-image-format.md), [ISA 1](../instruction-set.md),
  [v2 independent vectors](../show-image-v2.md#independent-reference-vectors)
  and [legacy playback](COMPATIBILITY.md#acceptance-cases-for-later-implementation).

**Completed:** the Scenario Image v3 specification milestone only. Phase 0
remains open. No implementation, release, format freeze or board access follows.
**Later, separately authorized:** build independent fixtures, exercise V01–V07
in actual tools and compare portable C simulator traces before requesting a
compatibility freeze. A frozen contract must not silently change existing
byte meanings. **Before deployment:** V08 integrated resource, security,
timing and electrical qualification remains mandatory. The [combined SRAM
estimate](IMAGE_V3_REVIEW.md#combined-resource-check) is not a linked result.
