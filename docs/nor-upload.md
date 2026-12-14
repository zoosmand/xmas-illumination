# XMUP NOR transaction profile (Phase 9, #114)

## RET6 build profiles (#123)

| Build | Directory | Permitted operation after backup and confirmation |
|---|---|---|
| `make` | `build/` | No updates; default #119 profile |
| `make NOR_PROFILE=update` | `build/update/` | Replace only the sector opposite an unambiguous active slot |
| `make NOR_PROFILE=provision` | `build/provision/` | Also allow generation zero in A after two blank-pair audits, without erase |
| `make NOR_PROFILE=recovery` | `build/recovery/` | Replace and explicitly [recover a torn commit](nor-repair.md); no provisioning |

The recovery profile is for review only, **not hardware-qualified**.
Each has separate objects and an ELF profile check. Provision permission is
a property of the installed binary, not an XMUP command. After reset that
binary would again permit first installation on a genuinely empty pair.
Use replacement-only firmware after provisioning. All writable binaries
extend past offset `0x4000`, into retained pre-port MCU Flash fragments:
preserve the entire 512 KiB before any authorized installation, not just
the previously linked image. No build or test grants
permission to install firmware or mutate storage.

### Task, SPI and serial ownership

In update builds, `XmupControl_ServiceBoard` runs in the existing application
task. Playback and read-only discovery run even if USART initialization
fails. Before discovery finishes the control-only handler rejects updates.
After discovery the first CRC-valid request samples DWT cycle count and
the tick, mixes in the MCU UID using [fmix32](upload-command.md), and puts
the tag in the high 32 bits of the seed. A missing/stopped cycle counter
or zero tag keeps this boot control-only. Identical host timing can repeat
a tag: this reduces collisions, not a persistent monotonic counter or
authentication. The low word cannot wrap into another epoch. ABORT and
serial errors do not reseed.

Once attached, only `NorUpload` processes the player and any reload.
The board pass services the physical strip before the owner, even when TX
stalls or RX stops. The ISR still only moves UART bytes and signals work.
The [bounded TX buffer](uart-transport.md) accepts an asynchronous backup
behind one pending control response. Timeout drops unsent bytes, not the
confirmed transaction. A host should use one outstanding request at a time.

The boot callback remains read-only. The separate FV callback binds the
in-flight frame and restricts reads to the two sectors. It rejects storage
traffic during STOPPING_PLAYER and LOCKED. WREN, WRDI, program and erase
require UPDATING. The inactive address is checked independently of the
installer. Only exact header, aligned 32-byte image chunks and a separate
DONE are accepted, never writes to the scratch sector. Erase requires a
valid opposite slot. SPI RX can request up to 16 extra full passes per
tick across discovery, audit, installation and reload, without spending
that budget when serial work already guarantees a pass.

## Protocol and backup

`NorUpload` accepts CRC-checked [XMUP v1 frames](upload-protocol.md). The host
simulator and recovery build add bit 2 to INFO flags `03` (selection and
backup-gated updates) for `07` when an active image permits recovery requests.
Inhibited updates leave `02`. The host uses the existing `UploadClient`. Reads return the
active 512-byte logical image, not raw sectors. With no valid image, READ_IMAGE
fails. The NOR profile uses the original command state and session token in
STATUS; EEPROM-specific progress bytes are zero. STATUS remains available
during maintenance. Error reports use the generic storage failure code.

1. At boot, finish `NorLoader` and select playback before initializing
   `NorUpload`. Provide a fresh nonzero session seed for every boot and a
   separate first-provisioning permission. The simulator uses a host-generated
   seed; the board uses the timing policy above. Tokens guard against stale
   confirmation, not malicious access. The protocol is not authenticated.
2. STAGE_IMAGE requires IDLE, an eight-byte nonzero host nonce and a complete
   valid 20-pixel image. The service copies the image, issues a new nonzero
   device token, and copies the active logical image as the proposed backup.
   Playback continues during the initial read-only audit. NEXT is rejected
   throughout the session, including while awaiting confirmation.
3. `NorAudit` checks status and JEDEC identity, then reads **both entire 4 KiB
   sectors** in 32-byte chunks. A sector must be completely erased or contain
   a fully validated v1 record with erased reserved space. The selected slot
   must agree with boot selection and its bytes must match the backup.
   Unknown data, uncommitted remnants, incompatible images, read errors and
   ambiguous pairs are not automatically repaired or overwritten.
4. First installation additionally requires the explicit provisioning option
   and two fully erased sectors. The logical backup is then exactly 512 `FF`
   bytes. It represents the erased image range, not a playable scenario.
   For replacement the backup is the exact current logical image, including
   padding. Neither backup is a forensic copy of all physical storage.
5. The host durably publishes the backup without replacing an existing file.
   It confirms the device token and CRC-32 of those 512 bytes only. The device
   checks both but cannot prove host durability. GET_BACKUP permits refetching
   a lost response. An unconfirmed session is abortable and expires after
   60 seconds at BACKUP_READY. Invalid confirmation never starts a write.

## Exclusive maintenance

After confirmation the ACK means accepted, not installed. Never resend an
uncertain confirmation; query STATUS with the same token. Disconnect does not
cancel a confirmed transaction. The application must keep servicing the owner
independently of RX and TX backpressure.

- **STOPPING_PLAYER** stops the VM, waits for the retained transport, sends
  black and holds it for at least 100 ms. A transfer fault, unavailable output
  or the 5 s entry deadline cancels before any mutation.
- **UPDATING** excludes playback and loader service. `NorInstall` repeats the
  media audit and compares both serialized headers with the original snapshot.
  First provisioning uses A, generation zero, without erase. Replacement uses
  the opposite sector and the next generation modulo 2^32. Only a replacement
  may erase. The [writer](nor-writer.md) verifies every operation.
- The installer issues only fixed ranges: header, two image pages, and finally
  the four-byte `DONE` record. Before commit it rereads the header, payload,
  gaps and first 32 bytes of the commit page, requiring an erased marker and
  exact staging bytes. It validates the prospective container again. Only that
  check can start the commit program. Repeat the comparison with `DONE` after
  commit. Do not reinforce an existing marker or erase the previous slot.
- A writer failure enters bounded idle/latch recovery, never a replay. Failed
  recovery leaves **LOCKED**: no loader, playback, ABORT or further mutations.
  The strip stays dark until reset. STATUS remains available and the heartbeat
  can continue; neither indicates that it is safe to retry a write.
  After safe recovery the service reports failure even if a lost response
  concealed a successful commit. A failed installation inhibits further writes
  for the boot. An operator must resolve uncertainty before another update.
- **RELOADING** releases player references before restarting `NorLoader`.
  COMPLETE requires both verified installation and a fresh loader result with
  the intended slot and exact image. Otherwise report ERROR. After a successful
  terminal ABORT the client reads back and compares all 512 bytes.

Each audit has a 15 s deadline, each read frame 100 ms. The writer has separate
[operation deadlines](nor-writer.md). Maintenance duration and stack usage on
hardware have not been measured. The simulator accelerates 32 virtual 1 ms
passes per host loop; its wall-clock times are not target timing evidence.

## Interrupted commit recovery (#137)

A valid active slot permits playback even when its peer is torn. The normal
upload audit still refuses that pair. The [opt-in recovery profile](nor-repair.md)
handles only a missing or incomplete final commit. Its adapter denies page
programs during repair and allows at most one rechecked inactive erase.

## Tests and remaining gates

`make test` starts `Tests/nor_upload_sim.c` on pseudo-terminals using disposable
8 KiB files. `Tests/test_nor_upload_pty.py` exercises the Python client, C
parser, update owner, player, writer and loader. Fresh processes reboot from
persisted bytes before, during and after commit. Process termination models
loss of volatile state, not electrical brownout or long-term cell retention.

The register-level `test_ret6_nor` runs the application service, including
the real SPI engine, player and parser. It checks full frames, overlapping
STATUS and backup, host stalls, first installation, both replacements and
clock-source failure. The recovery variant covers both
repair directions, stalled replies and writer latch cleanup. Three policy
tests cover all writable builds.
These tests do not reproduce the target ISR timing.

Before board enablement, verify the [FV profile](nor-writer.md#fv-command-profile)
against the applicable revision, including protection, timing and the number
of partial programs per page. Review the writable SPI adapter, seed source,
maintenance ownership, error reporting, execution budgets and independent
physical backups. Physical erase, program and interruption tests each require
separate operation-specific authorization.
