# Recovering an interrupted NOR commit (host experiment, #131)

**Simulator only.** No production profile or uploader CLI supports these
commands. The experiment addresses the failure reproduced in [#130](https://github.com/zoosmand/xmas-illumination/issues/130):
playback survives an interrupted commit, but [normal uploads](nor-upload.md)
correctly refuse the noncanonical pair. Recovery discards the incomplete
replacement, never finishes its commit. A later upload is a separate operation
with a new logical backup and confirmation.

## Which records qualify?

The caller names the sector to **erase**, not the one to retain. The loader
must have an unambiguous active slot opposite the requested target. Two full
[sector](nor-slot-format.md) reads must show:

- A committed, valid 20-pixel active record matching all 512 cached bytes.
- A target with a valid header, generation exactly active + 1 modulo 2³²,
  valid complete 20-pixel image and erased reserved bytes. The active sector's
  reserved bytes must also be erased.
- A target marker **not equal** to `DONE` but consistent with programming it
  from erased bytes: `(observed & intended) == intended` for each byte. This
  includes an all-FF marker. Validation uses a separate constant marker to
  check the would-be record; it never alters the snapshot or loader choice.

This test recognizes a byte pattern, not the cause of the interruption.
Reject two committed records, ambiguity, fallback, erased targets, malformed
headers, damaged images, unexpected padding and unrelated data. A cut during
erase, header or payload programming may leave media outside this policy;
there is **no** automatic repair or general-purpose sector erase.

### Operator decision after an interruption

Start with read-only evidence. Preserve both full sectors, the loaded image
and the last transaction log before deciding what happened. Do not retry an
uncertain erase or confirmation.

| Observed state | Action |
|---|---|
| Two valid records, unambiguous | Use normal generation selection. A completed commit is not a repair candidate. |
| Valid active, completely erased peer | No repair needed. A separately authorized new replacement can use the normal path. |
| Valid active, complete next image, missing or torn marker | Only this case can enter the host experiment below. |
| Partial erase (possibly still marked DONE), incomplete header or payload, invalid CRC, unexpected bytes or ambiguous selection | Stop. Preserve evidence and escalate for a separately reviewed, explicitly authorized offline recovery procedure. |

A backup does not establish that unknown data belongs to this format. Widening
eligibility would also invalidate the lossless encoding below. No installed
firmware can run this experiment; do not deliberately interrupt the board on
the assumption that this procedure will restore it.

## Experimental XMUP exchange

Only the file-backed `nor_upload_sim` build defines `NOR_REPAIR_SIM`.
Requests use the existing XMUP framing and one outstanding request. The
following type values are local to the experiment. `slot` is ASCII `A` or
`B`; `id` is the eight-byte device session token followed by `slot`.

| Request | Payload | Success response |
|---|---|---|
| `70` BEGIN | nonzero 8-byte host nonce, slot | `F0` READY: id (9 bytes) |
| `71` READ | id, one-byte page number | `F1` PAGE: id, number, 256 raw bytes |
| `72` CONFIRM | id, little-endian CRC32 of all 4,096 bytes | `85` ACK: `72` |

Types are hexadecimal. BEGIN shares the session counter and exclusion rules
with normal uploads. It scans without stopping playback. Request pages 0–15
in order exactly once. An incomplete export cannot be confirmed. A missing
page response requires abort or expiry and a new export, not a skipped page.
`GET_BACKUP` and ordinary `CONFIRM_BACKUP` cannot act on a recovery session.
Use `GET_STATUS` to check state and token. The 60 s unconfirmed deadline runs
from READY, not from the last page. `ABORT` before confirmation or expiry
invalidates the session without writing.

`Tests/nor_repair_client.py` separates export from confirmation. Export
validates every response, publishes the raw sector with `_atomic_create()`
(no overwrite, file and directory synchronization) and rereads it. Retain the
slot, backup path and SHA-256 with the evidence. Confirmation separately
requires the intended erase slot and an independently checked SHA-256. It
rereads the file and checks the live session before sending once. The device
can check export, token, target and CRC, not host durability or human consent.
The token and CRC are not authentication.

## Execution and failures

1. ACK means accepted, **not** erased. The normal owner stops the player,
   completes black and holds it for 100 ms within the existing 5 s entry bound.
   No storage work occurs during stopping. Confirmed work survives host loss.
2. Repeat identification, FV status checks and both complete reads under
   exclusive ownership. Require a byte-for-byte match to the initial snapshot.
   Each scan has a 15 s deadline, individual reads 100 ms. Reject unexpected
   protection, suspend or WEL. No command changes protection.
3. Derive the opposite-slot grant from the retained loader choice. Use the
   [writer](nor-writer.md) for one aligned erase and full erased readback.
   There is no page program, provisioning grant or second erase attempt.
4. Run the normal full audit, require an erased peer and unchanged active
   header and image. Reload through the read-only loader. COMPLETE requires
   selection of the original slot with the exact original bytes. Clear the
   terminal state with ABORT, then check `READ_IMAGE` before a new upload.
5. Never resend an uncertain confirmation. Inspect status and media. Failed
   writer operations use bounded idle recovery and rescan, never replay. A
   failed update inhibits further writes for that boot. Failed idle recovery
   leaves the owner locked and the strip dark. A lost ACK is not evidence that
   the erase failed.

## Reproduction and limits

```sh
make build/Tests/nor_upload_sim
python3 -B Tests/test_nor_repair_pty.py
```

`make test` includes these disposable PTY cases. They cover both directions,
rollover, refusal, changed media, lost responses, disconnection, failed erase
verification, lockout, reboot and subsequent ordinary replacement. They do not
simulate physical brownout, retention, actual timing or a physically attached
serial device.

## Compact snapshot and RET6 integration design (#134)

The simulator still reads all 8,192 bytes at capture and again before erase.
It no longer allocates two sector-sized snapshots. Only the following bytes
can vary in an eligible record:

| Sector offset | Bytes | Retained representation |
|---|---:|---|
| 0–23 | 24 | Exact header |
| 24–255 | 232 | Require FF on both passes |
| 256–767 | 512 | Entire image including bytes beyond the inner length |
| 768–771 | 4 | Exact marker, including partially cleared bits |
| 772–4095 | 3,324 | Require FF on both passes |

The application task owns this state exclusively. During repair the ordinary
upload buffers are idle: `staged` holds the retained image for comparison
after reload and the 512 bytes after the token in `backup` hold the peer.
Neither aliases the immutable loader cache. No ordinary backup or installation
command can use these buffers until the repair session ends. The two headers
and markers cost 56 bytes total, plus pointers, CRC and control state. The
266-byte page reply and the final audit remain separately allocated.

Compute the peer CRC over the **raw** 32-byte reads, not the reconstructed
export. Each request reconstructs only one 256-byte page. A reserved byte
may be synthesized as FF only because the first pass checked it; the second
pass checks it again. Compare every variable byte directly before erase.
The CRC binds confirmation to the export, never substitutes for comparison.
The design assumes a single writer; sequential reads cannot detect another
writer changing bytes already checked.

On the same arm64 macOS host with the default host compiler and flags,
`size -m build/Tests/nor_upload_sim` reported 21,117 → 13,005 bytes in
`__bss` (8,112 bytes saved). This includes the simulated chip. It is not
a target RAM measurement. The ARM exclusion guard remains in effect.

### Gates before any device enablement

1. **Build and protocol.** Keep all existing profiles disabled for repair.
   Review a separate opt-in profile, capability negotiation and client
   refusal on unsupported firmware. Reject unavailable boot seeds, exhausted
   counters, stale sessions and cross-command confirmations. Verify the
   board service copies borrowed replies before reuse and continues servicing
   confirmed work during TX stalls or disconnection.
2. **Independent SPI policy.** Give the board adapter an explicit repair
   operation and retained choice, not just the shared UPDATING phase. During
   repair deny provisioning and every page program. Permit WREN and one
   aligned erase only after exact recheck, only opposite the retained A/B
   loader choice. Consume the erase permission on submission, not ACK;
   preserve frame identity across pending passes. Allow only the necessary
   reads and bounded latch cleanup after uncertainty. Exercise invalid opcodes,
   target changes, replays and timeouts with fake registers before deployment.
3. **Resources and timing.** Inspect the linked map, stack usage and measured
   task/MSP margins. Each 4 KiB export has 16 replies of 279 wire bytes each
   (about 24.2 ms per reply at 115200 8N1), so use progress-based TX deadlines.
   Bound the scans and stopped-black entry separately. Measure validation,
   page reconstruction and UART service under DMA load, including the 30 µs
   refill deadline and watchdog progress. Test the actual adapter, not only
   the accelerated simulator.
4. **Qualification.** Require independent review, complete verified backups
   and operation-specific authorization for MCU installation, physical NOR
   operations and any interruption or restoration test. Plan a recovery path
   for excluded states first. No hardware operation is authorized here.
