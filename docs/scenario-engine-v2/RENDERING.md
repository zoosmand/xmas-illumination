# Physical rendering

[Decisions](DECISIONS.md) · [Power management](POWER_MANAGEMENT.md)

## Mapping (D12, D18)

On RET6 validate 1 ≤ physical pixels ≤ 512 and 1 ≤ canvas pixels ≤ physical
pixels before activation. Each source pattern has 1–256 pixels independently
of its destination span. Use 16-bit pixel counts and indices with checked
wider arithmetic for range ends and scaling. Shorter canvases default to
offset zero.
Validate offsets and range ends without overflow. Never silently scale an
incompatible scenario. Support explicit placement, reverse, repeat (clip final
tile), inward/outward mirror and optional nearest or linear spatial scaling.
Keep device orientation separate from show placement and scenario transforms.

Expand at runtime rather than storing copies in the image. For example, on
a 512-pixel canvas repeat a 32-pixel pattern 16 times. On a 511-pixel canvas
the last tile contributes 31 pixels. A 32-pixel canvas without expansion on
a 512-pixel chain leaves 480 pixels black.

Target eight independent segments with bounded state, a shared clock and no
per-segment full framebuffers. Allow local pattern, direction, interpolation,
repeat, mirror, brightness and speed. Reject overlapping segment ranges; no
layer compositing. Define transform order and odd mirror centers in fixtures.

Send the complete configured chain with unused pixels black. On initialization,
reset or length changes, clear the chain before continuing, including the old
tail when shrinking. Retry failed clears cooperatively. Require completion
through reset-low, not merely idle after rejection or DMA failure.

## Embedded palette (D26)

Keep direct RGB, interpolation and gradients. A scenario may embed one palette
and reference colors by index. Cycle palette colors using animation time.
Validate the table extent and every index before activation. Test first and
last entries, out-of-range references, truncation and wraparound. A 256-entry
RGB888 table with 8-bit indices follows [D47](IMAGE_V3_PAYLOAD.md#colors-and-palette);
use the [D55 candidate encoding](IMAGE_V3_BINARY.md#patterns-and-palette).

## Sampling (D10–D11, D23)

Keep refresh independent of animation speed. Target 100 FPS where feasible
and qualify 50 FPS separately at 512 pixels. Neither is guaranteed. See the
[wire budget](RESOURCE_BUDGET.md).

Before freezing instructions, decide how to select nominal refresh. Evaluate
a fixed cadence per chain configuration with overload handled by missed
deadlines, rather than retuning from live load. Test simulator parity and
discrete flash visibility under overload.
Sample current phase, skip obsolete continuous samples and count missed
deadlines. Do not accumulate a backlog. Use [D49 PRESENT](PRESENTATION.md) for a required
transmission. Qualify overload limits before freezing the instruction set.

Support step, linear, ease-in, ease-out and ease-in-out interpolation.
Follow [D51 arithmetic and reference vectors](ARITHMETIC.md). Use
fixed-point movement and at least eight fractional color bits before conversion
to 8-bit RGB. Apply brightness and safety limits before quantization, check
the actual output codes and keep optional temporal dithering off pending
visual qualification. Compare Mist (44 entries, 83 ms/pixel) and Rainbow
(256 pixels per minute) at fixed virtual times with shared primitives, not
show-specific firmware.
