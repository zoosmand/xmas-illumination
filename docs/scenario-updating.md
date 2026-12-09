# Cooperative scenario image updating

`ScenarioUpdater` is the portable, fixed-allocation core for safely installing a
compiled 512-byte image into EEPROM. It implements the format's marker-last
ordering but is not connected to the normal firmware or to a UART protocol yet.
Normal production scenario loading remains structurally read-only.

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

1. Read and preserve all 512 existing EEPROM bytes in the backup buffer.
2. Write `0x00` to completion-marker address `0x0B`.
3. Write the exact 512-byte source in 16-byte page chunks, forcing marker byte
   `0x0B` to remain `0x00` in the first page.
4. Read and verify all staged bytes while expecting marker `0x00`.
5. Write source marker `0xA5` as the commit operation.
6. Read and verify all 512 committed bytes.
7. Report completion.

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

Every failing operation is retried at most the configured attempt count. Once
any write has occurred, abandoning the state machine can leave the marker
invalid. Callers must therefore continue processing until a terminal state or
explicitly accept that fallback will be selected at the next boot.

## Future UART uploader

A UART command layer can drive this module without duplicating EEPROM safety
logic:

1. receive exactly 512 bytes into a dedicated upload buffer;
2. validate transport framing and checksum;
3. initialize `ScenarioUpdater` with that immutable buffer and a backup buffer;
4. call `ScenarioUpdater_Process()` cooperatively from the main loop;
5. report phase, terminal status, source validation result, and storage result;
6. activate the new image only after `SCENARIO_UPDATER_STATUS_COMPLETE`.

The command layer must require explicit operator intent before starting writes.
It should provide read-back and backup-download commands before upload. UART pin
selection and the wire protocol remain separate hardware and protocol work.

## Tests

`Tests/test_scenario_updater.c` verifies source validation, complete backup,
marker-first invalidation, page-safe writes, marker-last commit, staged and
committed verification, bounded retries, one-operation-per-call behavior,
source immutability, backup preservation, interrupted updates, and corruption
handling.
