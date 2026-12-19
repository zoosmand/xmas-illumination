# Scenario uploader host tool

The normal uploader never discards torn NOR records. The separate
[recovery client](nor-repair.md#host-workflow) requires an opt-in RET6
profile, explicit inactive slot, fresh raw backup and independent digest.
`--authorize-write` does not authorize recovery.

## RET6: replace a scenario image

**The installed [#165 library profile](show-control.md) is read-only.**
Do not attempt replacement with flags `0x22`. This procedure requires an
independently authorized update-capable firmware such as the earlier #137
recovery profile. Use the uploader, not the repair client, for replacement.
Use **v1 only** (the compiler default). The uploader rejects 4 KiB v2 images
before opening the port. Never truncate a v2 file to make it fit.
Use Python 3.10+ from the repository
root and the [3.3 V USART1 connection](../README.md#ret6-serial-control).
Close other serial clients and wait until playback has started.

First compile locally. This example packs two scenarios into one 512-byte
image (193 bytes used). Use a new directory outside the repository:

```sh
SHOW=$(mktemp -d "$HOME/ret6-show.XXXXXX")
echo "$SHOW"
python3 tools/scenario_compiler.py --pixels 20 -o "$SHOW/show.bin" \
    scenarios/red-green-blue.asm scenarios/rainbow-flow.asm
```

For Slow Smooth Mist use just `scenarios/mist.asm` instead of both source
paths. It uses 510 of 512 bytes. Keep your sources and compiled images.
**An upload replaces the entire active show, not one entry.** A and B are
redundant storage slots, not a playlist. `next` cycles entries in one image.

Check the device first (replace the example port as needed):

```sh
PORT=/dev/cu.usbserial-0001
python3 tools/scenario_uploader.py --port "$PORT" info
python3 tools/scenario_uploader.py --port "$PORT" status
```

Require update capability (flags bit 0; 7 on the #137 recovery profile), idle
state 0 and no errors. Stop if anything is unexpected. The next command
**erases and programs the inactive NOR sector** after saving the active
logical image. It does not back up the old inactive sector. Preserve that
sector separately first if needed. Only run for a specifically authorized
replacement, with a new backup path on durable storage:

```sh
python3 tools/scenario_uploader.py --port "$PORT" upload "$SHOW/show.bin" \
    --backup "$SHOW/before.bin" --pixels 20 --authorize-write
```

Expect a black transition and `upload verified` after readback. Keep the
backup. For a second check, read the active image into a new file and compare:

```sh
python3 tools/scenario_uploader.py --port "$PORT" read "$SHOW/after.bin"
cmp "$SHOW/show.bin" "$SHOW/after.bin"
```

Once playback is running, use `python3 tools/scenario_uploader.py --port "$PORT" next`
to switch between the two examples. Wait for each transition to finish.
If an upload times out or fails, preserve the files and inspect `status`.
Do not repeat a write or clear an uncertain transaction automatically.
A later authorized upload of `before.bin` restores the previous **show** as
a new generation, not the original physical sector layout.

## Status and safety boundary

`tools/scenario_uploader.py` is the dependency-free version-1 XMUP host client.
The RET6 control-only firmware supports `info`, `status` and `next`. Run
`python3 tools/scenario_uploader.py --port /dev/ttyUSB0 next` to cycle
stored scenarios or toggle the fallback through black after boot discovery.
The client checks INFO bit 1 and
sends the command once. A lost ACK is ambiguous: verify the strip before
repeating the request. Status describes the updater, not playback.

For the [optional RET6 NOR builds](nor-upload.md), wait for discovery, check
INFO bit 0, and use only a validated 20-pixel image. The backup is the logical
512-byte image, not a sector dump. A lost confirmation ACK is ambiguous:
query status and preserve the backup; never repeat the mutation blindly.

The original v0.0.1 firmware serves backup-gated XMUP over the confirmed 3.3 V USART1
PA9/PA10 interface. `info`, `status`, `abort`, `read`, and explicitly authorized
`upload` operate on the target. `INFO` capability bit 0 is set only when the
service has a writable EEPROM transport and the stopped-black maintenance gate.
The host checks that capability before sending a stage request.

The tool never bypasses the device's backup gate. Upload requires the explicit
`--authorize-write` option and a new, non-existing durable backup path. Target
EEPROM programming must also be authorized by the maintainer operating the
hardware.

Python 3.10 or later is required. Only standard-library modules are used. Serial
access is POSIX-only and uses `os`, `select`, and `termios`; `pyserial` is not
required.

## Commands

Global serial options precede the subcommand. These examples target v0.0.1:

```text
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 --baud 115200 info
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 status
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 abort
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 read current.bin
python3 tools/scenario_uploader.py --port /dev/ttyUSB0 upload image.bin \
    --backup backups/pre-update.bin --pixels 16 --authorize-write
```

`info` prints deterministic JSON containing protocol version, capability flags,
maximum payload, and image size.

`status` prints the command, updater, storage, image, progress, and session-token
fields as deterministic JSON. `abort` requests a safe reset to `IDLE`; the
device rejects it while an authorized update is nonterminal.

`read` performs a cooperative raw 512-byte EEPROM read and atomically publishes
the result. It does not authorize an update and is not a substitute for the
updater's internally verified backup.

`upload` validates the complete image before opening the serial device. Invalid
length, header, CRC, directory, bytecode, or pixel data therefore cannot start a
device session. Optional `--pixels 1..32` requires the image's declared pixel
count to match the known physical strip before any frame is sent.

## Upload ordering

The host enforces this sequence:

1. Require `--authorize-write`.
2. Validate the complete 512-byte image locally.
3. Refuse to start if the requested backup path already exists.
4. Generate a fresh nonzero 64-bit host attempt nonce with
   `secrets.token_bytes(8)`, retrying the all-zero value.
5. Send `STAGE_IMAGE` and briefly wait for the delayed `BACKUP_READY`.
6. If the response is lost or corrupt, wait for at least 25 ms of serial quiet,
   reset host frame assembly, and poll status. While backup remains active,
   continue polling up to the long stage timeout; as soon as state is
   `BACKUP_READY`, request `GET_BACKUP`.
7. Require a nonzero device-issued session token and exactly 512 backup bytes.
8. Create the backup with durable file and directory synchronization. The
   implementation uses a same-directory temporary file and an atomic hard-link
   publication that fails rather than replacing an existing path.
9. Compute CRC-32/ISO-HDLC over the saved 512 backup bytes.
10. Send `CONFIRM_BACKUP` containing the device token and backup CRC. If its
    ACK is lost, query status instead of resending the state-changing command;
    abort only if the device remains at `BACKUP_READY`.
11. Poll status until `COMPLETE` or terminal `ERROR`, requiring the token to
    remain unchanged.
12. Acknowledge/reset the terminal state with `ABORT`.
13. Read the complete EEPROM image and require byte-for-byte equality with the
    uploaded image.

No confirmation is sent if backup creation or synchronization fails. A stage or
backup error triggers a best-effort status query and `ABORT` in `BACKING_UP`,
`BACKUP_READY`, or terminal `ERROR`, so a later invocation is not left locked
out. The explicit `status` and `abort` commands provide the same recovery after
a host crash or interruption.

Device errors, malformed responses, token changes, timeouts, terminal update
errors, and read-back mismatches produce a nonzero exit status. Once the device accepts
confirmation, the device-side cooperative updater must continue independently
to a terminal state even if the host disconnects.

## Serial behavior

The transport configures raw 8N1 with no software or hardware flow control and
requests exclusive access with `TIOCEXCL` where the platform provides it, and
releases it with `TIOCNXCL` before close so sequential CLI invocations can reopen
the same pty or serial device on macOS and Linux. The default is 115200 baud.
Reads and writes are bounded by host-side timeouts;
nonblocking `EAGAIN`/`EWOULDBLOCK` writes are retried after readiness polling.
Responses may be arbitrarily fragmented. The incremental parser discards noise,
oversized frames, unsupported versions, and CRC-invalid frames; after CRC
failure it advances one byte and rescans so a genuine embedded magic sequence
is not discarded with a false frame.

After a delayed stage response timeout, the client drains input until 25 ms of
quiet before resetting parser state and sending `GET_BACKUP`. This follows the
version-1 resynchronization rule and prevents an incomplete old frame from being
combined with the retry.

## Backup handling

A pre-existing backup path is never silently overwritten. Backup files use mode
`0600`, inherited from `mkstemp`, to keep recovered EEPROM contents private.
Atomic no-replace publication uses a hard link, so the destination file system
must support same-directory hard links. FAT/exFAT and similar destinations are
rejected with a clear error before confirmation. Choose a unique path on a
suitable file system for every attempt and preserve it with the firmware/image
metadata needed to identify the board and session.

The backup is the exact pre-write EEPROM bytes delivered by the device updater.
It may contain an invalid or partially updated image from an earlier interrupted
operation; it must still be preserved exactly.

## Verification

`Tests/test_scenario_uploader.py` covers:

- the shared C/Python known frame vector;
- fragmented frames, noise, CRC failure, and recovery;
- device error decoding;
- capability parsing;
- local image validation before any request;
- refusal to replace an existing backup;
- lost initial backup response and `GET_BACKUP` recovery;
- durable backup existence and exact contents before confirmation;
- complete confirmation, status, terminal reset, and read-back flow;
- lost confirmation ACK recovery without duplicate confirmation;
- stage/backup failure cleanup and a successful later attempt;
- fast status-driven lost-backup recovery;
- `status` and `abort` APIs and CLI commands;
- terminal device failure, terminal reset, and backup preservation;
- read-back mismatch detection;
- required explicit write authorization;
- optional local pixel-count mismatch rejection;
- clear failure when backup hard-link publication is unavailable.

The unit tests use an in-memory fake transport. In addition,
`Tests/test_scenario_uploader_pty.py` opens a real POSIX pseudo-terminal, runs
the unmodified CLI through `PosixSerialTransport`, and connects it to
`Tests/upload_device_sim.c`. The simulator uses the real portable C frame parser,
command processor, updater, and image validator with a file-backed 512-byte fake
EEPROM. It verifies `info`, `status`, raw `read`, exact pre-update backup, a
complete authorized upload, terminal reset, and final read-back equality. The
same real-pty path also injects initial backup-read timeouts through both host
failure paths, a dropped `BACKUP_READY`, a dropped confirmation ACK,
partial-magic noise, and a plausible CRC-invalid frame containing the genuine
response. It proves direct-error cleanup, delayed status-poll cleanup,
same-device retry, recovery well below the long timeout, exactly one
confirmation request, and bytewise CRC-failure resynchronization.

The host client permits only one outstanding request and clears unmatched
pending events before allocating the next 8-bit sequence value. This prevents a
stale asynchronous event from surviving until sequence wrap.

No physical serial device or EEPROM is touched.
