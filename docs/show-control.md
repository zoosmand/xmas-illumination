# Read-only RET6 show control (#165)

`make NOR_PROFILE=library` builds `build/library/` with the boot loader,
[bank reader](show-bank-format.md), two 4 KiB image buffers and volatile
[playback](NOR_SHOW_LIBRARY.md#portable-playback-model-157). It does not
link a writer, staging, installation, repair or heap. `make` still builds
the smaller v1-only default. Neither command accesses hardware.

[Controlled first use](show-provision.md) is a different, opt-in build;
it does not extend the permissions or capabilities of this one.

## Approved read-only map

After [two matching full NOR captures](https://github.com/zoosmand/xmas-illumination/issues/165#issuecomment-7866470199),
the maintainer [approved](https://github.com/zoosmand/xmas-illumination/issues/165#issuecomment-7866953032)
**0x780000–0x79FFFF inclusive** for reads only on the inventoried board.
All 32 sectors read FF. No library shows are expected on that snapshot.
This is not permission to install firmware, provision, erase or program.

[ShowMap_GetReadAddress](../Core/Src/show_map.c) maps logical IDs 1–8.
For show `n`, bank A begins at `0x780000 + (n - 1) * 0x4000`; B starts
`0x2000` later. Each bank contains one image sector and one metadata sector.
The first read is at `0x780000` for 1A offset zero; the last possible
32-byte read starts at `0x79FFE0` for 8B offset `0x1FE0`. These are
bounds, not a boot scan. No command supplies a physical address.

## Ownership and failure policy

- Boot scans only the legacy slots. Require the existing successful SR1/JEDEC
  probe, a reviewed sector-aligned contiguous 128 KiB extent below scratch
  and A/B, and a stable player before transferring control to the library.
  The logical order is 1A, 1B, …, 8A, 8B. A single immutable view is valid
  only because this profile has no writer, maintenance owner or media swap.
- The application task services output, playback and XMUP while scanning.
  Each read advances the existing SPI byte engine once per pass. A pending
  32-byte chunk is not fed twice. A 100 ms frame deadline, SPI error or scan
  cancellation releases CS and rejects the observation. No automatic retry
  or selection of the readable peer on an I/O failure. A structurally bad
  bank in a fully read pair is different: normal pair classification applies.
- While boot is active outside a switch, a DMA error cancels any scan and
  restarts v1 through black. Reject Next if the error count changed before
  dispatch. A failed switch or v2 output error latches FAULT until reset;
  the last started record is not proof of current output. A storage rejection
  does not stop pinned playback. Next and return to boot need no bank read.

## XMUP v1 extension

Require a fresh [INFO](upload-protocol.md) with bit 5 (`20` hex) before use.
Bit 1 remains Next. No update, transfer or installation bits. Legacy STATUS
still describes the updater. Use one controller and one outstanding request;
there is no persistent session, event history or exactly-once replay. After
an uncertain ACK, poll status rather than repeating Next. All numbers below
are unsigned, multibyte fields little-endian. Command codes are hexadecimal.

| Request | Payload | Success |
|---|---|---|
| `30` LIST | show 1–8 | `85` ACK echoing request type |
| `31` SELECT | show 1–8, entry 0–15; or `00 00` for boot | `85` ACK echoing request type |
| `32` STATUS | empty | `B2` report, 43 bytes |

ACK means accepted, not started. Poll until LISTED, STARTED, PAUSED,
REJECTED or FAULT. Invalid length, state and unsupported requests use the
existing ERROR format. Overlapping work is rejected. Reset returns to boot.

| Report offset | Meaning |
|---|---|
| 0 | 0 idle, 1 scanning, 2 verifying, 3 switching, 4 listed, 5 rejected, 6 started, 7 paused, 8 fault |
| 1 | Requested show (last pair examined, not necessarily active) |
| 2 | 0 unresolved, 1 empty, 2 no valid bank, 3 A, 4 B, 5 ambiguous A for playback only |
| 3 | Last started entry, zero-based |
| 4, 17 | A and B records, 13 bytes each |
| 30 | Last started record, 13 bytes; first byte is show ID instead of bank state, zero for boot |

Record: state u8, side u8 (A=0, B=1), count u8, packed length u16,
generation u32, full image-sector CRC32 u32. States 0–5 are unknown, blank,
orphan, invalid, incomplete and committed. Treat incomplete observations as
provisional until the pair finishes. Ignore metadata for unknown, blank,
orphan, invalid and boot. STARTED means VM start, not frame delivery.

## Qualification boundary

`make test` runs the real control, SPI and player code with synthetic banks,
fake registers, retained pixels and serial polling. The test checks all
4,096 chunk addresses and lists eight blank pairs through the production map.
`make NOR_PROFILE=library check-firmware` checks the linked image.
[Physical qualification](https://github.com/zoosmand/xmas-illumination/issues/165#issuecomment-7867621241)
on the inventoried board confirmed A4 boot, all eight blank pairs, rejection
of empty show 8 and continued frame submissions. The full post-test NOR
capture matched both backups. Stack samples, queue observations and polling
latencies apply only to that workload.

No valid v2 bank was present. Successful v2 handoff, black hold and fault
recovery remain unverified on hardware. Frame timestamps are not a visual
check or proof of the 30 µs DMA refill deadline. SPI and electrical timing
measurements need separate instrumentation and approval.
