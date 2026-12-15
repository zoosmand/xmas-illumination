# Recovering an interrupted NOR commit (RET6, #137)

**Opt-in, not hardware-qualified.** Only `make NOR_PROFILE=recovery`
includes the device path. It supports ordinary replacement but never first
provisioning. Default, update and provision images do not expose repair.
This addresses the failure reproduced in [#130](https://github.com/zoosmand/xmas-illumination/issues/130):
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
| Valid active, complete next image, missing or torn marker | Only this case can enter the recovery exchange below. |
| Partial erase (possibly still marked DONE), incomplete header or payload, invalid CRC, unexpected bytes or ambiguous selection | Stop. Preserve evidence and escalate for a separately reviewed, explicitly authorized offline recovery procedure. |

A backup does not establish that unknown data belongs to this format. Widening
eligibility would also invalidate the lossless encoding below. The #137 board now runs the
recovery profile, but only boot, playback and read-only communication have
been checked on hardware. See the [qualification and restoration plan](nor-recovery-qualification.md)
before proposing any interruption. Recovery does not restore the discarded slot.

## Host workflow

The dedicated standard-library client `tools/scenario_recovery.py` uses the
existing uploader transport (115200 8N1). It does not change ordinary upload
behavior. Require an exclusive connection, completed discovery and an idle
updater. The following examples name **B as the sector to discard**, not
the one to retain. Substitute the actual verified inactive slot and port.
These are not instructions to operate on an unqualified board.

1. Preserve independent raw captures of both sectors. Check device identity,
   protection, the active image and the target. An inspection only exports a
   qualifying inactive sector, not arbitrary media:

   ```sh
   python3 tools/scenario_recovery.py --port "$PORT" inspect --slot B --backup inspected-B.bin
   ```

   It prints SHA-256 values for the active image and inactive sector, then
   aborts the unconfirmed session. Compare them with the independent evidence.
2. **Only after explicit operation-specific authorization**, use a new file
   and the independently verified SHA-256 of all 4,096 target bytes:

   ```sh
   python3 tools/scenario_recovery.py --port "$PORT" recover --slot B \
       --backup confirmed-B.bin --expected-sha256 "$EXPECTED_B_SHA256" --authorize-erase
   ```

   This starts a fresh session and exports again. A digest mismatch cancels
   before confirmation. No command retries a lost confirmation. The client
   polls for the matching COMPLETE for up to 120 s, clears it and compares the
   active image. An error after sending CONFIRM requires status inspection
   and independent readback, not a second invocation. For pre-confirmation
   disconnection or file errors, wait for expiry or explicitly abort the
   known unconfirmed session. An ERROR may require explicit acknowledgment;
   LOCKED cannot be cleared with ABORT.

## XMUP exchange

The recovery profile and file-backed simulator define `NOR_REPAIR_PROFILE`.
INFO flag bit 2 (`04`) advertises support when a valid active image and
session capacity are available. It does **not** certify the peer. The client
requires this bit and XMUP v1 dimensions before BEGIN. The board remains
control-only if attachment or boot timing fails. Requests use the existing
XMUP framing and one outstanding request. `slot` is ASCII `A` or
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

`tools/scenario_recovery.py` separates export from confirmation. Export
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

The repair module reads all 8,192 bytes at capture and again before erase.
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
a target RAM measurement.

The #137 RET6 recovery build uses 24,272 bytes Flash and 8,888 bytes static
SRAM (2,852 and 504 bytes more than replacement-only). Static SRAM includes
the task stacks, not the separate 1 KiB MSP reservation. The largest compiler
stack estimate in `nor_repair.c` is 40 bytes for `norRepair_Eligible`; this
is a single frame, not a call-chain bound or a measured high-water mark.

## RET6 enforcement and qualification

- `App/Src/nor_repair.c` owns the bounded scans and invokes the existing
  writer. `NorUpload` retains playback, session, timeout and reload ownership.
  The SPI adapter sees the repair token from BEGIN until cancellation,
  expiry or terminal acknowledgment. Programming is forbidden throughout
  repair. During UPDATING, only the writer erase step exposes a nonzero
  rechecked target. The adapter compares it with the loader's opposite slot.
- The adapter accepts one WREN per repair session. It independently observes
  SR1 WEL set with BUSY/BP clear and consumes the matching aligned erase
  permission on submission, not completion. An abort or SPI reset drops the
  pending permission without resetting the consumed session. WRDI is only
  allowed during bounded writer cleanup. It checks pending frame ownership,
  session, unsent command/address bytes and mutation eligibility while CS is
  asserted. Ordinary replacement uses its own existing policy.
- Each of 16 page replies occupies 279 wire bytes (about 24.2 ms at 115200
  8N1). The board copies each borrowed reply and applies a progress timeout,
  not a whole-frame timeout. `test_ret6_recovery` exercises both directions,
  stalled TX, WEL cleanup and later replacement through the board service.
  `test_spi1_recovery` exercises the adapter with hostile frames, address
  changes, stalls, latch failures and attempted replay.
- Before any physical qualification, review the linked map, task and MSP
  margins, boot seed, protocol and adapter tests. Measure validation, page
  reconstruction, DMA refill latency and USART service under load. Preserve
  independent backups and plan restoration for excluded states first.
  Installation, physical erase, program and interruption tests each require
  separate authorization. No hardware operation is authorized here.
