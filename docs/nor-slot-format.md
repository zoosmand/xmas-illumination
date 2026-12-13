# Scenario NOR container v1 (#108)

The maintainer approved the sector map, container format and recovery policy
for Phase 6. The implementation is host-tested only. Reading `0x7FFFFF` alone
does not establish that either sector is empty. Verify both sectors before
provisioning. Physical changes require separate authorization.

## Layout

W25Q64 offsets (inclusive): A `0x7FE000–0x7FEFFF`, B
`0x7FF000–0x7FFFFF`. These occupy the final two independently erasable 4 KiB
sectors, away from the programmed low addresses observed in #94. The rest of
the device is outside this format. Tests use two zero-based model sectors.

Offsets below are relative to one slot. All integers are unsigned little-endian.
Never serialize a C structure. Each programmed region starts on a separate
256-byte page; no program crosses a page boundary.

| Offset | Bytes | Contents |
|---|---:|---|
| `000` | 4 | ASCII `XNOR` |
| `004` | 1 | Container version `01` |
| `005` | 1 | Flags, must be zero |
| `006` | 2 | Stored image size, exactly 512 (`00 02`) |
| `008` | 4 | Generation, including zero and `FFFFFFFF` |
| `00C` | 4 | Bitwise complement of generation, 32 bits |
| `010` | 4 | CRC of bytes `100–2FF` including unused image padding |
| `014` | 4 | CRC of bytes `000–013`, including image CRC |
| `100` | 256 | First half of unchanged [v1 image](eeprom-image-format.md) |
| `200` | 256 | Second half of image |
| `300` | 4 | Final commit: ASCII `DONE` (`44 4F 4E 45`), no NUL |

Unlisted bytes are left erased (`FF`) and ignored on read. Both outer CRCs
use CRC-32/ISO-HDLC (reflected polynomial `EDB88320`, initial and final XOR
`FFFFFFFF`; `123456789` gives `CBF43926`). The inner image retains its own
marker, declared length and CRC rules. The outer commit is checked by exact
comparison, not included in either CRC. CRCs detect accidental corruption;
they do not authenticate content.

### Independent example

For generation `12345678` (hex), a single 20-pixel scenario consisting of END
and 491 trailing `FF` bytes, the header and first 21 image bytes are:

```text
000: 58 4E 4F 52 01 00 00 02 78 56 34 12 87 A9 CB ED
010: 87 14 79 F4 05 0E E1 DC
100: 58 4D 41 53 01 01 01 14 15 00 04 A5 67 2B 25 0C
110: 14 00 01 00 00
300: 44 4F 4E 45
```

## Boot selection

1. Require complete successful reads of header, commit and image. Missing or
   incomplete samples are not valid. Never use stale bytes after an I/O error.
2. Validate the commit, fixed fields, generation complement, both outer CRCs,
   then the entire inner image with `ScenarioImage_Validate` including directory,
   bytecode and the caller's required pixel count. No implicit pixel conversion.
3. Neither valid: built-in fallback. One valid: use it regardless of the other
   generation. Both valid: compute `d = (B - A) mod 2^32`. Select B for
   `1..0x7FFFFFFF` and A for `0x80000001..0xFFFFFFFF`. Thus zero follows
   `FFFFFFFF`. Normal replacements leave consecutive generations.
4. Equal or exactly half-range apart: choose A deterministically **for playback
   only**, report ambiguity and inhibit automatic updates pending resolution.

The validator retains only validity and generation. A future loader may reuse
one 512-byte scratch area: if rereading the winner, validate the actual bytes
and generation again before publishing an immutable cache. No unvalidated
candidate reaches the VM. Phase 7 owns the loader, retry and pixel policy.

## Replacement and recovery contract

This describes future behavior, not permission to write. A playback choice
alone never grants erase permission. Resolve I/O errors, protect existing
contents, enforce backup confirmation and stopped-black ownership first.
Never infer an empty device from an unreadable or corrupt pair. For explicitly
approved first provisioning of a verified empty pair use A, generation zero.
Otherwise preserve the valid active sector and select the other sector with
active generation plus one modulo `2^32`. Do not automatically overwrite a
conflicting pair, unknown format or unrecognized data.

1. Validate the complete source image and prepare the final header in RAM.
2. Erase only the destination sector. Wait for bounded completion and verify
   all 4096 bytes erased, **including any previous commit**, before programming.
3. Program the 24-byte header and two 256-byte image pages separately. Bound
   each operation, check status, compare readback with the source and verify
   both integrity layers. Check the commit area is still erased. Any failure
   stops the sequence before commit.
4. Program `DONE` in a separate final operation. Wait for completion, reread
   and validate the committed slot. Never erase the previous sector as cleanup.
   If completion is uncertain, rescan both slots rather than retrying blindly.

A cut during inactive erase may leave the old **older** slot intact or invalid.
The generation/complement pair cannot become a different valid pair by erase
alone. After verified erase, interrupted metadata or payload has no commit.
A torn commit is rejected unless all four bytes already equal `DONE`; at that
point the entire image was verified, even if the host never received an ACK.
This assumes independent sectors and no unrelated damage to the active sector.

## Host evidence

Run `make test` (`Tests/test_scenario_slot.c`). The RAM model rejects
cross-page programs, zero-to-one programming, out-of-range destinations and
active-sector changes. It simulates reboot after each erased byte in forward
or reverse order and after each cleared program bit in a fixed order. Cases
cover first provisioning, both replacement directions, generation rollover,
failed staging verification, ambiguous ordering, corrupt inner bytecode and
single-bit changes throughout all protected fields, including image padding.
These are deterministic cut points, not exhaustive electrical brownout tests
or a simulation of every possible bit ordering. No NOR driver is invoked.
