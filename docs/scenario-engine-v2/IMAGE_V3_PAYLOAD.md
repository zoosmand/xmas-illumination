# Scenario Image v3 — payload and verification review

**[D47 mapping approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216281919); [D48 logical execution approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216567384).** See the [approved container directions](IMAGE_V3.md)
and [approved ISA 2 encoding and control flow](IMAGE_V3_ISA.md). Use packed
little-endian fields and zero-based local IDs. No implementation or ABI freeze.

## D47 — sources and mapping

Use **immutable sources shared by independent segment descriptors**.
The image describes a logical canvas, never the controller's physical extent.

```text
pattern P (1–256) ──┬── segment 0 [offset, offset + length) ──┐
                   └── segment 1 [offset, offset + length) ──┤
other patterns ──────── other disjoint segments ───────────────┘
                                        ↓
                     canvas C (1–512, gaps black)
                                        ↓ show placement, then device orientation
                     chain N (1–512, unused pixels black)
```

| Approach | Example cost: 32 RGB samples repeated across 512 pixels | Trade-off |
|---|---:|---|
| Compiler duplicates samples | 1,536 B of RGB alone | Simple reads but a single 512-pixel source violates D23. Splitting duplicates data and complicates synchronized edits. |
| Mutable source copy per segment | 96 B per 32-pixel copy; up to 6,144 B for eight maximum sources per state | Easy destructive edits, expensive pending/committed snapshots. |
| **Shared immutable source** | 100 B pattern + 12 B mapping in file | No per-tile copy. Compute transforms per output pixel; qualify worst-case CPU load. |

### Candidate section records

See the [D55 record layouts](IMAGE_V3_BINARY.md#record-layouts) and
[D53 property limits and conflict checks](PARAMETERS.md). Use one pattern
ordinal space across all five source kinds.

Derive record counts by consuming the exact section extent, not a terminator.
Reject missing records, partial final records, unknown kinds, nonzero reserved
fields and excess counts. Pattern IDs follow record order. Parse all records,
even unused ones. A dense u16 offset index for 64 patterns costs 128 B per
image but avoids a variable scan on BIND. An explicit offset for every pattern
in the file would add up to 128 B and still need record validation. Eight
12-byte mappings cost 96 B in the file; eight controls cost at most 64 B.
These are approved planning targets, not measured concurrency guarantees.

### Colors and palette

A pattern has 1–256 pixels independently of the canvas. A full indexed source
with 16 colors costs 310 B including both record headers vs 772 B direct;
with 256 colors it costs 1,030 B. Prefer direct RGB unless sharing, cycling or
size favors indices. Gradient interpolates endpoints across P−1 intervals
(first color if P=1); wheel interpolates cyclically across six equal intervals
at `6i/P`. No device-specific GRB order in the file.

Use a u16 count even for 256 palette entries (`00 01`), but u8 for each
index (0–255). Keep RGB and indexed patterns distinct; a direct triple is
never a palette reference. For S total indexed samples and K shared colors,
compare `3S` direct to `S + 2 + 3K + 6` indexed, including the additional
section entry and excluding equal pattern headers. For one 256-pixel source
and K=16 this saves 456 B. Four-bit packing would save another 128 B but
limit colors to 16 and require nibble and odd-tail rules. Use byte indices.

Use local rotation, not palette rewriting. For a signed whole-entry shift r,
look up `(index + r) mod K` with a nonnegative result. Example: palette
`[red, green, blue]`, indices `[0,2]`, shift +1 → `[green, red]`; shift −1
→ `[blue, green]`. A second segment sharing the same bytes stays unchanged.
Resolve each index before interpolating colors, never interpolate index numbers.
Reject missing or duplicate tables and every out-of-range index before playback.

### Geometry and transform order

Check every segment in increasing offset order, positive length, previous end
≤ offset and widened end ≤ canvas. Validate all BIND alternatives against mode.
At activation add the external u16 placement to the canvas in wider arithmetic;
require the entire result within the configured 1–512 chain. Apply device
orientation last and black all gaps and unused output per [D12](RENDERING.md).
No narrowing at 256 or 512. Example: offset 511, length 1 ends at 512;
length 2 fails. Physical length is not a pattern or canvas field.

For show placement A, segment offset O and local pixel j, logical position
`x = A + O + j` maps to physical `x` or `N−1−x` for reversed wiring. Require
`A + C ≤ N`, not just that the last lit pixel fits. Neither A nor N is read
from the image. Never infer mirroring or automatic stretching from chain size.

Mode bits 0–1: exact, repeat, nearest scale, linear scale respectively.
Bits 2–3: none, inward, outward, invalid. Bit 4 reverses source direction;
reject higher bits. For destination index `j` in length `L`:

1. Without mirror use `k=j, M=L`. Inward uses `k=min(j,L−1−j)`,
   `M=ceil(L/2)`; outward uses `M−1−k` from inward. Thus ABC inward over
   five gives ABCBA, over six ABCCBA. One odd center, no double write.
2. Exact requires M=P; repeat uses `k mod P` (clip final tile). Scale maps
   `k(P−1)/(M−1)` with zero for M=1. Nearest ties round up; linear keeps
   the fraction. Reverse by reflecting around P−1. Use widened intermediates.
3. Subtract scroll phase modulo P, resolve adjacent samples with wrap, apply
   palette rotation before color interpolation. CYCLE shifts indexed lookups
   by whole entries modulo count, never mutates the shared palette. Sample
   fractional color before gain and the [mandatory output path](POWER_MANAGEMENT.md).

Spatial nearest rounding applies before reversal and motion. For a fractional
scroll, step motion uses whole steps; smooth motion can interpolate adjacent
samples even on a nearest-scaled segment. Linear scaling alone never wraps
its last endpoint to the first. Keep intermediate products at least u32:
`511 × 255 = 130,305` already exceeds u16 before fractional interpolation.

### Mapping review vectors

Letters are distinct source colors. Vectors use zero phase and unity gain;
intermediate channel values precede output limiting and quantization.

| Input | Expected result |
|---|---|
| ABC → 5 exact / repeat / reversed repeat | Reject / ABCAB / CBACB. Reversing the clipped output instead would incorrectly give BACBA. |
| ABC → 5 inward / outward, exact | ABCBA / CBABC. Six outward pixels give CBAABC. |
| ABC → 5 nearest | ABBCC (ties round up). One destination selects A, or C if reversed. |
| Red levels 0, 100 → 5 linear | 0, 25, 50, 75, 100. A singleton source stays constant. |
| P=256, repeat over 511 / 512 | Last source index 254 / 255. No special meaning for a low byte of zero. |
| N=8, C=5, A=2, ABC at O=1 | `...ABC..` normally, `..CBA...` with reversed wiring; dots black. A=4 fails even if the source is shortened. |
| C=512, segments [0,256) and [256,512) | Valid adjacency. Starting the second at 255 overlaps; offset 65,535 plus length 2 must not wrap. |
| Direct P=256 rebound to P=255 under exact M=256 | Reject the candidate even if the initial binding fits. |

D47 concerns representation and mapping. D48 still owns when edits take effect,
phase arithmetic, allowed simultaneous effects and live-control conflicts.

## D48 — time and bounded execution

**Approved logical model.** Keep [D07–D09, D21 and D24](EXECUTION_MODEL.md) and
[D46 loop validation](IMAGE_V3_ISA.md#control-flow-and-progress). Decide
logical execution here, not final opcodes, measured budgets or minimum
physical presentation. Use one VM, one timeline and no per-effect tasks.

### Three different times

| Value | Owner | Meaning |
|---|---|---|
| Real tick | Platform | Wrap-safe elapsed milliseconds. DMA, network, safety and watchdog time never scale. |
| Virtual now V | Playback | Elapsed animation time integrated at global speed. Pause freezes V. |
| Deadline D | VM | Scheduled time of the next action. Service may be late; never replace D with V to catch up. |

Start V and D at zero. Store whole milliseconds in u64, plus a separate
remainder for V. For elapsed ticks Δ and global speed G percent, add the
quotient of `(Δ × G + remainder) / 100` to V and retain the modulus. Widen
before multiplication. Sample often enough to distinguish tick rollover;
check timeline overflow. Account for elapsed time at the **old** rate before
a change. At 50%, two 1 ms updates produce exactly 1 virtual ms. Pause
preserves the remainder and resume excludes the entire paused interval.

Run instructions only while D ≤ V, subject to budgets. Each instruction
takes effect at D, not at the service tick. Within one timestamp use program
order. Log accepted live edits with their virtual timestamps and sequence;
apply after program actions at the same instant, in acceptance order. If
catch-up prevents that ordering, report busy for new parameter edits rather
than queueing unbounded input. Never gate emergency stop or safety controls
on catching up. Keep brightness adjustments available while paused.

| Operation | Logical result |
|---|---|
| WAIT n | Add n to D. WAIT 0 instead yields one service pass with D unchanged. |
| AT t | Set D to absolute t from scenario start; never move backward. D46 excludes AT and SYNC in loops. |
| SHOW | Publish pending edits atomically at D. No wait for transmission and no implicit clock advance. |
| [PRESENT](PRESENTATION.md) | Commit as SHOW, then yield this VM until matching transmission through reset-low or bounded failure. No deadline advance. |
| SYNC mask | Set D to max(D, selected committed finite end times). A completed FADE is still synchronizable until replaced or stopped. |
| END | Stop fetching. Hold the last commit and continue sampling its effects. Playback stop, unlike END, resets the show and requests black. |

### Concurrent effects and commits

| Model | Cost and consequence |
|---|---|
| One global effect | Minimum state but cannot animate disjoint segments independently (R26). |
| **One slot per segment** | Up to eight independent slots. Constant lookup and one unambiguous mask bit per segment. No simultaneous scroll and fade on the same segment. |
| Multiple slots per segment | More expressive, but needs effect IDs, conflict rules and separate synchronization targets. Three dedicated slots per segment would reserve 24 instead of eight. |

Use one slot per segment. Initialize pending descriptors from SEGMENTS
and validated overrides; keep output black until the first SHOW or PRESENT. A commit
starts all newly requested effects together. Unchanged effects retain phase;
a bare SHOW never restarts them. Reject unpublished edits crossing WAIT, AT,
SYNC, LOOP, END_LOOP or END. Multiple SHOWs at the same D are ordered logical
commits, not a promise of multiple physical frames.

- BIND selects a validated source, resets spatial and palette offsets and
  cancels the previous effect at commit. GAIN sets the local gain. Keep
  static transforms independent of motion.
- SCROLL, CYCLE and RESAMPLE are periodic. CYCLE requires an indexed source;
  RESAMPLE requires a seeded mask. FADE
  interpolates from the current gain to the target over positive global
  virtual milliseconds and holds the endpoint. Local speed affects periodic
  motion only, never FADE end times or VM deadlines.
- Before replacing or stopping a slot, evaluate it at D and retain its
  current offset or gain, not a framebuffer. STOP mask freezes the selected
  effects on commit; stopping an idle slot is harmless. A replacement starts
  from the retained state unless BIND resets it. Enforce [D54 commit conflicts](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance):
  at most one BIND, one GAIN and one start or STOP per segment per commit.
  BIND must precede a start. Reject GAIN with a new or still-bound FADE,
  even after completion. Commit STOP first to release that binding.
- Reject empty or out-of-range masks. SYNC rejects absent, stopped, periodic
  or uncertain targets. Track effect type and finite end per segment; on loop
  exit apply D54 uncertainty rules even for count one. Reject live gain controls on
  segments with scripted gain writers. Validate all control ranges and
  bindings before activation, not on first use.

### Worked timeline

Two segments initially at gain zero, with linear fades. Mask 03 selects both.
These are semantic examples, not compiler input.

```text
FADE 0 200 300 linear
FADE 1 160 800 linear
SHOW                    D = 0; both start
WAIT 100                D = 100
SYNC 03                 D = max(100, 300, 800) = 800
WAIT 200                D = 1000
END
```

At V=150 the gains are 100 and 30, even if the first service was late.
At V=800 both have reached their targets. At constant 200% speed, END is
due at 500 real ms regardless of chain length. If instead running at 100%
for 200 ms, pausing for 300 ms, then resuming at 200%, END is due at real
900 ms. These are logical deadlines, not measured display times. Compare
with a periodic SCROLL in slot 1: the same SYNC must reject the candidate.

### Sampling and overload

Integrate local speed against virtual elapsed time, preserving a second
fractional remainder. At 200% global and 50% local, motion runs at nominal
speed while WAIT and FADE run twice as fast. Use signed distance over period,
not rounded pixels per refresh. For periodic motion apply the selected curve
within each unit step. Reduce phase using the complete pattern or palette
cycle, not just the period of one displacement: Mist must advance one pixel
at 83 ms, not restart at zero. Check intermediate widths and negative wrap.
Keep at least eight fractional color bits through brightness and limiting.

Capture one immutable committed snapshot and timestamp per render. If due
instructions remain, resume them on the next pass before sampling a newer
instant. Never skip logical events, expose partial work or overwrite DMA
data. Skip obsolete continuous samples and count misses rather than queueing
frames (1,536 B each at 512 pixels). Initially evaluate ≤16 instructions,
≤32 encoded bytes and ≤32 output pixels per pass, including catch-up. A
512-pixel frame takes at least 16 such slices. Passes are not ticks. Bound
persistent lag by a qualified fault threshold and follow [execution recovery](EXECUTION_MODEL.md#v3-timeline-d21)
on fatal faults. Stress WAIT 0 chains, overloaded loops, paused controls,
tick rollover and cancellation during a render.

See the [verification matrix](IMAGE_V3_REVIEW.md#verification-matrix)
for the distinction between candidate arithmetic, portable conformance and
device qualification.

## Cost and verification gates

Illustrative complete files, not measured binaries. Both use three sections,
one repeating segment, SCROLL + SHOW + END (11 B), no metadata. Compare to
[reference motion](../SCENARIO_ENGINE_V2_PLAN.md#7-unify-rendering--se-10).

| Case | Header + directory | Mapping | Pattern | Code | Total |
|---|---:|---:|---:|---:|---:|
| Mist: 44 RGB samples, +1 per 83 ms | 42 | 12 | 136 | 11 | 201 B |
| Rainbow: 256 samples, six stops, +256 per 60,000 ms | 42 | 12 | 22 | 11 | 87 B |
| Rainbow: literal RGB alternative | 42 | 12 | 772 | 11 | 837 B |

At 41.5 virtual ms Mist moves half a pixel with linear motion. Rainbow moves
64 pixels at 15 s. Validate direction, wrap, low-level colors and gains against
actual references; size alone does not establish visual equivalence.

Use the [22,528 B subtotal](OWNERSHIP.md#cost-and-acceptance-gates) including
two static 8 KiB images, output pair and illustrative catalogue. Two sets of
six section spans (4 B each) and 64 pattern offsets (2 B each) add 304 B.
Three sets of eight illustrative 48 B descriptors (pending, committed, render)
add 1,152 B: 23,984 B subtotal, leaving 25,168 B to the 48 KiB planning target
for **all** other state, stacks, services and scratch. Unknown sections need
no retained spans. No heap. Measure real layout, Flash delta against 128 KiB,
and whole linked profiles against RET6 512 KiB Flash / 64 KiB SRAM. Apply
[wire and resource gates](RESOURCE_BUDGET.md); no refresh or DMA claim here.
See the [combined estimate](IMAGE_V3_REVIEW.md#combined-resource-check) before
using this subtotal. It excludes existing services and is not free SRAM.

Future acceptance suite (not run by the Phase 0 baseline tests):

1. Independently author golden bytes including the [red example](IMAGE_V3.md#worked-candidate),
   optional sections, odd offsets, all opcodes, named examples and exact
   512/4,096/8,192 B files. Require identical compiler bytes, validator verdicts,
   canonical disassembly/reassembly including opaque extensions, and playback
   via the same portable C engine in the desktop simulator. Compare logical
   commits and limited RGB separately at fixed times and under delayed refresh.
2. Truncate at every boundary; test 8,193 B, swapped fields, CRC omission vs
   zeroing, duplicate/reordered/missing sections, wrap, gaps, unknown critical
   types, mask mismatches, bad UTF-8, dangling references and palette index
   255 with 255 vs 256 entries. Reseal structural mutations. Include unreachable
   bad opcodes, depth 4/5, zero-time loops, backward AT and invalid SYNC.
3. Run the [pixel matrix](../SCENARIO_ENGINE_V2_PLAN.md#2-define-image-v3-and-compiler-support--se-02-se-03),
   255/256 sources, 511/512 canvases and chains, odd mirrors, clipped repeats,
   singleton scaling, overlaps and reversed placement. Check controller rejection
   without changing playback, including cancellation during each validation phase.
4. Exercise speed 1/50/100/200/1000%, remainder drift, pause, transitions,
   tick wrap, overloaded catch-up and DMA faults. Compare v3 deadlines across
   chain lengths. Keep [legacy](COMPATIBILITY.md) multi-entry fixtures and
   [VM](../../App/Src/scenario_vm.c) frame-completion then WAIT timing at 100%;
   never reinterpret Mist's legacy 72 ms wait as an 83 ms virtual period.
