# Scenario upload protocol version 1

## Purpose and boundaries

XMUP uses version-1 framing over 3.3 V USART1. The RET6 control-only profile
implements GET_INFO, GET_STATUS and NEXT_SCENARIO. It has no storage callbacks
or upload session. GET_STATUS reports idle (16 zero bytes); STAGE_IMAGE and
CONFIRM_BACKUP return UPDATE_DISABLED (10). READ_IMAGE, ABORT, GET_BACKUP
and unknown types return UNSUPPORTED_TYPE (1). The backup and update flows
below describe the original v0.0.1 profile, not the current RET6 build.
The [optional RET6 NOR update profile](nor-upload.md) reuses the same frames
with a verified logical backup and a different installation sequence.

The target pin assignment is confirmed separately in `hardware.md` as USART1
PA9/PA10 with 3.3 V logic. This document does **not** configure that peripheral,
integrate `ScenarioUpdater` into production firmware, or authorize an EEPROM
write. Those steps require separate implementation and explicit maintainer
approval.

All multibyte integers are unsigned little-endian values. Reserved values must
be sent as zero and ignored when received.

## Frame format

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Magic: ASCII `XMUP` (`58 4D 55 50`) |
| 4 | 1 | Protocol version: `1` |
| 5 | 1 | Frame type |
| 6 | 1 | Sequence number |
| 7 | 2 | Payload length, `0..520` |
| 9 | N | Payload |
| 9+N | 4 | CRC-32/ISO-HDLC |

The CRC covers the version, type, sequence, both payload-length bytes, and the
payload. It does not cover the four magic bytes. Parameters are polynomial
`0x04C11DB7`, reflected input/output, initial value `0xFFFFFFFF`, and final XOR
`0xFFFFFFFF`; the reflected implementation polynomial is `0xEDB88320`. The CRC
is serialized least-significant byte first.

The maximum complete frame is 533 bytes. A parser must reject a declared length
greater than 520 before buffering payload bytes. The eight bytes above the
512-byte image size carry a host attempt nonce or device session token.

### Known vector

A `STAGE_IMAGE`-type frame with sequence `0x7A` and payload `abc` is:

```text
58 4D 55 50 01 03 7A 03 00 61 62 63 CD 09 1C BF
```

The CRC is `0xBF1C09CD`.

## Sequencing and responses

The host chooses an eight-bit sequence number. Every direct response copies the
request sequence. Sequence numbers may wrap and are correlation values, not
persistent transaction identifiers. The host must allow only one state-changing
request to be outstanding. `STAGE_IMAGE` has a delayed direct response:
`BACKUP_READY` or `ERROR` carries the `STAGE_IMAGE` sequence and no earlier
`ACK` is sent. A `BACKUP_READY` retransmitted for `GET_BACKUP` instead carries
the `GET_BACKUP` sequence.

Malformed frames receive no response because their type and sequence are not
trusted. A valid but unsupported or state-inappropriate request receives
`ERROR`. A duplicate state-changing request is not implicitly replayed; the
host must query status after a lost response before deciding what to send next.

## Frame types

### Requests

| Value | Name | Payload | Meaning |
|---:|---|---|---|
| `0x01` | `GET_INFO` | empty | Query protocol and device capabilities |
| `0x02` | `READ_IMAGE` | empty | Request the current raw 512-byte EEPROM image |
| `0x03` | `STAGE_IMAGE` | 8-byte host nonce + 512-byte image | Validate a proposed image, issue a device session token, then start the no-write backup phase |
| `0x04` | `CONFIRM_BACKUP` | device token + backup CRC, 12 bytes | Confirm the host durably saved the delivered backup and authorize `ScenarioUpdater_Continue()` |
| `0x05` | `GET_STATUS` | empty | Query upload/update progress |
| `0x06` | `ABORT` | empty | Abandon a pre-write operation or acknowledge/reset a terminal state |
| `0x07` | `GET_BACKUP` | empty | Re-fetch the retained backup; valid only at `BACKUP_READY` |
| `0x08` | `NEXT_SCENARIO` | empty | One button-equivalent event on devices advertising capability bit 1 |

On RET6, NEXT advances to the next stored scenario through black, wrapping
to index zero, including after END. With no valid image it pauses the
fallback at black or resumes it. Discovery rejects NEXT with INVALID_STATE.
ACK payload `08` means acceptance, not completion.
Nonempty payloads return INVALID_LENGTH (2); transitions, recovery and
unavailable output return INVALID_STATE (3). There is no automatic retry
or persistence. A lost ACK leaves the result unknown; inspect playback.
When updates are integrated, gate selection on normal lifecycle ownership.

### Responses and events

| Value | Name | Payload | Meaning |
|---:|---|---|---|
| `0x81` | `INFO` | capability record | Response to `GET_INFO` |
| `0x82` | `IMAGE` | exactly 512 bytes | Raw image response to `READ_IMAGE` |
| `0x83` | `BACKUP_READY` | device token + 512-byte backup | Exact verified pre-update EEPROM backup and current device session token |
| `0x84` | `UPDATE_STATUS` | status record | Response to `GET_STATUS` or progress notification |
| `0x85` | `ACK` | acknowledged request type, 1 byte | Accepted command with no larger immediate response |
| `0xFF` | `ERROR` | error code and request type, 2 bytes | Valid frame rejected by command/state validation |

The [host-only show transfer model](show-transfer.md) reserves capability
bit 3 and separate requests 20–23 and replies A0–A3 (hex). Its optional
[installation extension](show-install.md) adds bit 4 and requests 24–26,
replies A4–A6. No firmware profile advertises either or changes the legacy
image size. [Read-only show control](show-control.md) uses bit 5, requests
30–32 and report B2 (hex), independently of transfer and installation.
The library build reports `0x22` after probe and player attachment, otherwise
`0x02`. Bit 5 does not imply any committed shows.

The version-1 `INFO` payload is eight bytes:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | Protocol version (`1`) |
| 1 | 1 | Capability flags: bit 0 backup-gated update, bit 1 scenario selection, bit 2 [NOR recovery](nor-repair.md#xmup-exchange). Default RET6 reports `0x02`; eligible update/provision report `0x03`, recovery `0x07`. See the recovery exchange for requests `70–72` and replies `F0–F1` (hex). |
| 2 | 2 | Maximum payload (`520`) |
| 4 | 2 | Version-1 logical image size (`512`), not a storage capability |
| 6 | 2 | Reserved, zero |

The version-1 `UPDATE_STATUS` payload is 16 bytes:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | Command-layer state |
| 1 | 1 | `ScenarioUpdaterStatus_TypeDef` value, or zero when inactive |
| 2 | 1 | `StorageStatus_TypeDef` value, or zero when inactive |
| 3 | 1 | `ScenarioImageStatus_TypeDef` value, or zero when inactive |
| 4 | 2 | Current updater address/progress |
| 6 | 2 | Reserved, zero |
| 8 | 8 | Current device session token, or zero when no session exists |

Command-layer state values are:

| Value | State |
|---:|---|
| `0` | idle |
| `1` | reading image |
| `2` | backing up |
| `3` | backup ready |
| `4` | updating |
| `5` | complete |
| `6` | error |

`ERROR` payload codes are:

| Value | Error |
|---:|---|
| `1` | unsupported type |
| `2` | invalid payload length |
| `3` | request invalid in the current state |
| `4` | invalid scenario image |
| `5` | invalid all-zero host attempt nonce |
| `6` | confirmation token does not match the current session |
| `7` | backup CRC mismatch |
| `8` | storage failure |
| `9` | command-processor configuration failure |
| `10` | EEPROM updates disabled by the integration |

## Update session binding

The host generates a fresh unpredictable eight-byte attempt nonce for every
`STAGE_IMAGE`; the standard host tool shall use `secrets.token_bytes(8)`. The
device rejects an all-zero value, but host nonce history is not the write gate.

After validating the staged image, the device increments a caller-seeded 64-bit
counter and replaces the retained prefix with that nonzero little-endian device
session token. It echoes the token in `BACKUP_READY` and `UPDATE_STATUS`, and accepts
`CONFIRM_BACKUP` only when it echoes the current token. A delayed duplicate
`STAGE_IMAGE` receives a new token, so a delayed confirmation from the earlier
session cannot authorize it even when the EEPROM backup CRC is unchanged.

The counter is monotonic for one command-processor lifetime. Production may
initialize the processor with seed zero, retain the first CRC-valid frame,
sample first-frame timing, install a nonzero seed with
`UploadCommand_SetSessionSeed()`, and only then handle that frame. Reseeding is
permanently disabled after the first token is issued. Production reserves the
seed's low 32 bits for within-epoch sessions
and places a mixed, boot/transport-varying `epochTag` in the high 32 bits; this
keeps token ranges disjoint for up to 2^32 sessions when tags differ. Nearby
low-valued seeds are unsafe because their incremented ranges overlap. Reset
discards the session, and the transport integration must also flush RX state and
require a new host handshake before accepting commands. Seed zero is reserved
for deterministic tests. Device identity may diversify tags but is not boot
entropy. Full selection guidance is in `upload-command.md`. The token is a
stale-frame binding value, not an authentication credential. `GET_STATUS`
intentionally exposes it; physical access and explicit operator authorization
remain separate requirements.

## Safe update workflow

The command layer must enforce this ordering:

1. Receive `STAGE_IMAGE` and require a nonzero eight-byte host attempt nonce
   followed by exactly 512 image bytes.
2. Validate the full image before storage access, then issue and retain a new
   device session token.
3. Stop scenario execution and prevent stale cache activation.
4. Initialize `ScenarioUpdater`; it reads and verifies the old EEPROM image.
5. At `BACKUP_READY`, send the device token and exact 512-byte backup in the delayed
   response carrying the original `STAGE_IMAGE` sequence.
6. If that response is lost or corrupt, accept `GET_BACKUP` only while paused at
   `BACKUP_READY` and resend the same token and retained backup with the new
   request sequence.
7. The host verifies the token, atomically saves the backup, and computes its
   CRC-32/ISO-HDLC over only the 512 backup bytes.
8. The host sends `CONFIRM_BACKUP` containing the eight-byte device token followed by
   the four-byte backup CRC.
9. The device compares both values with the current retained session and backup.
   Only an exact match may call `ScenarioUpdater_Continue()`.
10. Process the updater cooperatively through invalidation, writing, staged
    verification, marker-last commit, and committed verification.
11. Restart `ScenarioLoader`, wait for `SCENARIO_LOADER_STATUS_VALID`, and only
    then pass the new cache to `ScenarioPlayer`.

No frame, timeout, reset, or reconnection may implicitly perform step 9.
`ABORT` is accepted during receive, validation, backup, or `BACKUP_READY`. At
`BACKUP_READY`, abandoning is safe without cleanup because no EEPROM byte has
changed. Once `ScenarioUpdater_Continue()` succeeds, `ABORT` must be rejected
while the updater is nonterminal; the bounded updater must be allowed to finish
or fail safely. `COMPLETE` and terminal `ERROR` accept `ABORT` as an
acknowledgement that clears session state and returns the processor to `IDLE`.

`READ_IMAGE` is diagnostic and does not replace the updater's internally
verified backup. A backup or confirmation carrying an earlier device token must
never authorize a later update.

## Parser and transport responsibilities

`UploadProtocolParser_Consume()` accepts exactly one byte per call and performs
bounded work. It uses fixed storage for one maximum payload. A complete valid
frame is latched: its fields and payload remain immutable until
`UploadProtocolParser_Release()` is called. Calls made while latched return
`UPLOAD_PROTOCOL_PARSE_FRAME_PENDING` and do not consume the supplied byte. The
UART integration must therefore stop feeding the parser, retain bytes in a
bounded RX queue, or report RX overrun until the main loop processes and
releases the frame. It must never silently discard a FRAME_PENDING result.

CRC, version, and length failures return the parser to magic search. Noise and
malformed frames cannot write beyond the payload buffer.

The transport integration remains responsible for:

- confirmed UART pins and 3.3 V electrical levels;
- RX buffering and overrun reporting;
- a 20 ms inter-byte timeout while a frame is incomplete, followed by
  `UploadProtocolParser_Init()`;
- TX backpressure and partial transmission;
- watchdog servicing and measured peripheral-operation bounds;
- explicit local/operator authorization policy;
- command-layer state, duplicate handling, and response generation.

At the intended baud rates of 9,600 baud or faster, 20 ms is more than 19 byte
times and comfortably exceeds normal byte spacing while remaining short enough
to recover from false magic or truncation. After a timeout or malformed-frame
report, the host must leave the line quiet for at least 25 ms before retrying so
the device has deterministically returned to magic search.

A parser timeout resets only incomplete frame assembly. It must not release an
already completed frame, continue an update, confirm a backup, or alter EEPROM
state.

## Verification

`Tests/test_upload_protocol.c` covers the known vector, zero and 520-byte
payloads, arbitrary byte fragmentation, explicit frame latching and release,
back-to-back frames, sequence values, noise and overlapping magic, CRC
rejection, version rejection, oversized length rejection before payload
buffering, deterministic recovery, encoder argument bounds, and 2,000
deterministic randomized round trips across all payload lengths.
