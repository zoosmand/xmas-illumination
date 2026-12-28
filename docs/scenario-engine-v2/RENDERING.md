# Physical rendering

[Decisions](DECISIONS.md) · [Power management](POWER_MANAGEMENT.md)

## Mapping (D12, D18)

Validate 1 ≤ scenario pixels ≤ physical pixels ≤ 256 before activation.
Pattern length is independent. Shorter canvases default to offset zero.
Validate offsets and range ends without overflow. Never silently scale an
incompatible scenario. Support explicit placement, reverse, repeat (clip final
tile), inward/outward mirror and optional nearest or linear spatial scaling.
Keep device orientation separate from show placement and scenario transforms.

Target eight independent segments with bounded state, a shared clock and no
per-segment full framebuffers. Allow local pattern, direction, interpolation,
repeat, mirror, brightness and speed. Reject unintended overlap; explicit
blending remains open. Define transform order and odd mirror centers in fixtures.

Send the complete configured chain with unused pixels black. On initialization,
reset or length changes, clear the chain before continuing, including the old
tail when shrinking. Retry failed clears cooperatively. Require completion
through reset-low, not merely idle after rejection or DMA failure.

## Sampling (D10–D11)

Target 100 FPS independently of speed; qualify 50 FPS fallback separately.
Sample current phase, skip obsolete continuous samples and count missed
deadlines. Do not accumulate a backlog. Specify minimum presentation and
overload rules for discrete flashes before freezing the instruction set.

Support step, linear, ease-in, ease-out and ease-in-out interpolation. Use
fixed-point movement and at least eight fractional color bits before conversion
to 8-bit RGB. Apply brightness and safety limits before quantization, check
the actual output codes and keep optional temporal dithering off pending
visual qualification. Compare Mist (44 entries, 83 ms/pixel) and Rainbow
(256 pixels per minute) at fixed virtual times with shared primitives, not
show-specific firmware.
