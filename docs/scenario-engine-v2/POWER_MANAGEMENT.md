# Estimated-current safety (D22)

[Decisions](DECISIONS.md) · [Rendering](RENDERING.md)

The maintainer specifies a **5 V, 5 A supply** (25 W nameplate) and WS2812
LEDs. Exact revision, actual current and safe installation limits are unknown.
At an illustrative 20 mA per full-scale channel, full white would demand
15.36 A at 256 pixels or 30.72 A at 512, before idle load. At 512 pixels,
subtract 512 × calibrated per-pixel idle current from the chain budget before
allocating any color current. The architectural limit is not a safe installation
rating or authorization to connect a chain.

The **unverified proposal** splits the 5,000 mA supply rating into 4,000 mA
for the entire LED chain and 1,000 mA outside that budget for other loads and
margin. Idle draw for the entire chain counts against this budget even at black;
measure it before allocating the remainder to color channels. Neither this split
nor 20% initial brightness is an operating default. Establish a safe budget from
supply derating, auxiliary loads, wiring, connectors, injection, fusing and
margin. Software cannot replace electrical protection.

## Required output path

1. Multiply segment × show × transition gain (zero during black hold), then
   cap at the device brightness ceiling. Retain requested values separately.
   Transitions must neither bypass the limiter nor reset its recovery history.
2. Account for the expanded physical frame, not one source tile or palette.
   Reserve calibrated idle current for every physical pixel, even black ones.
   Sum per-channel calibrated full-scale currents weighted by fractional RGB
   levels. Use checked integer arithmetic and conservative rounding.
3. Scale all channels uniformly to fit the remaining budget. Reduce immediately
   before transmission; recover gradually in real time (evaluate 500 ms).
4. Quantize and verify final output including rounding, dither and fade history.
   Never send an over-budget frame. Enforce this for legacy, preview, transitions,
   diagnostics, tests, startup and all other output owners.

Protect persistent chain, ceiling, budget, calibration and recovery settings.
Missing or invalid safety configuration, arithmetic failure or invalid frames
must inhibit unsafe output and request black. If even idle demand exceeds the
budget, report an installation fault: black cannot eliminate idle current.
Retain management access. Report estimated requested/output current, requested
and effective brightness, gain and limited frames over management interfaces;
show limiting on mobile and OLED. Never label estimates as measurements.

## Qualification still required

Simulate invalid budgets, abrupt peaks and recovery. Compare a 32-pixel white
tile repeated 16 times with 512 directly specified white pixels: both must
produce the same current estimate and limiting with identical settings.

Separately authorize a controlled measurement plan for idle and channel current, model accuracy,
voltage drop, thermal behavior, transient response and dithering. Do not
attempt unrestricted full-chain white on this supply.
