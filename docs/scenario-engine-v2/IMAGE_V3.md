# Scenario Image v3 — portable container

**D43–D45 architectural directions approved; not implemented.**
[D55 assignments](IMAGE_V3_BINARY.md) are the approved candidate.
[Freeze review](IMAGE_V3_REVIEW.md#remaining-gates) is separate.

Approval: [Issue #206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8215748748) · [Decision register](DECISIONS.md) · [Payload](IMAGE_V3_PAYLOAD.md)

## D43 — one scenario, exact extent

Use one program per image, one entry point at byte zero of CODE. The
section directory replaces the legacy entry list. Segments are concurrent
parts of that program, not independently selectable shows. Multiple entries
would cost only four bytes each in the old layout, but require a second
selection, naming and defaults model. Keep that model only for legacy media.

```text
portable file / upload payload (L bytes, including all overhead)
[24 fixed][6 × N directory][CODE][SEGMENTS][PATTERNS][optional sections]
                            ^ H                                        ^ L
installation (separate): handle → journal binding → bank containing L bytes
                         rename / saved overrides → settings
```

A fixed 8,192-byte file simplifies size dispatch and bank copying, but even
the 63-byte example would transfer and check 8,129 filler bytes. Use an
exact-length file with no padding, compression or internal completion marker.
This saves transfer work, **not** reserved SRAM or bank capacity. The outer
format owns erase alignment, unused bytes, its own integrity and publication.
It must bind the exact length and complete file including its stored CRC.

Retain `XMAS` and allocate storage version 3 and instruction version 2.
A new magic would distinguish families but still need version checks.
Read the bounded prefix first, then require the source to permit that format,
its exact extent and the supported version pair. Never retry another reader.

| Format | External extent | Interpretation |
|---|---|---|
| [v1](../eeprom-image-format.md) / ISA 1 | 512 B file | Original marker, packed prefix, directory and v1 tail rules |
| [v2](../show-image-v2.md) / ISA 1 | 4,096 B file | 20 pixels, checked FF tail, no inner commit |
| v3 / ISA 2 | Exactly L, at most 8,192 B | No tail, even at L = 512 or 4,096 |

Today [parse_image](../../tools/scenario_disassembler.py) chooses by capacity
first. Future general inspection needs version-first dispatch. Keep legacy-only
paths restricted, [compiler](../../tools/scenario_compiler.py) defaults and
legacy outputs unchanged. Neither storage v2 nor Engine 2.0 means ISA 2.

Install identical bytes twice without patching them. No ID, generation, bank,
address, device identity, operation token, credential, saved override, physical
length or safety configuration in this contract. A suggested title is not the
mutable display name. Follow [storage](STORAGE.md) and [ownership](OWNERSHIP.md);
a CRC is neither an identity nor authorization. Both management paths still
require [D40–D42](ACCESS.md#revision-of-d37), independently of file validity.

## D44 — section layout

Compare with the same 24-byte prefix, before payloads:

| Layout | Three / six sections | Trade-off |
|---|---:|---|
| Six fixed offset/length slots | 48 / 48 B | Constant lookup, absent slots need sentinels; adding a seventh changes the header |
| Inline type, flags, length then value | 36 / 48 B | Smallest; must walk past payloads to locate later tables or retain spans |
| **Packed directory** with explicit offsets | 42 / 60 B | Two extra bytes per section vs inline; check all extents up front, reject inconsistent offsets in one pass |

Use the directory: 18 B for the common three sections and at most 48 B
for eight. It follows the contiguous-range checks in [ShowImage](../../App/Src/show_image.c)
without requiring sorting, arbitrary seeking or a heap. One-byte alignment
throughout; decode fields bytewise, never cast to native structures.

See the [D55 header](IMAGE_V3_BINARY.md#serialization-and-header),
[directory](IMAGE_V3_BINARY.md#directory-and-features) and
[record layouts](IMAGE_V3_BINARY.md#record-layouts) for exact candidate
values. Critical means required to understand if present. Unknown noncritical
sections can carry only descriptive information; no executable reference may
depend on them. Incompatible framing or instruction changes require a new
respective version. Do not infer support from a larger H.

## D45 — integrity and acceptance

Reuse [v1 CRC support](../../App/Src/scenario_image.c): CRC-32/ISO-HDLC,
reflected polynomial `EDB88320`, initial and final XOR `FFFFFFFF`, check
`123456789` → `CBF43926`. Process `[0,12)` then `[16,L)` as one stream;
**omit**, do not zero, bytes 12–15. Cover every section including ignored
extensions. Per-section CRCs add 4N bytes and bookkeeping but cannot authorize
partial playback. Use one CRC since the whole candidate must pass anyway.

Use the [D55 feature mask](IMAGE_V3_BINARY.md#directory-and-features). Derive
the union from all decoded records and instructions, including unreachable
code. Require exact equality and a subset of actual build support. This costs
four bytes vs deriving only, but allows early incompatibility reporting.
A cleared bit cannot disable a check. Device limits are separate from features.

1. Bind immutable staging bytes and owner. Check actual size 24–8,192 before
   header reads, prefix, versions, fixed fields, H ≤ L and L ≥ H + N.
2. Check CRC. Starting at `expected = H`, require each offset equal to
   expected, offset ≤ L and `1 ≤ length ≤ L − offset`. Advance in at least
   32 bits. Require final end L. No gap, alias, overlap, wrap or trailing byte.
3. Validate complete section grammars, references, ranges, resource limits,
   feature mask and all CODE without executing it. No descriptor on failure.
   Report phase and byte offset. Keep structural validity separate from
   activation: recheck placement, commissioning, authority and ownership
   before switching. Rejection never fades or replaces the running show.
4. Follow [D32–D33](OWNERSHIP.md#one-staging-owner). Retain bounded cursors,
   CRC, spans, partial UTF-8 state and loop stack across yields. Start evaluation
   with one phase per pass: one header, 32 CRC/data bytes, one directory entry,
   or ≤16 instructions **and** ≤32 encoded bytes. Slice long records; bound
   cross-checks separately. Invalidate stale work on cancellation, timeout or
   buffer reuse. At maximum size CRC alone needs 256 such passes, not necessarily
   256 ms. No borrowed pointers after role changes.

### Worked candidate

One red pixel, canvas 1, no extensions. H = 42, L = 63, mask 0. The proposed
[payload](IMAGE_V3_PAYLOAD.md) commits the initial mapping then ends. Hex:

```text
58 4D 41 53 03 02 03 00 3F 00 2A 00 50 23 E8 D4
01 00 06 00 00 00 00 00
01 01 2A 00 02 00  02 01 2C 00 0C 00  03 01 38 00 07 00
04 00
00 00 01 00 00 00 00 FF 64 00 00 00
01 00 00 00 FF 00 00
```

CRC `D4E82350` covers 59 bytes. Changing the last byte breaks integrity;
changing the third offset to 55 and recomputing CRC still fails contiguity.
This is a review vector, not a released file or an instruction to upload.
