# Scenario NOR container v1 (#108)

The maintainer approved the sector map, container format and recovery policy
for Phase 6. Phase 7 integrates read-only boot selection. Reading `0x7FFFFF` alone
does not establish that either sector is empty. Verify both sectors before
provisioning. Physical changes require separate authorization.

The [show library proposal](NOR_SHOW_LIBRARY.md) considers additional,
independently selectable shows. It does not change this map or authorize
any new storage operations.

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

## Read-only boot loader (#110)

RET6 requires exactly 20 pixels. Recompile 16-pixel sources with
`--pixels 20` and review any fixed indices or shifts. An incompatible newer
image does not prevent an older compatible one from playing.

The application task keeps the strip black while servicing heartbeat, XMUP,
watchdog and one SPI step per pass. Check SR1 and require JEDEC `EF 40 17`.
Read each commit before the corresponding header. Order eligible headers
using the serial rule above, but do not grant playback on metadata alone.
Validate the nonpreferred image first so the usual winner remains in the
single 512-byte cache. Each image takes sixteen 32-byte READ transactions.
If the preferred image fails after overwriting the cache, reread the first
slot, requiring a fresh commit, identical header and complete validation
again. A changed or unreadable last candidate selects fallback. Only a
terminal valid choice publishes a view; no further storage service occurs
until reboot.

Each probe attempt has 500 ms; each slot frame has 100 ms. Retry a failed
probe or frame once, rebuilding the command after SPI reset on transport
faults. Wrong JEDEC ID stops immediately. The 4 s overall deadline overrides
all retries and selects fallback. The adapter checks opcode and frame length
before asserting CS. There is no write path or automatic rescan during playback.

Ambiguity is a playback decision, not a repair. A future recovery operation
must preserve both backups, obtain explicit operator selection of the image
to keep and authorization to replace the other slot, then commit a strictly
newer generation and rescan. Do not clear ambiguity merely on reset. No
such command exists in this build.

## Replacement and recovery contract

This describes future behavior, not permission to write. A playback choice
alone never grants erase permission. Resolve I/O errors, protect existing
contents, enforce backup confirmation and stopped-black ownership first.
Never infer an empty device from an unreadable or corrupt pair. For explicitly
approved first provisioning of a verified empty pair use A, generation zero.
Otherwise preserve the valid active sector and select the other sector with
active generation plus one modulo `2^32`. Do not automatically overwrite a
conflicting pair, unknown format or unrecognized data. Check BP/TB/SEC/CMP
and any individual locks before provisioning: top-sector protection may
cover both slots. Refuse protected targets; never silently change protection.
After an uncertain commit, resolve durability before reclaiming the previous
copy. An exact marker read is not proof of long-term cell retention.
We do not reinforce an existing `DONE`: the writer only programs erased bytes,
and retrying a marginal commit would modify the active sector. A failed
installation inhibits subsequent mutations for the session. After a power
cut the device cannot infer prior uncertainty from an exact marker alone;
retaining the archived backup and resolving uncertainty before allowing
another replacement remain operator responsibilities.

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
