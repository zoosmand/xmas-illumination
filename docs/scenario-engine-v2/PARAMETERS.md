# D53 — author-declared live parameters

**[D53 policy approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8218709942); not implemented.** · [R30](REQUIREMENTS.md) · [Image records](IMAGE_V3_PAYLOAD.md#candidate-section-records)

An author can make one segment adjustable without changing the others. For
example, an operator could slow drifting snow while leaving a sparkle segment
at its original rate. The executable, CRC and catalogue generation never
change when moving a slider. These are playback-manager rules, not new HTTP
routes, XMUP fields or permission grants.

## What the image exposes

| Model | Advantage | Cost or limitation |
|---|---|---|
| Global controls only | No parameter bytes | Cannot adjust one segment independently; misses R30. |
| **Opt-in property table** | Fixed types, units and checks shared by both clients | 6 B directory entry plus 8 B per control. Limited to defined properties. |
| Arbitrary variables or patches | More author freedom | Requires new operand types, dependency and timing analysis. Patching the active image breaks D32. |

Use one optional PARAMETERS section, with the [D55 layout](IMAGE_V3_BINARY.md#parameters-and-meta)
and required feature bit 2. Absence means no author-declared controls. Regular
playback controls, global brightness and speed remain separate. Use the pair
`(segment, property)` as the key **within this image**. Clients derive names
and units from the property, not executable scripts or arbitrary markup.

| Property (candidate ID) | Inclusive integer range | Effect |
|---|---|---|
| Segment gain (0) | 0–255 | Scale that segment before show brightness, transition gain and mandatory limiting. Zero is dark, not pause. |
| Local speed (1) | 1–1,000% | Scale SCROLL, CYCLE and RESAMPLE only. Does not rescale WAIT, AT, SYNC, FADE, presentation deadlines or transitions. |

Validate at compilation and again on device, before activation:

- Require 1–8 whole records if present, strictly increasing by segment then
  property. Reject duplicates, absent segments and unknown properties.
- Check `propertyMin ≤ min ≤ default ≤ max ≤ propertyMax`, with `min < max`
  and default equal to the corresponding SEGMENTS value. No silent clamp,
  wrap, narrowing or sentinel. A fixed value needs no control record.
- Reject exposed gain if **any** GAIN or FADE targets this segment, even
  inside a loop. Require at least one periodic instruction targeting a
  segment with exposed speed. Keep the requested speed while its slot is
  stopped or finite; use it on the next periodic start. BIND never changes
  the override. Reuse the linear CODE pass with per-segment bit masks.
- Do not expose source mutation, seed, palette, timing operands, placement or
  electrical limits through this table. Defer live color and density until
  ownership across shared sources and visual discontinuities are specified.

### Example

One segment, default gain 128 and local speed 100%, with no scripted gain
writer. Two records in packed little-endian order, excluding the directory:

```text
00 00  00 00  80 00  FF 00    segment 0 gain:    0 / 128 / 255
00 01  19 00  64 00  90 01    segment 0 speed:  25 / 100 / 400 %
```

This adds 22 B including the section entry. At global 200% and local 50%,
SCROLL moves at nominal speed while WAIT 100 still targets 50 real ms. At
400% local speed a 125 ms RESAMPLE changes every 31.25 virtual ms. Setting
speed to 401% fails even though the engine supports rates above 400%.

## How edits take effect

Use one manager on both transports under [D36–D42](ACCESS.md). A viewer can
inspect keys, units, ranges, defaults, requested values, saved overrides and
revision. Distinguish requested gain from limited output. Operators can make
live adjustments. Administrators alone may explicitly persist them. Check
permissions and target again at application, not just receipt.

1. Bind an edit to the current playback instance and observed parameter
   revision. For catalogue shows also require the exact current ID and
   generation. A preview uses its volatile instance, not a catalogue number.
   A new activation, even of identical bytes, invalidates the old instance.
   Reject expired sessions, stale targets and revision mismatches. Do not
   reuse tokens across restart or wrap into a valid old reference. Define
   representation during protocol review, not in the portable file.
2. Accept one bounded set of 1–8 distinct declared keys. Validate every
   value and precondition before changing anything. Apply all or none in
   the application task. Serialize edits from HTTP and XMUP: if both send
   changes against revision 7, the first accepted set advances to 8. The
   other must refresh; never silently overwrite. A revision is a concurrency
   check, not authentication or replay protection.
3. Follow [D48 ordering](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution):
   apply after program actions due at the same virtual instant. Settle
   affected periodic motion at the old rate, including fractional residue,
   before changing it. Preserve phase and the next logical deadline. Keep
   overrides separate from script descriptors so a later SHOW cannot undo
   them. Do not restart the VM or require another scripted SHOW.
4. Require the [D56 clean boundary](IMAGE_V3_REVIEW.md#same-time-actions-split-across-service-passes).
   Return busy without mutation for unfinished due work (including WAIT 0),
   a pending PRESENT or switch takeover. Never queue old slider positions. Existing
   render snapshots and DMA data stay immutable. The next eligible sample
   uses the new set. While paused at a clean boundary, gain remains adjustable and a new speed
   applies on resume. Never delay stop, device brightness or safety limiting.
   Report the accepted revision and application instant, not physical delivery.

## Lifetime and resource cost

On activation start with image defaults and overlay only validated settings
for that exact handle. Live changes last for this playback instance, including
pause. Restart or reselect reloads the defaults and saved overrides. Revert
restores that baseline in RAM; resetting to image defaults does not erase the
saved values. Both operations follow the same revision and phase rules.

An explicit save snapshots the checked set and revision under [settings and
ownership rules](STORAGE.md#startup-and-settings-d14-d16). Recheck the target
before publication. Never mark later unsaved edits as saved. Never save a
preview or silently carry values through promotion, replacement or ID reuse.
A superseded instance retains its last values but rejects new edits under
[D32](OWNERSHIP.md#keep-playback-independent-of-storage). Invalid saved data
must not partially apply or bypass [D31](COMPATIBILITY.md#d31-safe-installation-defaults).

Maximum file overhead: 70 B. Eight u16 values cost 16 B per set. Active,
saved-baseline and candidate sets total 48 B of raw values; add masks,
instance/revision tracking and alignment. Read bounds directly from the
immutable active image. Do not allocate a per-show RAM matrix (256 × 16 B
would cost 4,096 B for one set alone). Measure actual linked state later.

## Acceptance cases for later implementation

- Round-trip the example and test empty, partial, ninth, duplicate, reordered,
  unknown, conflicting and out-of-range records with valid CRCs. Test 255 vs
  256 gain, 0/1/1,000/1,001 speed and malformed defaults.
- Apply gain 64 and speed 401 together against the example; both original
  values and revision must survive. Race both transports, restart the same
  handle and replay an edit from the previous instance.
- Compare paused edits, half-step speed changes, looped BIND, pending PRESENT,
  switch cancellation and limiter intervention. Replay the accepted event log
  at equal virtual times in the shared simulator.
- Test reboot with and without explicit save, save racing a newer edit,
  preview promotion, replacement and stale saved generations. No slider
  movement alone may cause a NOR write.
