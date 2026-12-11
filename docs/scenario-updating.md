# Cooperative scenario image updating

`ScenarioUpdater` is the portable, fixed-allocation core for safely installing a
compiled 512-byte image into EEPROM. Production XMUP now enables this core only
through the explicit host authorization, exact durable backup, device session
token, backup CRC, stopped-black maintenance, and marker-last gates described
below. The scenario loader still receives a read-only storage descriptor; only
the upload service owns the EEPROM write callback.

## Ownership and memory

The caller provides and retains for the whole operation:

- an immutable 512-byte source image;
- a writable 512-byte backup buffer;
- a readable and writable 512-byte `Storage_InterfaceTypeDef`;
- one `ScenarioUpdater_TypeDef` state object.

The updater adds only a 16-byte scratch buffer. It performs no allocation and
retains no image bytes outside caller-owned storage.

The source and backup ranges must not overlap. The application must stop any VM
that executes from storage-backed cache bytes before starting an update, and it
must not reuse those bytes until the updater reaches a terminal state.

## Update ordering

Initialization validates the complete source image before storage access. Calls
to `ScenarioUpdater_Process()` then perform these phases:

1. Read and preserve all 512 existing EEPROM bytes in aligned 16-byte chunks.
2. Verify 8-byte backup segments with a deliberately different read shape. The
   normal verification read is 9 bytes starting one byte before the segment
   (except address zero), so its length and transaction offsets differ from the
   first pass. On mismatch, the newest 8 segment bytes become the candidate and
   the next attempt alternates to the containing aligned 16-byte read. A segment
   is accepted only when consecutive candidates from different shapes agree.
   This recovers one-off glitches while the tested deterministic length- and
   transaction-position-dependent faults cause bounded disagreement before any
   write. Identical corruption independent of read shape remains outside what
   redundant reads can detect.
3. Enter `SCENARIO_UPDATER_STATUS_BACKUP_READY` and pause without writing.
4. Export and durably store the backup outside the MCU, then call
   `ScenarioUpdater_Continue()` to authorize marker invalidation.
5. Write `0x00` to completion-marker address `0x0B`.
6. Write source pages that differ from the verified backup, always rewriting
   page zero with marker byte `0x0B` forced to `0x00`.
7. Read and verify all staged bytes, including pages skipped as identical.
8. Write source marker `0xA5` as the commit operation.
9. Read and verify all 512 committed bytes, then report completion.

If committed verification fails, the updater attempts to write marker `0x00`
again before reporting the storage or verification error. If that final safety
write itself cannot complete after bounded retries, it reports a storage error;
the caller must treat EEPROM validity as unknown and must not execute it without
normal header and CRC validation.

## Cooperative guarantees

Each process call performs at most one storage operation. Every operation is at
most 16 bytes, and all multi-byte writes begin at a 16-byte page boundary. There
is no delay or polling loop in the updater; EEPROM write-cycle acknowledgement
polling remains bounded inside the supplied storage driver.

Transient `BUSY`, `TIMEOUT`, and `IO_ERROR` results are retried at most the
configured attempt count. A fault-free backup uses 32 aligned first-pass reads
and 64 narrow verification reads. For configured count `m`, one 8-byte
verification segment requires at most `m + 1` successful verification reads;
allowing up to `m - 1` transient failures before each success bounds that
segment at `m² + m` verification callbacks. Including up to `m` callbacks for
each of the 32 first-pass chunks, the conservative image bound is therefore
`32m + 64(m² + m)` read callbacks. `INVALID_ARGUMENT`,
`OUT_OF_RANGE`, and `WRITE_PROTECTED` are terminal
immediately. Once any write has occurred,
abandoning the state machine can leave the marker invalid. Callers must
therefore continue processing until a terminal state or explicitly accept that
fallback will be selected at the next boot.

The updater does not make the underlying storage callback non-blocking. The
integration must configure EEPROM write-cycle acknowledgement polling so the
worst single `storage.write` call remains comfortably below the watchdog window.
The authorized diagnostics used 100 polling attempts; the integration must
measure its selected bound rather than use the EEPROM driver's much larger
general default. Watchdog servicing cannot occur inside a blocking callback.

## Production UART integration

The production UART command layer drives this module without duplicating EEPROM
safety logic:

1. receive exactly 512 bytes into a dedicated upload buffer;
2. validate transport framing and checksum;
3. stop execution from the loader cache by stopping the player or switching it
   to the flash fallback;
4. initialize `ScenarioUpdater` with the immutable upload and backup buffers;
5. call `ScenarioUpdater_Process()` cooperatively until `BACKUP_READY`;
6. send the verified backup to the host and require confirmation that it was
   stored before calling `ScenarioUpdater_Continue()`;
7. continue cooperative processing and report phase, validation, storage, and
   terminal status;
8. after `COMPLETE`, call `ScenarioLoader_Restart()` and wait for `VALID`;
9. only then pass the new image view to `ScenarioPlayer_SetImage()`.

The command layer requires explicit operator intent before receiving an upload
and again before continuing past `BACKUP_READY`. It may impose a host or
operator timeout while paused and abandon the updater without cleanup: no write
has occurred at `BACKUP_READY`, so the EEPROM and verified RAM backup remain
unchanged. After confirmation, the service still withholds updater processing
until `ScenarioPlayer_StopAfterBlack()` completes its transmitted black frame
and 100 ms hold. Portable `UploadLifecycle` bounds this maintenance entry to
five seconds using wrap-safe tick arithmetic. If black cannot complete, it
cancels the command while the updater is still in pristine pre-write
`INVALIDATING` state and restarts the loader. On `COMPLETE` or terminal `ERROR`,
the same coordinator restarts the loader; normal image validation selects the
committed image or the flash fallback. Button events are suppressed outside the
normal lifecycle state. Loader processing is completely excluded during
`STOPPING_PLAYER` and `UPDATING`, including elapsed storage-retry deadlines, so
it cannot read EEPROM or republish a cache while the updater owns storage. If
required maintenance callbacks are absent because of a future wiring error, the
coordinator reports `UNINITIALIZED` and continues bounded read/playback service
without ever releasing update maintenance.

## Tests

`Tests/test_scenario_updater.c` verifies source validation, consecutive matching
diversified backup reads, recovery from first- and later-pass glitches,
deterministic length/position fault rejection, persistent mismatch failure, the
no-write `BACKUP_READY` barrier, explicit continuation,
marker-first invalidation, identical-page skipping, page-safe writes,
marker-last commit, complete staged and committed verification, transient and
non-transient status handling, one-operation-per-call behavior, source
immutability, backup preservation, interrupted updates, and corruption
handling.
