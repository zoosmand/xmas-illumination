# EEPROM image format version 1

This document is the authoritative byte-level specification for storage format
version 1. It applies to the 512-byte FT24C04 scenario EEPROM. Implementations
must serialize and parse individual bytes; they must not map these records onto
C structures.

The instruction bytes stored by this format are defined by
[`instruction-set.md`](instruction-set.md).

## Numeric encoding

All multi-byte integers are unsigned and little-endian. Address and length
values are byte counts from the beginning of EEPROM address `0x000`.

Storage-format or instruction-set changes that alter the meaning of existing
bytes require a new version. Reserved values must not be reinterpreted within
version 1.

## Capacity and limits

| Item | Version-1 limit |
|---|---:|
| EEPROM capacity | 512 bytes |
| Header size | 16 bytes |
| Directory entry size | 4 bytes |
| Scenario count | 1 through 16 |
| Pixel count | 1 through 32 |
| Image length | 21 through 512 bytes |

The minimum image contains the 16-byte header, one 4-byte directory entry, and
one one-byte `END` scenario.

## Image layout

The image is packed from EEPROM address `0x000`:

1. 16-byte image header.
2. `scenarioCount` four-byte directory entries.
3. Scenario bytecode, packed in directory order without gaps.
4. Bytes from `imageLength` through `0x1FF` are outside the image and ignored.
   Image generators should fill them with `0xFF` for deterministic output.

A variable-length directory was selected instead of the preliminary fixed
48-byte directory. It costs four bytes per scenario and therefore leaves 492
bytecode bytes for one scenario, 464 bytes for eight scenarios, or 432 bytes
for the maximum 16 scenarios. A fixed directory would consume space even when
its entries were unused.

## Header

| Offset | Size | Field | Required value or meaning |
|---:|---:|---|---|
| `0x00` | 4 | `magic` | ASCII `XMAS`: `58 4D 41 53` |
| `0x04` | 1 | `storageVersion` | `0x01` |
| `0x05` | 1 | `instructionVersion` | `0x01` |
| `0x06` | 1 | `scenarioCount` | 1 through 16 |
| `0x07` | 1 | `pixelCount` | 1 through 32 and no greater than firmware capacity |
| `0x08` | 2 | `imageLength` | Total packed image length, 21 through 512 |
| `0x0A` | 1 | `directoryEntrySize` | `0x04` |
| `0x0B` | 1 | `validMarker` | `0xA5` |
| `0x0C` | 4 | `crc32` | Integrity value described below |

Version 1 defines no flags and no reserved header bytes; all 16 bytes above have
fixed meanings. Adding header flags or fields requires a new storage-format
version.

A firmware build may support fewer than 32 pixels. Embedded application logic
must reject, rather than truncate, an image whose `pixelCount` differs from its
configured physical strip count or exceeds its framebuffer capacity. The
current confirmed target therefore accepts 16. Host tools may use any
version-1 value from 1 through 32 when no physical target is selected.

### Validity marker

`validMarker` distinguishes a completed image from an interrupted update. The
only valid value is `0xA5`; every other value makes the image invalid before CRC
or directory processing.

A future EEPROM programming procedure must invalidate byte `0x0B` before
changing any other image byte. It may write the new header, directory, bytecode,
and CRC with byte `0x0B` still invalid, verify them, and write `0xA5` last. The
CRC is calculated as if byte `0x0B` already contains `0xA5`. This marker does not
make an update fully atomic, but it prevents execution of a known incomplete
image. EEPROM programming remains outside the scope of version-1 parsing.

## CRC-32

The `crc32` field stores CRC-32/ISO-HDLC in little-endian order.

| Parameter | Value |
|---|---|
| Width | 32 bits |
| Polynomial | `0x04C11DB7` |
| Reflected polynomial used by an LSB-first implementation | `0xEDB88320` |
| Initial value | `0xFFFFFFFF` |
| Input reflected | yes |
| Output reflected | yes |
| Final XOR | `0xFFFFFFFF` |
| Check value for ASCII `123456789` | `0xCBF43926` |

Process these ranges in order as one continuous byte stream:

1. Header bytes `0x00` through `0x0B` inclusive.
2. Bytes `0x10` through `imageLength - 1` inclusive.

Header bytes `0x0C` through `0x0F`, which contain the stored CRC, are excluded.
Bytes at or beyond `imageLength` are also excluded. The calculated 32-bit value
must exactly equal the little-endian value stored at `0x0C`.

The two-range definition permits incremental validation with a small fixed
buffer for general format consumers. The embedded version-1 VM nevertheless
uses the fixed image cache required by
[`instruction-set.md`](instruction-set.md) so validation and execution operate
on the same immutable bytes.

## Scenario directory

The directory begins at `0x010` and contains exactly `scenarioCount` entries.
Entry zero names scenario zero, entry one names scenario one, and so on. The
button selector uses this order.

Each entry is four bytes:

| Entry offset | Size | Field | Meaning |
|---:|---:|---|---|
| `+0` | 2 | `offset` | Absolute EEPROM address of the first instruction |
| `+2` | 2 | `length` | Scenario length in bytes, including final `END` |

Let:

```text
directoryEnd = 16 + scenarioCount * 4
```

Version 1 requires packed, ordered scenarios:

- Entry 0 `offset` equals `directoryEnd`.
- Every `length` is at least 1.
- For every entry after entry 0, `offset` equals the previous entry's
  `offset + length`.
- Every addition must be checked without integer wraparound.
- The final entry's `offset + length` equals `imageLength`.
- Every scenario range lies completely within `directoryEnd..imageLength`.

These rules prohibit gaps, overlap, aliases, out-of-order scenarios, and hidden
bytes inside the declared image. The explicit offsets are retained to make
corruption detectable and to allow a future format version to relax packing
without changing the basic directory concept.

## Validation order and rejection conditions

A parser must perform bounded reads and reject the image on the first failure.
The following order is recommended so untrusted lengths are not used too early:

1. Read the 16-byte header.
2. Verify magic, both versions, scenario count, pixel count, image length,
   directory entry size, and validity marker.
3. Confirm that `16 + scenarioCount * 4` fits within `imageLength` and the
   physical 512-byte device.
4. Calculate and compare CRC-32 using bounded storage reads.
5. Read and validate every directory entry and all packed-range relationships.
6. Structurally validate each scenario using instruction-set version 1 rules.
7. Accept the image only after every scenario passes.

Reject an image for any of the following:

- Storage read failure, timeout, or short/incomplete read.
- Incorrect magic or validity marker.
- Unsupported storage or instruction-set version.
- Scenario or pixel count outside supported limits.
- Image length outside the physical device or below the calculated minimum.
- Unsupported directory entry size.
- CRC mismatch.
- Arithmetic overflow while calculating a boundary.
- Directory gap, overlap, alias, disorder, or out-of-range entry.
- Zero-length scenario.
- Any invalid scenario bytecode condition listed in `instruction-set.md`.

On rejection, firmware must not execute any byte from the image. It must select
the flash-resident version-1 fallback scenario specified in
[`instruction-set.md`](instruction-set.md) and remain responsive to the button,
heartbeat, LED transport, and watchdog.

## Negative conformance vectors

These short vectors supplement the complete valid example. A validator must
reject each one for the stated reason:

| Vector or mutation | Required rejection reason |
|---|---|
| Scenario `09 00` | `0x00` is the brightness argument, not a decoded final `END` |
| Scenario `07 01 07 01 07 01 07 01 07 01 08 08 08 08 08 00` | Loop depth 5 exceeds the limit of 4 |
| Scenario `00 00` | First `END` occurs before the final byte |
| Scenario `06 02 00` | `SHIFT` direction 2 is invalid |
| Example with byte `0x0B` changed from `A5` to `00` | Invalid marker; CRC is not evaluated |
| Valid example with CRC byte `0x0C` changed from `E0` to `E1` | CRC mismatch |

For scenario-only vectors, a test harness supplies valid image metadata and a
scenario boundary exactly equal to the listed byte count. Compiler,
disassembler, image-validator, VM, and simulator tests should reuse these
vectors so all tools agree on rejection behavior.

## Complete version-1 example

The following 42-byte image declares two scenarios for 16 pixels. Scenario 0
repeats a red frame every 1000 ms forever. Scenario 1 displays green and ends.
Bytes `0x02A..0x1FF` are outside the image and should be `0xFF` in a full
EEPROM file.

```text
Offset  Bytes
0000    58 4D 41 53 01 01 02 10 2A 00 04 A5 E0 83 AD AD
0010    18 00 0C 00 24 00 06 00
0018    07 00 02 FF 00 00 04 05 E8 03 08 00
0024    02 00 FF 00 04 00
```

CRC coverage is bytes `0x000..0x00B` followed by `0x010..0x029`. The expected
CRC-32 value is `0xADAD83E0`, stored little-endian as `E0 83 AD AD`. A complete
512-byte file formed by appending 470 bytes of `0xFF` has SHA-256:

```text
f404a912c783791b7ac1a6fe564b8b56e1e49922fad0cb92d886098829c8d5e4
```

The CRC can be reproduced with Python's standard CRC-32 implementation:

```python
import binascii

header_without_crc = bytes.fromhex(
    "58 4D 41 53 01 01 02 10 2A 00 04 A5"
)
directory_and_bytecode = bytes.fromhex(
    "18 00 0C 00 24 00 06 00 "
    "07 00 02 FF 00 00 04 05 E8 03 08 00 "
    "02 00 FF 00 04 00"
)
assert binascii.crc32(header_without_crc + directory_and_bytecode) == 0xADAD83E0
```
