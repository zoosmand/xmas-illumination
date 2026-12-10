# Portable upload command processor

## Purpose

`App/Inc/upload_command.h` and `App/Src/upload_command.c` connect decoded
version-1 upload frames to bounded EEPROM reads and `ScenarioUpdater`. The module
contains no STM32 or UART dependency and is not linked into the normal firmware
because no production code references it.

This layer does not stop or restart `ScenarioPlayer`, manage the scenario cache,
or authorize target EEPROM access. A future integration must implement the
activation ordering in [`scenario-updating.md`](scenario-updating.md).

## Retained buffers

The caller provides two non-overlapping 520-byte buffers for the complete
command-processor lifetime:

- source frame: eight-byte prefix followed by the immutable 512-byte staged
  image;
- backup frame: the device-issued session token followed by the exact
  updater-verified backup.

A valid `STAGE_IMAGE` is copied into retained storage before the protocol parser
frame can be released. Its incoming eight-byte host attempt nonce must be
nonzero, but it is not the write authorization value. After image validation,
the processor increments its caller-seeded 64-bit session counter and replaces
the source prefix with that device-issued little-endian token. The same token is copied to
the backup frame and must be echoed by `CONFIRM_BACKUP`. A duplicated old stage
request therefore receives a new token, and its old confirmation cannot pass
the current gate. The updater receives only the 512-byte image portions.

The token prevents stale-frame authorization; it is deliberately not an
authentication mechanism. `GET_STATUS` exposes it so a reconnecting host can
identify the current session. `UploadCommand_Init()` accepts the initial counter
seed. A production integration must provide a value that varies for each boot or
transport epoch, flush transport RX state on reset, and require a new host
handshake before accepting commands. Unit tests and deterministic simulators may
use seed zero. The seed need not be cryptographically secret; it prevents stale
frames from a prior processor lifetime from reproducing the same early tokens.

Responses contain a pointer into one of these retained buffers or into a fixed
16-byte response buffer. The pointer remains valid until the next
`UploadCommand_Handle()` or `UploadCommand_Process()` call. The transport must
encode or copy the response before calling the command processor again.

## Cooperative behavior

`UploadCommand_Handle()` performs no storage operation. It handles immediate
information, status, backup retransmission, confirmation, abort, and error
responses. Accepted `READ_IMAGE` and `STAGE_IMAGE` requests intentionally have a
delayed direct response.

`UploadCommand_Process()` performs at most one storage callback per call:

- diagnostic image reads use chunks of at most 16 bytes;
- backup and update work delegates one call to `ScenarioUpdater_Process()`;
- calls made in idle or terminal states perform no storage operation.

Transient diagnostic read errors are retried with the configured attempt bound.
The updater retains its own bounded retry and verification rules.

## Backup gate

A staged image follows these command states:

1. `IDLE` — accept and validate host nonce + image without storage access,
   then issue a new device session token.
2. `BACKING_UP` — run only updater backup and backup verification phases.
3. `BACKUP_READY` — send device token + exact backup and wait without writing.
4. Confirm both the current device token and CRC-32/ISO-HDLC of the 512 backup
   bytes.
5. Call `ScenarioUpdater_Continue()` only after both values match.
6. `UPDATING` — run the marker-first, marker-last updater to a terminal state.
7. `COMPLETE` or `ERROR` — report a 16-byte status event using the original
   `STAGE_IMAGE` sequence.

`GET_BACKUP` is accepted only in `BACKUP_READY` and returns the same retained
520 bytes with the request sequence. A stale token, bad CRC, malformed payload,
or request in the wrong state produces `ERROR` and leaves the updater paused.

## Abort boundary

`ABORT` is accepted in `IDLE`, `READING_IMAGE`, `BACKING_UP`, and
`BACKUP_READY`. None of those states has crossed the update-write authorization
boundary. It clears the current token and returns to `IDLE`.

Once confirmation advances the updater to `UPDATING`, abort is rejected while
the updater is nonterminal. The caller must continue processing until
`COMPLETE` or `ERROR`; abandoning it could leave the completion marker invalid.
Both terminal states accept `ABORT`, which acknowledges the terminal result,
clears session state, and returns to `IDLE` so another read or update can begin.
The device session counter is not reset by this transition.

## Integration requirements

A production command layer must additionally:

- derive a boot/transport-epoch-varying 64-bit session seed without treating it
  as an authentication secret;
- retain RX bytes while a decoded frame is latched;
- copy a staged request before `UploadProtocolParser_Release()`;
- encode each response before the next command call;
- stop scenario execution before accepting a stage operation;
- export the backup and require explicit host/operator confirmation;
- keep processing after update writes begin;
- restart `ScenarioLoader`, wait for a valid image, and only then reactivate the
  player;
- keep watchdog and UART timing bounded;
- expose EEPROM writes only in the explicitly authorized upload mode.

## Verification

`Tests/test_upload_command.c` covers information/status responses, cooperative
raw reads, complete backup and update flow, exact backup retransmission, source
copy lifetime, stale token rejection, device-token renewal for a duplicated
host request, bad backup CRC rejection, no-write abort, in-progress abort
rejection, terminal-state reset, invalid images, zero nonce rejection, backup
verification/configuration error mapping, storage retry exhaustion, request
validation, configuration failure, operation size, page boundaries, and
completion data equality.
