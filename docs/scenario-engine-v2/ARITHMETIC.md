# D51 — deterministic rendering arithmetic

**[D51 architecture approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218189569); not implemented.** · [Mapping and time](IMAGE_V3_PAYLOAD.md) · [Rendering](RENDERING.md)

## What must match?

For identical v3 bytes, seeds, initial settings and accepted input history,
compare the same logical instant **after** processing all actions due then.
A simulator stepping directly to that instant and a controller that skipped
obsolete refreshes must agree on phase, palette indices and fractional scene
colors. Stepping must still process logical events, not seek past them.

Do not require identical transmitted bytes from virtual time alone. Real-time
[D50 fades](TRANSITIONS.md), brightness, limiter recovery, calibration and any
dither history also matter. Replay those inputs and actual frame completions
when comparing final RGB codes. Do not change legacy arithmetic or timing.

| Approach | Trade-off on RET6 |
|---|---|
| Round displacement at each refresh | Small state, but drift depends on how many frames were rendered. Rounding Mist's 10/83 pixel step to 31/256 every 10 ms yields 2,573/256 rather than 10 pixels after 830 ms. |
| Floating-point seconds and colors | Convenient authoring; Cortex-M3 has no hardware FPU. Rounding, long-run precision and software helper costs need additional controls. |
| **Integer phase with retained remainder; fixed-point sampling** | Exact rational motion between changes. Costs wider intermediates and division; compute phase and easing once per effect per sample, not per output pixel. |

## Motion and palette phase

Use the [D48 virtual clock](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution).
Keep virtual whole milliseconds and hundredths separate. For a periodic
effect with signed displacement d over T virtual ms, local speed L percent
and cycle size C (source pixels or palette entries):

```text
B = 10,000 × T                              units per whole step
M = C × B                                   units per complete cycle
Δ = elapsed virtual hundredths since anchor  includes global speed already
q = (anchor + Δ × L × abs(d)) mod M          unsigned distance along motion
whole = q div B; fraction = q mod B
```

Start q at zero relative to the retained offset. On a speed change settle
elapsed motion at the old rate and keep q, including the fraction. A normal
refresh only samples; do not feed a rounded position back into the anchor.
Freeze all motion while paused. On STOP or replacement retain the sampled
position at the commit in fixed-point, not a rounded pixel. BIND resets it.

Apply sign **after** taking whole steps and easing the positive fraction.
For CYCLE use only signed whole steps: shift −0.5 still selects the original
entry, −1 selects its predecessor. Normalize negative indices into [0,C).
For SCROLL subtract the signed offset from the mapped coordinate, wrap by
C, and resolve adjacent colors per [D47](IMAGE_V3_PAYLOAD.md#geometry-and-transform-order).
Address reversal is not a second sign change. Never apply local speed to FADE.

Use checked u64 products. At T = 4,294,967,295 and C = 256, M is at most
10,995,116,275,200,000. Never multiply a lifetime timestamp by velocity.
Reduce Δ modulo M before multiplication, then use bounded modular doubling
and addition if a direct product would overflow (L × |d| ≤ 256,000, at most
18 multiplier bits). For long intervals reduce the whole-ms difference before
converting to hundredths; borrow one ms for a negative fractional difference.
No iteration per missed step. Test the fast and wide paths against an
independent arbitrary-precision oracle. Overflow is a fault, not wraparound.

## Curves and color

Let U = 65,536. Store a normalized fraction in u32 so both 0 and U are exact.
For incomplete steps use `x = floor(fraction × U / B)`; endpoints advance the
whole step. For a finite fade clamp elapsed time first and use U at completion.
Use u64 products, including U × U. For nonnegative ratios let `R(a,b)` mean
nearest integer with ties up, calculated from quotient and remainder.

| Curve | Weight w in [0,U] | At 25% | At 50% | At 75% |
|---|---|---:|---:|---:|
| Step | 0 until x = U, then U | 0 | 0 | 0 |
| Linear | x | 16,384 | 32,768 | 49,152 |
| Ease-in | R(x²,U) | 4,096 | 16,384 | 36,864 |
| Ease-out | U − R((U−x)²,U) | 28,672 | 49,152 | 61,440 |
| Ease-in-out | R(2x²,U) below halfway, otherwise U − R(2(U−x)²,U) | 8,192 | 32,768 | 57,344 |

Prefer these quadratic curves to a lookup table or general polynomial evaluator.
Use one curve over a finite FADE and one per unit step for SCROLL. CYCLE is
always discrete. A step crossing a wrap must not read index C.

- Keep spatial nearest ties up on the exact ratio. For linear spatial sampling
  retain 16 fractional position bits, flooring the scaled nonnegative coordinate
  before reversal. Use the same rule for gradient and cyclic wheel positions.
- Promote RGB888 channels and integer gains to unsigned Q8.8 (`value × 256`,
  maximum 65,280). For endpoints a and b use `R(a × (U−w) + b × w,U)`.
  This avoids negative rounding differences for descending ramps. Resolve
  palette entries **before** blending. Evaluate generated source samples first,
  then interpolate neighboring samples. Do not round to RGB888 between stages.
- Apply gain g in Q8.8 with `R(channel × g,65280)` in segment, show, then
  transition order. A zero gain gives zero; unity is 255, not 256. Apply
  the device ceiling and [mandatory limiter](POWER_MANAGEMENT.md#required-output-path)
  before output conversion. These artistic rounding rules never replace
  conservative current calculations. With dithering off, candidate output is
  `R(channel,256)` subject to final safety verification. Keep dithering off
  pending qualification. No gamma correction implicit in interpolation.

## Reproducible seeded effects

Use one explicit u32 seed per seeded procedural source, including zero
as a valid value. Define each visual sample by **seed, logical step and source
pixel**, not frame count, physical LED, segment traversal order or wall time.
Repeated tiles then match and sharing an immutable source cannot consume
another segment's sequence. Distinct seeds can provide independent patterns.
A shared advancing generator saves seed bytes but skipping frames or inserting
a segment changes subsequent draws. A separate advancing stream per source
still requires skip-ahead or unbounded replay after delayed service.

Use a bounded, stateless integer sample function. Record any explicitly
selected runtime seed for replay; do not generate one implicitly at activation.
[D52](PROCEDURAL.md) adds a seeded mask and RESAMPLE. Qualify its sample
function and independent vectors before freezing the encoding. Reject unassigned
source kinds. No seed overhead for Mist, Rainbow or literal data.

## Review vectors and cost gates

| Case | Expected logical value |
|---|---|
| Mist +1/83 ms, 44 pixels, linear | 41.5 ms → 0.5; 83 ms → 1; 830 ms → 10; 3,652 ms → 0. Same after 83 samples or one jump to 830 ms. |
| Rainbow +256/60,000 ms, 256 pixels | 15 s → 64; 59,765.625 ms is the mathematical start of step 255; 60 s → 0. Use representable samples either side of the fractional boundary. |
| Mist, global 100% then 200% | 41 real ms at 100%, then 21 ms at 200% → 83 virtual ms → one pixel. Inserting a pause changes no phase. |
| Three-entry palette, signed −1/100 ms | At 50, 100, 300 ms index 0 resolves to 0, 2, 0. |
| Halfway between channel 0 and 1, then gain 128 | Q8.8 channel 128 → 64 after gain. Early RGB rounding would instead turn the midpoint into 1. |
| Descending linear 255 → 0 halfway | 32,640 in Q8.8, or 127.5 before final conversion. |

Test endpoints and adjacent fractions, negative wrap, singleton patterns,
maximum periods, speed changes, tick wrap and late service. Require identical
portable C simulator and target logical traces; test seed replay after adding
an unrelated segment. Verify physical output separately under matched history.

One u64 phase residue costs 8 B per periodic slot, 64 B across eight slots
before anchors and alignment. Account inside the [descriptor estimate](IMAGE_V3_PAYLOAD.md#cost-and-verification-gates)
where included, not twice. A full 512-pixel Q8.8 RGB copy would add 3,072 B;
prefer bounded recomputation from the immutable snapshot for estimation and
final output. Measure wide division, modular arithmetic, two-pass rendering,
Flash helpers and stack costs before accepting refresh targets.
