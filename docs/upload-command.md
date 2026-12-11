# Portable upload command processor

## Purpose

`App/Inc/upload_command.h` and `App/Src/upload_command.c` connect decoded
version-1 upload frames to bounded EEPROM reads and `ScenarioUpdater`. The module
contains no STM32 or UART dependency. Normal firmware uses it through the
backup-gated USART1 upload service.

Initialization includes an explicit `updatesEnabled` capability. Activated
production passes `true`, so `INFO` sets capability bit 0 and a valid
`STAGE_IMAGE` may begin the exact backup phase. This portable layer still does
not stop or restart `ScenarioPlayer`; the Core integration pauses updater write
processing until stopped-black maintenance is ready and restarts the loader at
a terminal state. The complete ordering is documented in
[`scenario-updating.md`](scenario-updating.md).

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
the source prefix with that device-issued little-endian token. The same token is
copied to the backup frame and must be echoed by `CONFIRM_BACKUP`. A duplicated old stage
request therefore receives a new token, and its old confirmation cannot pass
the current gate. The updater receives only the 512-byte image portions.

The token prevents stale-frame authorization; it is deliberately not an
authentication mechanism. `GET_STATUS` exposes it so a reconnecting host can
identify the current session. `UploadCommand_Init()` accepts the initial counter
seed. A production integration must follow the seed policy below, flush
transport RX state on reset, and require a new host handshake before accepting
commands. Unit tests and deterministic simulators may use seed zero.

## Production session-seed policy

A seed that merely differs from the previous boot is insufficient. Tokens are
formed by incrementing the seed, so nearby seeds create overlapping ranges. For
example, boots seeded with 48 and 51 both issue many of the same tokens during
their first ten sessions.

Production integration shall reserve the low 32 bits for the within-epoch
session counter:

```text
sessionSeed = (uint64_t)epochTag << 32
```

If `epochTag` differs and the device accepts fewer than 2^32 stage sessions in
one boot/transport epoch, those epochs have disjoint token ranges. In practice,
an operator-driven EEPROM uploader is many orders of magnitude below that
limit. Production must reject or remap a zero `sessionSeed`; seed zero remains
reserved for deterministic tests and simulators.

Because first-frame timing is not available during ordinary boot-time
initialization, transport integration uses this sequence:

1. Call `UploadCommand_Init()` with seed zero, but do not pass decoded requests
   to the command processor yet.
2. Retain the first complete frame after the protocol parser has validated its
   framing and CRC.
3. Sample the free-running timing inputs immediately after that validation.
4. Construct a nonzero high-bit seed as described below and call
   `UploadCommand_SetSessionSeed()`.
5. Only after reseeding succeeds, pass the retained frame to
   `UploadCommand_Handle()` and then release it from the parser.

The reseed API accepts only a nonzero value while the processor is `IDLE` and no
session token has ever been issued. If a stage arrives while another command is
active, the service lets normal command handling return `INVALID_STATE` rather
than dropping the frame when reseeding is refused. Once an accepted
`STAGE_IMAGE` issues a token, reseeding remains disabled across pre-write abort,
completion, terminal error, and terminal reset. This prevents a reconnect from
reusing an earlier token range during the same processor lifetime.

`epochTag` should be produced by non-cryptographically mixing inputs with these
distinct roles:

- **Epoch variation:** timing sampled at the first valid host frame, such as a
  free-running cycle counter combined with the millisecond tick. Human/host
  connection timing is preferable to a counter sampled at a nearly constant
  point during early boot.
- **Device diversity:** the MCU's fixed unique-device identifier may be folded
  into the value so two boards receiving similar timing do not normally choose
  the same tag. The identifier does not vary across boots and is not epoch
  entropy by itself.
- **Optional measured jitter:** a separately reviewed clock-jitter measurement
  may add diversity if it is bounded and does not block startup.

Use the MurmurHash3 `fmix32` finalizer after combining inputs and before placing
the tag in the seed's high half:

```text
h ^= h >> 16
h *= 0x85ebca6b
h ^= h >> 13
h *= 0xc2b2ae35
h ^= h >> 16
```

The caller must first combine distinct inputs deliberately; a plain XOR can
cancel correlated or identical bits. `fmix32` is useful when combining inputs
and when narrowing wider or correlated measurements to 32 bits. Disjoint token
ranges require different tags, not mixing by itself. For independently varying,
well-mixed 32-bit tags, two given epochs collide with probability about 2^-32.
This is collision reduction, not cryptographic randomness. The integration must
not describe the token as secret, unpredictable, or authenticating.

Unsafe constructions include:

- a fixed device identifier alone;
- SysTick or a cycle count sampled at the same early-boot instruction;
- placing a small timing value only in the seed's low bits;
- passing zero in production.

If no genuinely varying epoch input is available, the integration must say so
and rely on RX flushing plus a new host handshake rather than claiming
cross-reset token separation. The exact STM32 input collection remains deferred
until the confirmed USART1 PA9/PA10 transport and command lifecycle are
integrated.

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

Once confirmation advances the updater to `UPDATING`, protocol `ABORT` is
rejected while the updater is nonterminal. Before the first updater process
call, Core may use `UploadCommand_CancelUpdate()` if stopped-black maintenance
fails or times out. That API succeeds only in pristine `INVALIDATING` state with
zero failed attempts, so it cannot abandon an operation after marker
invalidation. After updater processing begins, the caller must continue until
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
