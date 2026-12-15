# Redundant show banks: offline model (#153)

**Not an address map or an upload protocol.** This is the outer record for the
[eight-show proposal](NOR_SHOW_LIBRARY.md). It neither reuses nor extends the
legacy `XNOR` boot pair. IDs 1–8 each have two banks, A and B. The owner must
obtain the expected ID and side from a separately approved map, never from
untrusted bytes. No SPI, erase, program, provisioning or repair API is added.

## Bank bytes

One logical bank is 8,192 bytes. Offsets below are hexadecimal, relative to
that bank, not device addresses. All integers are unsigned little-endian.
Never serialize a C structure. CRC means CRC-32/ISO-HDLC as in the
[inner image specification](show-image-v2.md#integrity).

| Offset | Bytes | Required content |
|---|---:|---|
| `0000` | 4096 | Entire canonical [v2 image](show-image-v2.md), including FF padding |
| `1000` | 4 | ASCII `XBNK` |
| `1004` | 1 | Bank format 1 |
| `1005` | 1 | Expected show ID, 1–8 |
| `1006` | 1 | Expected side: A = 0, B = 1 |
| `1007` | 1 | Inner storage version 2 |
| `1008` | 4 | Generation, including zero and `FFFFFFFF` |
| `100C` | 4 | Bitwise complement of generation |
| `1010` | 2 | Packed length, equal to image bytes 8–9 |
| `1012` | 1 | Entry count, equal to image byte 6 |
| `1013` | 1 | Pixel count, equal to image byte 7 |
| `1014` | 4 | CRC over `[0000,1000)` including the inner CRC and padding |
| `1018` | 4 | Reserved FF |
| `101C` | 4 | CRC over `[1000,101C)` including reserved bytes |
| `1020`–`10FF` | 224 | Erased FF |
| `1100` | 4 | Exact ASCII `DONE` (`44 4F 4E 45`) programmed last |
| `1104`–`1FFF` | 3836 | Erased FF |

For the independent `mixed` image, show 1, side A, generation 42, the full
32-byte metadata header is:

```text
58 42 4E 4B 01 01 00 02 2A 00 00 00 D5 FF FF FF
28 00 02 14 E4 34 8B 2F FF FF FF FF C4 0E 1E 92
```

The committed bank SHA-256 is
`4d8095d9ba505b00bf471b1e3d14bbc9c0517f404052cb90f7d8893638750e14`.
CRC protects against accidental corruption, not malicious substitution.

## Classification and selection

A complete observation requires all 256 ordered 32-byte chunks, including
reserved regions. The following states describe bytes, not the cause of an
interruption. No state is itself a write grant.

| State | Meaning |
|---|---|
| `UNKNOWN` | Missing/incomplete observation, cancelled, timed out or validator unavailable. Do not infer the contents. |
| `BLANK` | All 8,192 bytes FF. |
| `ORPHAN` | Metadata sector entirely FF, image sector not entirely FF. May contain an intact old image, erase residue or partial new bytes. |
| `INVALID` | Other noncanonical data: wrong identity, damaged metadata, bad CRC, invalid inner program, dirty padding or impossible marker. |
| `INCOMPLETE` | Every check except DONE passes. Marker differs from DONE but `(observed & intended) == intended` at each byte, including a completely erased marker. |
| `COMMITTED` | Entire record valid, marker exactly DONE. |

Only `COMMITTED` competes for playback. `ShowBank_Select` requires observations
of A and B for the same requested show from one exclusive, stable media view.
Do not combine records across resets, ownership changes or writes. Discard both
summaries if the view changes. Missing, mismatched or unknown observations give
`UNRESOLVED`: keep current playback, not a speculative selection. Two blank
banks give `EMPTY`; other pairs with no committed bank give `NO_VALID`.
One committed bank wins against a known noncommitted peer. With two committed
banks, reuse `ScenarioSlot_Order`: for unsigned `B - A`, B wins from 1 through
`7FFFFFFF`, A above `80000000`. Equal or half-range generations report
`AMBIGUOUS_A` (A for deterministic playback only; no automatic replacement).
Generations are local to the show. No global newest-show selection exists.

## Bounded scan and ownership

`make check-show` compiles the model for ARM but does not link it into any
firmware profile. The single cooperative owner must:

1. Start a scan with `ShowBank_Begin`. A zero ticket is refusal. Scan tickets
   do not wrap and are unrelated to XMUP, VM and writer permissions.
2. Feed `ShowBank_Feed` one exact 32-byte chunk per service pass at successive
   offsets, starting at zero. The model copies the image into one private
   candidate cache and incrementally hashes it. Only the header, marker and
   blank/padding checks are retained for the metadata sector. A bad current
   chunk cancels the observation. Never treat a failed feed as a completed
   record. Call `ShowBank_Cancel` on read failure, owner loss or abandonment.
3. After the last chunk, call `ShowBank_Process` once per pass until terminal.
   Supply an output record on every call. Pending calls clear it to UNKNOWN.
   A plausible header binds the private bytes to the nonplaying `ShowImage` position;
   the inner validator advances by at most one bounded phase per pass. The
   15 s overall and 4 s inner deadlines are wrap-safe software bounds, not
   measured timings. The owner must keep servicing or cancel outstanding work.
4. Ordinary `ShowBank_Process` releases the private binding. Store the summary
   only; neither its ticket nor writable cache bytes are exported. Lost
   validator ownership is UNKNOWN, not a failed media check. Only the
   [playback owner](NOR_SHOW_LIBRARY.md#portable-playback-model-157) can
   retain the validated winner reread via the private preparation path.
   A prepared image excludes further scans until acquired or discarded.

## Replacement and recovery boundaries

The host model starts with a known older destination and a retained committed
winner. Metadata erase comes first: even if an old DONE survives a partial
erase, the image must not change until the entire metadata sector is verified
blank. Next erase and verify the image sector. Program the complete new image
in disjoint aligned 32-byte chunks (skip all-FF chunks where appropriate),
then the 32-byte header. Verify both sectors against the expected uncommitted
record before programming DONE once on its dedicated page. Verify again
before reporting completion. At most eight page-program operations per page
per erase cycle; no automatic replay or reinforcement of a partial marker.

This describes ordering, **not authority**. A real writer must separately
verify that the show is non-playing, audit both banks, preserve the correct
backup, bind explicit confirmation, stop through black, recheck, and obtain
independent inactive-only SPI enforcement. Blank first installation requires
its own permission. Never erase a damaged peer automatically, even if its
metadata is entirely FF. Preserve both sectors of the affected bank and the
retained winner; require known provenance, an exact durable 8 KiB backup,
fresh independent comparison and a separately reviewed discard procedure.
If neither bank is valid, escalate rather than provision. Legacy repair does
not apply. Unknown outcomes require observation, not another confirmation.

## Host evidence and limits

`make test` runs `Tests/check_show_bank.py` and `Tests/test_show_bank.c`.
Python serializes reference banks independently of the C classifier. The
host array models 16 banks; it is not target RAM. Both directions replace
generation `FFFFFFFE` with zero while retaining `FFFFFFFF`. The candidate
contains all six example programs. Reclassify the destination after every
ascending erase-byte step and every actual one-to-zero programmed bit in
low-bit-first order. The retained summary is computed once from immutable
bytes. Only a complete new commit may displace the winner. Compare the final
library byte-for-byte, including all 15 non-target banks.

The deterministic trajectories cover 16,384 erase steps and 13,118 program
steps with these fixtures. They do not exhaust arbitrary bit orders or model
marginal cells, BUSY/WEL, transport loss during a physical mutation or power
removal. The 40 exact-size inner fixtures include both noncanonical directory
cases from #152 with valid inner and outer CRCs. The two wrong-file-size cases
are tested by the image layer, not padded or truncated into bank records.
