# D52 — seeded procedural sources

**[D52 primitives approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218361226); not implemented.** · [D51 arithmetic](ARITHMETIC.md#reproducible-seeded-effects) · [D47–D48 payload](IMAGE_V3_PAYLOAD.md)

## Smallest useful addition

Use one **seeded mask** source type. Each source pixel selects one of two
RGB colors. Keep movement and regeneration separate: SCROLL moves the same
points; a new RESAMPLE effect picks a new arrangement at each logical step.
Neither requires per-particle state, a show-specific opcode or another VM.

| Approach | Cost and limitations |
|---|---|
| Compiler emits literal patterns | No new device arithmetic. One 256-pixel RGB pattern costs 772 B. Eleven exceed 8 KiB before code. Good for exact authored positions. |
| **Seeded mask** | 16 B per source at any supported length. Constant work per lookup, no stored frames. Density is statistical, not an exact number of points. |
| Particle simulation | Can model lifetimes and independent trajectories. Even 32 particles × 12 illustrative bytes × 8 segments costs 3,072 B before snapshots. Requires bounded catch-up and collision rules. Defer. |

A slowly scrolling cool-white mask suggests falling snow. Regenerating a
stationary mask gives sparkle. Neither models acceleration, trails or an
exact flake count. Repeating a tile repeats its points; for different tiles
use distinct sources and seeds. No independent segment time stream is hidden
inside a source.

## Candidate encoding

See [D55 source records](IMAGE_V3_BINARY.md#patterns-and-palette),
[feature mask](IMAGE_V3_BINARY.md#directory-and-features) and
[RESAMPLE operands](IMAGE_V3_BINARY.md#isa-2-opcodes). Seeded masks need no
new section, implicit seed, palette or per-image refresh setting. Unknown kinds
or instructions reject; never silently bake one frame as a substitute.

## Execution

- BIND selects step zero; merely reading a source never advances it. The
  segment owns its step, not the shared pattern. RESAMPLE starts at the
  retained step on commit and advances by one per positive period. First
  change is at exactly one period. Use global and local speed, pause and
  phase preservation under D51, with no interpolation **between** steps.
- Like SCROLL, RESAMPLE occupies the segment's only D48 slot. Starting it
  replaces rather than combines with previous motion. STOP freezes the
  current step. A subsequent SCROLL moves that frozen arrangement. Reject
  SYNC on RESAMPLE, CYCLE on a mask, zero period, absent segment or any
  RESAMPLE binding not provably a mask across loop back-edges. Check all
  reachable source kinds, not only the initial mapping.
- Count elapsed local time in 1/10,000 ms units as in D51. For denominator
  `B = 10,000 × periodMs`, retain `step:u32` and remainder `< B`. Advance
  by quotient and keep the modulus, not one iteration per missed period.
  Step wraps modulo 2³² by design, not the virtual clock. Do **not** form
  `2³² × B` in u64. For large intervals divide elapsed virtual hundredths
  by B before multiplying by local speed L: for `Δ = qB + r`, add `q × L`
  whole steps plus the quotient of `(r × L + oldRemainder) / B`. Only the
  low 32 bits of whole-step increments matter. If Δ would overflow, split
  whole virtual ms by B first and carry the factor 100 into quotient and
  remainder separately. Use checked widened arithmetic outside explicit wrap.
- During rendering, evaluate the source **before** spatial interpolation.
  Use the original zero-based source index i, never chain address, tile
  number, record position or segment ID. Reuse normal gain, limiting and
  output rules. Skipped refreshes may omit a sparkle; RESAMPLE is not PRESENT.

## Candidate visual sample rule

[V3-C1](IMAGE_V3_SIGNOFF.md#visual-sampling) uses this stateless integer mixer
for visual variation only. Constants below are
hexadecimal; `s` is seed, `n` is logical step, `i` is source pixel. Reduce
all mixer additions and products modulo 2³². Shifts are unsigned. This rule
does not consume hidden generator state or depend on a platform random library.

```text
x = 243F6A88 + s + n × 9E3779B9 + i × 85EBCA6B
a = (x XOR (x >> 16)) × 7FEB352D
b = (a XOR (a >> 15)) × 846CA68B
v = b XOR (b >> 16)
```

Select foreground if the high byte of v is **strictly below** threshold,
otherwise background. Threshold 0 never selects foreground; 256 always does.
At 16 the nominal fraction is 1/16, not a promise of 16 points on a 256-pixel
source. Equal inputs must match; distinct seeds need not yield distinct
visible masks. See the [D57 sampling review](IMAGE_V3_SIGNOFF.md#visual-sampling).
Use source bytes only for visuals, never management secrets.

| Seed | Step | Pixel | v (hex) | High byte (decimal) |
|---:|---:|---:|---|---:|
| 0 | 0 | 0 | 212CA684 | 33 |
| 0 | 0 | 1 | E6322923 | 230 |
| 0 | 1 | 0 | AA3D4B62 | 170 |
| 123 | 4 | 255 | 36C47171 | 54 |
| 4294967295 | 4294967295 | 255 | CA6F85D4 | 202 |

## Worked cases and later gates

For one repeating segment, three sections, no metadata: 42 B container +
12 B mapping + 16 B mask, plus CODE. These are size estimates, not emitted
binaries. Examples use semantic names and zero-based segment 0.

| Example | CODE | Total |
|---|---|---:|
| Static stars | SHOW, END | 72 B |
| Drifting snow | SCROLL 0 +1 150 STEP, SHOW, END | 81 B |
| Sparkle | RESAMPLE 0 125, SHOW, END | 78 B |

Keep [legacy Snowfall](../../scenarios/snowfall.asm) distinct. Its three
fixed points at 0, 5 and 11 shift with black fill, then restart after 16
shifts. A wrapping seeded mask is **not** an equivalent conversion. Keep the
legacy reader and original post-frame 150 ms waits; compare any future v3
reinterpretation separately. Mist and Rainbow need no new feature bit.

For host fixtures, test threshold 33 vs 34 on the first vector, 0/256/257,
short records, bad flags, missing feature bits, invalid BIND and periods,
step wrap, paused speed changes and independent segments sharing one mask.
At nominal speed compare 124.99, 125 and 1,000 virtual ms for period 125:
steps 0, 1 and 8. Require identical masks after a delayed refresh or reordered
segment traversal. Compare final RGB only with matched output history.

A u32 step and u64 remainder need 12 raw bytes per active slot before
alignment. Reuse periodic state where possible; account for frozen steps
surviving replacement. Measure descriptor and snapshot sizes before claiming
fit. At 512 outputs with two source lookups per pixel and two rendering passes,
allow for 2,048 mixer evaluations per frame without caching. Measure under
network and DMA load before choosing a cache or accepting a refresh target.
