# RET6 library show image v2 (#147)

**Read-only on the installed library firmware.** This is the image inside a
[show library](NOR_SHOW_LIBRARY.md) bank, not a NOR record, wire message or
firmware upgrade. The [compiler](scenario-compiler.md#build-a-v2-show-offline) and
[disassembler](scenario-disassembler.md) support v2 offline. The boot slots
and legacy uploader still require [v1](eeprom-image-format.md). Never send
v2 through legacy STAGE. The v1 boot pair, its loader, and `XNOR` have no new interpretation.

## Byte layout

A complete binary file and the corresponding image sector are **exactly
4,096 bytes**. `imageLength` counts packed bytes, not sector capacity. Reject
short or long files even when their packed prefix looks valid. Integers are
unsigned little-endian. Offsets are relative to byte zero of this image,
never to an MCU or NOR address. Serialize fields, not C structures.

| Offset | Bytes | Field | Required value |
|---|---:|---|---|
| `00` | 4 | Magic | ASCII `XMAS` (`58 4D 41 53`) |
| `04` | 1 | Storage version | `02` |
| `05` | 1 | Instruction version | `01` |
| `06` | 1 | Scenario count `N` | 1–16 |
| `07` | 1 | Pixel count | `14` hex (20 decimal) for this RET6 profile |
| `08` | 2 | `imageLength` (`L`) | `16 + 5N` through 4,096 inclusive |
| `0A` | 1 | Directory stride | `04` |
| `0B` | 1 | Reserved | `00`; reject any other value, including v1 `A5` |
| `0C` | 4 | CRC-32 | As defined below |
| `10` | `4N` | Directory | Ordered `(offset:u16, length:u16)` pairs |
| `16 + 4N` decimal | variable | Programs | Packed in directory order, ending exactly at `L` |
| `L` | `4096 - L` | Padding | Every byte `FF`; empty at full capacity |

Header offsets through `10` are hexadecimal. `N`, lengths and counts in
formulae are decimal. A single program has at most 4,076 bytes including END;
16 programs share at most 4,016 bytes. One-entry minimum is 21 packed bytes.
This version expands storage, **not pixel addressing**. A later scalable
instruction profile needs its own identifiers and specification; never widen
an operand or treat 20 pixels as a wildcard on these bytes.

### Integrity

Use CRC-32/ISO-HDLC (reflected polynomial `EDB88320`, initial and final XOR
`FFFFFFFF`; ASCII `123456789` gives `CBF43926`). For a validated length,
compute over `[0,12)` followed by `[16,L)` as one byte stream. Exclude the CRC
field entirely, not four zero bytes. Store the result least-significant byte
first. Exclude padding from the inner CRC but **check every padding byte**.
The outer bank must protect all 4,096 bytes including the stored CRC and
padding. CRC is not authentication.

The image has no validity or commit marker. Only the separately specified
[outer metadata](show-bank-format.md) can bind a show ID, bank, generation and committed state.
A valid image alone never authorizes playback from a bank or a write.

### Directory and programs

Start `expected = 16 + 4N`. For each entry, require `offset == expected`,
`offset <= L` and `1 <= length <= L - offset`, then advance `expected` by
`length`. Require `expected == L` after the final entry. Use at least 32-bit
arithmetic for size calculations before narrowing. Reject gaps, aliases,
wraparound, overlap, reordering and unclaimed packed bytes.

Decode each range independently using [instruction set v1](instruction-set.md).
The v1 EEPROM cache size is not an instruction limit. Do not execute while
validating. Check operand availability against the entry end, not the next
entry or sector end. Reject unknown opcodes, pixel indices outside 0–19,
SHIFT directions outside 0–1, unmatched loops, nesting beyond four and
missing or premature END. END must be the final instruction at depth zero.
Operand bytes equal to zero are not END. Validate all entries, including
those not selected and instructions after infinite loops. Preserve the VM's
16-instruction execution budget, brightness, SHOW and WAIT semantics.

## Compatibility and failure behavior

- Select a supported format using the declared version **and** the expected
  transport/file size. Reject unknown combinations. A v2 image with `L=512`
  remains a 4 KiB file. A v1 file padded to 4 KiB is not v2. Never fall back
  to a different decoder on validation failure.
- Keep existing v1 outputs byte-identical by default. Compilation of
  v2 requires an explicit `--format v2`. Validate count, pixels and packed
  size before emission. Reject oversize input, never truncate or split it.
  Rebuild from source to change storage version; do not patch header bytes.
- The first v2 tools target exactly 20 pixels. Disassembly must preserve entry
  order and all instructions. Recompiling a canonical disassembly must reproduce
  all 4,096 bytes. Show names, selected index, IDs, physical addresses and
  session tokens are not part of this portable image.
- Reject the entire candidate on any error. Preserve the playing cache, output
  and selected index. Return no executable descriptor for partially validated
  input. No confirmation, WREN or erase follows an image-validation failure.

## Cooperative validation contract

The host can process a complete file synchronously. Firmware must retain a
static validation context tied to an immutable candidate and its owner.
Each application pass advances **one** phase by at most the following amount,
then returns to normal service, even at a phase boundary:

| Phase | Maximum per pass |
|---|---|
| Framing and fixed fields | One 16-byte header; establish exact extent and bounds before using `L` |
| CRC and erased padding | 32 input bytes total, skipping offsets 12–15; carry the finalized CRC with `ScenarioImage_ExtendCrc32`, starting at zero |
| Directory | One entry and its range checks |
| Bytecode | At most 16 whole instructions **and** at most 32 encoded bytes; defer an instruction that would exceed either budget |
| Publication | One validated descriptor transfer, no full-image copy |

Retain the phase, CRC, byte/entry cursors, expected offset, current entry end,
loop depth and owner identity across yields. Do not reset loop depth at a
chunk boundary. Invalidate the context on cancellation, timeout, cache reuse
or ownership change. Publication requires all phases to succeed for the same
bytes. The synchronous `ScenarioVm_Start` bytecode validation remains a v1
path. Do not call it on large programs or add an unchecked raw-byte bypass.

These are work limits, not timing measurements. Before target acceptance,
measure worst-case cycles and IRQ masking under USART and SPI load, RX queue
peaks, playback jitter and end-to-end selection latency. DMA must still refill
within 30 µs; this is an interrupt deadline, not a whole-task time slice.
Include SPI command overhead, metadata reads and validation in deadlines.
The existing 16 extra SPI passes per tick are not a guaranteed byte rate.

## Portable integration (#151)

`make check-show` ARM-compiles [ShowImage](../App/Inc/show_image.h) separately.
Only the [read-only library build](show-control.md) links it.
The module checks **inner image bytes**,
not bank provenance, selection, authorization or outer commit state. Those
remain the responsibility of the library owner. Nothing here changes
boot, `next`, XMUP or the physical strip.

1. The single application owner supplies a fully populated, dedicated, static
   4 KiB cache to `ShowImage_Begin` with position 0 or 1. Treat the entire
   buffer as immutable from then until release: no DMA writes, aliases or
   refills. The two positions hold private validation state, not the image
   bytes. A zero ticket means refusal; tickets are local and never wrap.
2. Advance only the current candidate with `ShowImage_Process(ticket, nowMs)`
   once per application pass. Continue servicing playback and communications.
   Validation expires at 4,000 ms from binding using unsigned tick subtraction;
   this is a software limit, not a measured latency. Ready bindings do not
   expire. A failed or expired ticket remains unusable until released.
3. Only after a ready verdict, bank verification, player stop and the normal
   black transition may the owner call `ShowImage_StartVm(ticket, index, vm)`.
   The checked entry boundaries are private. Start, restart and switching
   reuse them without reading a new directory or walking the program again.
   A busy transport or running VM blocks the handoff. Keep the VM object
   alive and exclusively owned until stopped and detached. A successful switch
   of the same VM detaches its prior binding, not the prior cache itself.
4. Use `ShowImage_Release` on cancellation, failure or retirement. Release
   fails while the bound VM is not stopped. Confirm release **before**
   reassigning storage; stale tickets cannot act on a new binding. A failed
   candidate never takes ownership of playback. The API does not detect
   unauthorized in-place writes to a caller's immutable buffer.

`make test` feeds the host verdicts to a whole-buffer C test oracle and the
cooperative implementation. The oracle uses the existing synchronous v1
instruction checker; it is not linked into firmware. Tests inspect private
cursors to verify work limits, interrupt validation at each phase, exercise
wraparound, and play a 4,076-byte program into a fake transport. Target stack,
interrupt latency and DMA timing remain unmeasured for this path.

## Independent reference vectors

`Tests/test_show_image_v2_vectors.py` supplies `valid_vectors()` and
`invalid_vectors()` without importing any project codecs. Run with
`python3 -B Tests/test_show_image_v2_vectors.py` or `make test`. It checks
fixture integrity. `Tests/test_show_image_v2_tools.py` checks the host codecs.
`Tests/check_show_image.py` and `Tests/test_show_image.c` compare all 42
fixtures, the six-example bundle and additional boundary cases against the
host verdict, including loops and operands spanning validation passes.

CRCs below are numeric values, not their serialized order. Append FF through byte 4,095 to each
short example.

Minimum (one END, `L=21`, CRC `F83EC7F4`):

```text
58 4D 41 53 02 01 01 14 15 00 04 00 F4 C7 3E F8
14 00 01 00 00
```

Mixed (`L=40`, CRC `F79FE704`): first FILL, SHOW, WAIT 4660, END;
second SET_PIXEL at index 19, SHOW, END. The second offset is 33 decimal.

```text
58 4D 41 53 02 01 02 14 28 00 04 00 04 E7 9F F7
18 00 09 00 21 00 07 00 02 12 34 56 04 05 34 12
00 03 13 01 02 03 04 00
```

| Other positive vectors | `L` | CRC-32 |
|---|---:|---|
| Four nested loops across validation yields | 58 | `64584885` |
| 16 independent END entries | 96 | `3354956B` |
| 491 CLEARs then END | 512 | `40203360` |
| 492 CLEARs then END | 513 | `24FDA821` |
| 4,074 CLEARs then END | 4,095 | `93E72334` |
| 4,075 CLEARs then END | 4,096 | `634E09B3` |

The control vector uses LOOP counts 0, 1, 2 and 255, BRIGHTNESS 0, SHIFT 0,
SHIFT 1, BRIGHTNESS 255, 17 CLEARs, four END_LOOPs and END. Its open loops
span both validation budgets. Validate the bytes; do not execute the infinite
outer loop to completion.

Negative cases include physical length 4,095/4,097, declared length 4,097,
CRC mismatch, non-FF padding, unsupported fields, invalid directory ranges,
malformed programs and an invalid last byte at full capacity. Structural
edits are resealed where possible so a CRC-only checker cannot pass. Include
an encoder rejection test for 4,076 CLEARs plus END (4,097 packed bytes).
