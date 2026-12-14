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

The host model retains two static 4 KiB snapshots and a 266-byte page reply
in addition to audit state. Do not copy this budget into the MCU by default.
Before any target integration, independently review memory, CRC work per
service pass, protocol negotiation, stale sessions, board-level opcode and
address restrictions, maintenance timing and physical recovery evidence.
The experiment assumes one storage owner; sequential reads cannot detect
another writer changing already sampled bytes. No physical interruption,
erase, program or firmware installation is authorized here.
