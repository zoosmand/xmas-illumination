# Scenario upload protocol version 1

## Purpose and boundaries

This protocol carries EEPROM images, verified backups, commands, and status over
a future byte-stream transport. Version 1 is transport-independent, but its
first intended transport is a 3.3 V STM32 UART.

This document does **not** assign UART pins, configure a peripheral, integrate
`ScenarioUpdater` into production firmware, or authorize an EEPROM write. Those
steps require separate hardware confirmation and explicit maintainer approval.

All multibyte integers are unsigned little-endian values. Reserved values must
be sent as zero and ignored when received.

## Frame format

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Magic: ASCII `XMUP` (`58 4D 55 50`) |
| 4 | 1 | Protocol version: `1` |
| 5 | 1 | Frame type |
| 6 | 1 | Sequence number |
| 7 | 2 | Payload length, `0..512` |
| 9 | N | Payload |
| 9+N | 4 | CRC-32/ISO-HDLC |

The CRC covers the version, type, sequence, both payload-length bytes, and the
payload. It does not cover the four magic bytes. Parameters are polynomial
`0x04C11DB7`, reflected input/output, initial value `0xFFFFFFFF`, and final XOR
`0xFFFFFFFF`; the reflected implementation polynomial is `0xEDB88320`. The CRC
is serialized least-significant byte first.

The maximum complete frame is 525 bytes. A parser must reject a declared length
greater than 512 before buffering payload bytes.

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
request to be outstanding.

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
| `0x03` | `STAGE_IMAGE` | exactly 512 bytes | Validate and retain a proposed image, then start read-only backup |
| `0x04` | `CONFIRM_BACKUP` | backup CRC, 4 bytes | Confirm the host durably saved the delivered backup and authorize `ScenarioUpdater_Continue()` |
| `0x05` | `GET_STATUS` | empty | Query upload/update progress |
| `0x06` | `ABORT` | empty | Abandon an operation only while no EEPROM write has begun |

### Responses and events

| Value | Name | Payload | Meaning |
|---:|---|---|---|
| `0x81` | `INFO` | capability record | Response to `GET_INFO` |
| `0x82` | `IMAGE` | exactly 512 bytes | Raw image response to `READ_IMAGE` |
| `0x83` | `BACKUP_READY` | exactly 512 bytes | Exact verified pre-update EEPROM backup |
| `0x84` | `UPDATE_STATUS` | status record | Response to `GET_STATUS` or progress notification |
| `0x85` | `ACK` | acknowledged request type, 1 byte | Accepted command with no larger immediate response |
| `0xFF` | `ERROR` | error code and request type, 2 bytes | Valid frame rejected by command/state validation |

The version-1 `INFO` payload is eight bytes:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | Protocol version (`1`) |
| 1 | 1 | Capability flags; bit 0 means backup-gated update supported |
| 2 | 2 | Maximum payload (`512`) |
| 4 | 2 | EEPROM image size (`512`) |
| 6 | 2 | Reserved, zero |

The version-1 `UPDATE_STATUS` payload is eight bytes:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | Command-layer state |
| 1 | 1 | `ScenarioUpdaterStatus_TypeDef` value, or zero when inactive |
| 2 | 1 | `StorageStatus_TypeDef` value, or zero when inactive |
| 3 | 1 | `ScenarioImageStatus_TypeDef` value, or zero when inactive |
| 4 | 2 | Current updater address/progress |
| 6 | 2 | Reserved, zero |

Specific command-layer state and error-code numeric assignments will be frozen
with the command processor, before any UART integration.

## Safe update workflow

The command layer must enforce this ordering:

1. Receive `STAGE_IMAGE` and require exactly 512 payload bytes.
2. Validate the full image before storage access.
3. Stop scenario execution and prevent stale cache activation.
4. Initialize `ScenarioUpdater`; it reads and verifies the old EEPROM image.
5. At `BACKUP_READY`, send that exact 512-byte backup in `BACKUP_READY`.
6. The host atomically saves the backup and computes its CRC-32/ISO-HDLC over
   all 512 bytes.
7. The host sends `CONFIRM_BACKUP` containing that four-byte CRC.
8. The device compares the confirmation with the retained backup. Only an exact
   match may call `ScenarioUpdater_Continue()`.
9. Process the updater cooperatively through invalidation, writing, staged
   verification, marker-last commit, and committed verification.
10. Restart `ScenarioLoader`, wait for `SCENARIO_LOADER_STATUS_VALID`, and only
    then pass the new cache to `ScenarioPlayer`.

No frame, timeout, reset, or reconnection may implicitly perform step 8.
`ABORT` is accepted during receive, validation, backup, or `BACKUP_READY`. At
`BACKUP_READY`, abandoning is safe without cleanup because no EEPROM byte has
changed. Once `ScenarioUpdater_Continue()` succeeds, `ABORT` must be rejected;
the bounded updater must be allowed to finish or fail safely.

`READ_IMAGE` is diagnostic and does not replace the updater's internally
verified backup. A backup from an earlier session must never authorize a later
update.

## Parser and transport responsibilities

`UploadProtocolParser_Consume()` accepts exactly one byte per call and performs
bounded work. It uses fixed storage for one maximum payload. It reports complete
frames and CRC, version, or length failures, then returns to magic search.
Noise and malformed frames cannot write beyond the payload buffer.

The transport integration remains responsible for:

- confirmed UART pins and 3.3 V electrical levels;
- RX buffering and overrun reporting;
- a bounded inter-byte timeout followed by `UploadProtocolParser_Init()`;
- TX backpressure and partial transmission;
- watchdog servicing and measured peripheral-operation bounds;
- explicit local/operator authorization policy;
- command-layer state, duplicate handling, and response generation.

A parser timeout resets only frame assembly. It must not continue an update,
confirm a backup, or alter EEPROM state.

## Verification

`Tests/test_upload_protocol.c` covers the known vector, zero and 512-byte
payloads, arbitrary byte fragmentation, back-to-back frames, sequence values,
noise and overlapping magic, CRC rejection, version rejection, oversized length
rejection before payload buffering, deterministic recovery, encoder argument
bounds, and 2,000 deterministic randomized round trips across all payload
lengths.
