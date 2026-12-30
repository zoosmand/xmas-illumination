# D55 — Scenario Image v3 binary assignments

**[D55 candidate approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8219728605); not frozen.** · [Container rationale](IMAGE_V3.md) · [D54 validation](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance)

This is the numeric reference for the [V3-C1 baseline](IMAGE_V3_SIGNOFF.md). It does not
assign transport fields, persistent identities or NOR addresses. Keep v1/v2
and their shared ISA 1 unchanged. Version dispatch never retries a different
decoder after rejection. Use the linked behavioral rules alongside these
numbers. See the [remaining gates](IMAGE_V3_REVIEW.md#remaining-gates) before freeze.

Keep the approved assignments rather than compacting the numbers. The 15 opcodes
through hex 15 need a 22-byte dense width table instead of 15 bytes. Closing
the gaps saves no image bytes and changes the review vectors. Keep the gaps
invalid rather than defining implicit no-ops.

## Serialization and header

Offsets and limits are decimal unless marked hex. Read packed bytes at any
alignment. All multibyte fields are little-endian. `u8/u16/u32` are unsigned;
`i16` is two's complement. RGB means three u8 bytes in R, G, B order.
IDs and bit numbers start at zero. Lengths are bytes unless named in pixels
or milliseconds. No native structs, padding, alignment gaps or terminators.

| Image offset | Type | Field | Required value |
|---:|---|---|---|
| 0 | 4 bytes | Magic | ASCII XMAS, hex 58 4D 41 53 |
| 4 | u8 | Storage version | 3 |
| 5 | u8 | Instruction version | 2 |
| 6 | u8 | Section count N | 3–8 |
| 7 | u8 | Image flags | 0 |
| 8 | u16 | Total L | Exact file extent, at most 8,192 including header |
| 10 | u16 | Header H | 24 + 6N, including directory |
| 12 | u32 | CRC-32/ISO-HDLC | Over [0,12) then [16,L); omit field, do not zero it |
| 16 | u16 | Canvas pixels | 1–512 |
| 18 | u8 | Directory stride | 6 |
| 19 | u8 | Reserved | 0 |
| 20 | u32 | Required features | Exact union below |
| 24 | 6N bytes | Directory | N entries below |

Check [D45 CRC parameters and validation order](IMAGE_V3.md#d45--integrity-and-acceptance).
The 62-byte minimum follows from mandatory records and one END. It is not a
substitute for validating each section.

## Directory and features

At `24 + 6i` for `0 ≤ i < N`: type u8 at +0, flags u8 at +1, absolute
offset u16 at +2 and length u16 at +4. Strictly increasing types. Contiguous
nonempty ranges in directory order from H to L. Require the exact flags below;
bit 0 means critical. Reject type 0, duplicates and any other flag bits.

| Type | Section | Presence | Flags | Contents |
|---:|---|---|---:|---|
| 1 | CODE | Required | 1 | One ISA 2 program, entry at first byte |
| 2 | SEGMENTS | Required | 1 | 1–8 × 12 B |
| 3 | PATTERNS | Required | 1 | 1–64 consecutive source records |
| 4 | PALETTE | Optional | 1 | One embedded table |
| 5 | PARAMETERS | Optional | 1 | 1–8 × 8 B |
| 6 | META | Optional | 0 | 1–512 B of descriptive records |
| 7–255 | Unknown | Optional | 0 only | Check extent and CRC, skip for playback, preserve verbatim on round trip |

A section may be optional to include but mandatory to understand when present.
An unrecognized **critical** section always rejects. No executable dependency
on skipped bytes. Known META still requires full grammar validation.

| Bit | Hex mask | Set exactly when |
|---:|---:|---|
| 0 | 01 | PALETTE present |
| 1 | 02 | Any opcode hex 10–15, including SYNC or STOP |
| 2 | 04 | PARAMETERS present |
| 3 | 08 | Any segment uses linear spatial scaling (not a temporal curve) |
| 4 | 10 | Any gradient or wheel source |
| 5 | 20 | Any PRESENT |
| 6 | 40 | Any seeded mask source |

Bits 7–31 must be zero. Include unused records and the entire program, not
just the first rendered path. No feature bit for META. Indexed sources require
PALETTE; CYCLE therefore implies bits 0 and 1. RESAMPLE implies 1 and 6.
Reject unknown, missing, surplus or unsupported required bits. The image
mask is not a device capability report or a security control.

## Record layouts

Offsets here are **record-relative**, unlike directory offsets. Consume each
section exactly. Ordinals follow serialized order, never byte addresses.

### SEGMENTS

| Offset | Type | Meaning |
|---:|---|---|
| 0 | u16 | Canvas offset in pixels, 0–511 |
| 2 | u16 | Length in pixels, 1–512 |
| 4 | u16 | Initial pattern ordinal, below actual count |
| 6 | u8 | Mapping mode below |
| 7 | u8 | Gain 0–255 |
| 8 | u16 | Local speed 1–1,000 percent |
| 10 | u16 | Reserved zero |

Mode bits 0–1: 0 exact, 1 repeat, 2 nearest scale, 3 linear scale.
Bits 2–3: 0 none, 1 inward, 2 outward, 3 invalid. Bit 4 reverses the
source; bits 5–7 zero. Use [D47 transform order and range checks](IMAGE_V3_PAYLOAD.md#geometry-and-transform-order)
for initial mappings and every BIND. Physical length, placement and wiring
orientation are external.

### PATTERNS and PALETTE

Each source starts with pixels P:u16 at +0 (1–256), kind:u8 at +2 and
reserved zero:u8 at +3. Data starts at +4. Reject all other kinds.

| Kind | Source | Data in order | Total bytes |
|---:|---|---|---:|
| 0 | Direct | P RGB triples | 4 + 3P |
| 1 | Indexed | P u8 palette indices | 4 + P |
| 2 | Gradient | First RGB, last RGB | 10 |
| 3 | Wheel | Six cyclic RGB stops in order | 22 |
| 4 | [Seeded mask](PROCEDURAL.md) | Seed:u32 at +4, threshold:u16 at +8 (0–256), background RGB at +10, foreground RGB at +13 | 16 |

PALETTE contains K:u16 (1–256) at +0 then K RGB triples at +2. Size
2 + 3K. Every index must be less than K. Count 256 is hex 00 01; its
last valid index is FF. No implicit default palette.

### PARAMETERS and META

PARAMETERS: segment:u8 at +0, property:u8 at +1, minimum:u16 at +2,
default:u16 at +4, maximum:u16 at +6. Property 0 gain (0–255), 1 local
speed (1–1,000 percent), others invalid. Strictly increasing unique pairs
(segment, property). Require [D53 range, default and writer checks](PARAMETERS.md#what-the-image-exposes).

META: key:u8 at +0, byteLength:u8 at +1, that many UTF-8 bytes at +2.
Keys in strictly increasing order: 1 title, 2 author, 3 description,
4 revision, 5 date, 6 tags. Title 1–31 bytes; other values 1–255 bytes.
Reject unknown keys, invalid UTF-8, C0/C1 controls and DEL. No normalization
or NUL termination. A title never sets an installation ID or overrides an
independent [display name](STORAGE.md#identity-and-names-d01d06).

## ISA 2 opcodes

Opcode u8 at +0, then operands in the order shown. No instruction length
byte. Width includes opcode. Check operands against CODE end, never file end.
One final END at depth zero is mandatory, including after an infinite loop.

| Hex | Operation | Packed operands | Width |
|---|---|---|---:|
| 00 | END | none | 1 |
| 01 | BIND | segment:u8, pattern:u16 | 4 |
| 02 | GAIN | segment:u8, gain:u8 | 3 |
| 04 | SHOW | none | 1 |
| 05 | WAIT | milliseconds:u32 | 5 |
| 06 | AT | milliseconds:u32 | 5 |
| 07 | LOOP | count:u16 | 3 |
| 08 | END_LOOP | none | 1 |
| 09 | [PRESENT](PRESENTATION.md) | none | 1 |
| 10 | SCROLL | segment:u8, distance:i16, periodMs:u32, curve:u8 | 9 |
| 11 | CYCLE | segment:u8, entries:i16, periodMs:u32 | 8 |
| 12 | FADE | segment:u8, targetGain:u8, durationMs:u32, curve:u8 | 8 |
| 13 | SYNC | segmentMask:u8 | 2 |
| 14 | STOP | segmentMask:u8 | 2 |
| 15 | [RESAMPLE](PROCEDURAL.md) | segment:u8, periodMs:u32 | 6 |

- Hex 03, 0A–0F and 16–FF are unassigned and invalid. Reject unknown
  instructions even if a future tool could guess the width. Never reuse
  an assigned meaning under the same version.
- Require actual segment and pattern ordinals. Segment masks must be nonzero
  and select only existing segments; bit i selects segment i. Gains 0–255.
- Signed distances and entry counts are −256 through −1 or +1 through +256.
  Periods and FADE durations are positive u32 milliseconds. WAIT and AT
  accept zero subject to timeline rules. LOOP 0 means forever; finite counts
  1–65,535. Require [D46 structure and progress](IMAGE_V3_ISA.md#control-flow-and-progress).
- Curves 0 step, 1 linear, 2 ease-in, 3 ease-out, 4 ease-in-out; others
  invalid. Apply [D51 arithmetic](ARITHMETIC.md), [D48 execution](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution)
  and [D54 acceptance](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance).
  Field validity alone does not make a playable program.

## Six-section review vector

A two-pixel indexed red/blue tile repeats across a 512-pixel canvas. Scroll
−1 pixel per 83 ms, linear temporal curve. Expose local speed 25/100/400%.
Title AB. H=60, L=109. Mask 07 includes palette, effects and controls,
**not** linear spatial scaling. Offsets 71, 83, 89, 97 and 105 are odd.

```text
58 4D 41 53 03 02 06 00 6D 00 3C 00 B4 2E FB 17
00 02 06 00 07 00 00 00
01 01 3C 00 0B 00  02 01 47 00 0C 00
03 01 53 00 06 00  04 01 59 00 08 00
05 01 61 00 08 00  06 00 69 00 04 00
10 00 FF FF 53 00 00 00 01 04 00
00 00 00 02 00 00 01 FF 64 00 00 00
02 00 01 00 00 01
02 00 FF 00 00 00 00 FF
00 01 19 00 64 00 90 01
01 02 41 42
```

CRC 17FB2EB4 covers 105 bytes. Compare the [single-pixel example](IMAGE_V3.md#worked-candidate).
For each independent mutation below start from the original 109 bytes and
replace the stored CRC with the new numeric value in little-endian order.
Offsets are decimal; replacement bytes and CRCs are hexadecimal.

| Offset | Replace with | New CRC | Expected rejection after resealing |
|---:|---|---|---|
| 20 | 0F | 80FA4E76 | Extra linear spatial scaling feature |
| 62–63 | 00 00 | E771326C | Zero SCROLL displacement |
| 88 | 02 | 6CE5AC57 | Palette index equals count |
| 98 | 00 | D675F174 | Speed bounds and default invalid for gain |

Without resealing, expect an integrity error instead. These are documentation
vectors, not compiler or firmware results.
