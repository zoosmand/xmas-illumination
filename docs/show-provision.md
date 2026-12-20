# Controlled first use and physical v2 playback (#167)

**[Show 8A was provisioned once](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7886782445).
Do not repeat this procedure.** The [read-only firmware was restored](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7887214847)
after [playback testing](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7887040192).
No further board access or NOR writes are authorized. See the
[Phase 9 map](show-control.md) and [qualification limits](PROJECT_STATUS.md).
This plan is for the inventoried 20-pixel
RET6 with W25Q64FV, not another board or NOR variant.

## Fixed operation

`make NOR_PROFILE=show-provision` produces a separate firmware image under
`build/show-provision/`. Do not confuse this with `provision` (legacy v1).
`make test` uses disposable media, not a serial port. No command, address or
file argument can turn this firmware into a general writer.

[The plan](../tools/show_plan.py) compiles mist, christmas-lights,
rainbow-breathe, rainbow-flow, red-green-blue and snowfall in that order
(20 pixels, v2, packed length 1,040, padded to 4,096, CRC32 `56c81f73`).
The build checks both SHA-256 values and embeds the exact program bytes in
Flash independently of the received candidate:

| Object | SHA-256 |
|---|---|
| v2 image | `96d7821818e2d8f0b29fffff3f943b346dded6da7b09ca23a1119ff47ef0b986` |
| Entire 8A generation 1 | `523e135b68bb1165dc365105a039d50bfa9ee6cc3c34a960113f2bcdfadb6982` |

Require **all four sectors** `0x79C000–0x79FFFF` FF twice. Proposed grant:
35 WREN (06) and corresponding page programs (02) only, in order:

1. 33 aligned 32-byte slots `0x79C000–0x79C41F`, including 16 FF pad bytes.
2. One 32-byte [header](show-bank-format.md) `0x79D000–0x79D01F`.
3. After exact uncommitted pair verification, four bytes `DONE` at
   `0x79D100–0x79D103` alone.

No erase, replacement, protection/status change, writes to 8B, scratch,
boot slots or other shows. Skip the erased tail. No automatic selection.

## Transaction and failure boundary

- One exclusive XMUP controller, one outstanding request. Require fresh INFO
  `0x62` (Next, show control, **bit 6 fixed provisioning**). Generic stage
  and install bits are absent. One accepted OPEN attempt per boot; admission
  requires unambiguous boot A running entry zero. The bit advertises a
  capability, **not** blank media, authorization or an authenticated peer.
- Use [OPEN](show-install.md) only for show 8, the fixed manifest and mode 1.
  Scan both banks before returning the absent-winner offer. Use the existing
  [ordered transfer](show-transfer.md) DATA, FINISH and CANCEL, then CONFIRM
  exactly that offer; no BEGIN or SAVE. No retries. OPEN and staging have
  separate 10 s budgets, FINISH at most 5 s; allow 15 s for CONFIRM. The
  connection tag uses the existing UID/cycle/tick mixer, not a persistent
  counter. It can repeat across resets. Isolate the serial link, flush stale
  traffic and never resume an old session. The firmware cannot verify host
  backup durability or detect an unplugged UART after confirmation.
- Playback continues during audit and staging. Confirmation stops through
  completed black and hold. Recheck the entire pair and compare staged bytes
  against the compiled plan before enabling writes. Check JEDEC, idle, BP,
  CMP, SUS and WEL; limit frames to 100 ms and post-program busy to 10 ms.
  The SPI gate checks the sequence, address, length, data and WEL, not just
  the opcode. Verify each slot, the uncommitted pair, then the committed pair.
  Change the library view, rescan, and restart boot entry zero before A6.
  INFO returns to `0x22`; after reset capability can reappear but OPEN must
  reject any nonblank pair. A post-confirmation failure blocks new views
  until reset. Old status records do not establish media integrity.
- **Stop on any uncertainty**, including timeout or a missing final receipt.
  Do not repeat, power-cycle, attempt WRDI, repair or erase. Preserve power,
  logs and originals. Seek approval for independent idle/status checks and
  fresh full captures. WEL may still be set or a program partially effective.
  Compare against both preimage and predicted postimage, quarantine any
  difference, and classify both banks offline. A valid commit with a lost ACK
  is not permission to install again. The v1 repair procedure does not apply.

## Physical gates (historical procedure)

These steps document the original approval boundaries, not instructions
to run again. The blank-pair prerequisite no longer holds.

1. Review firmware hash, exact grant above, recovery and instrumentation.
   Obtain separate permission for read-only inventory. Confirm board identity,
   clock, protection, FV identity and status against #165. Archive two fresh
   matching full MCU and NOR captures independently, including hashes. Require
   the #165 MCU image, unchanged original NOR, [scratch/A4/B3 digest](nor-recovery-qualification.md),
   and a blank library. Stop on mismatch. Independently review and record the
   full NOR digest. `show_plan.expected_media(first, second, digest)` checks
   distinct files, full 8 MiB equality, digest, legacy tail and blank pair;
   archive its predicted full bytes and hash separately before any mutation.
2. Obtain specific approval for MCU installation, including affected pages
   and preservation of the untouched tail. Verify full readback twice and A4
   boot. Recheck NOR unchanged. No NOR permission follows from MCU approval.
3. Only after explicit permission for the above WREN/program sequence, use
   `UploadClient(transport, timeout=16)` over the exclusive 115200 8N1 link.
   Call `provision_show8(first, second, digest)` **once** with the reviewed
   backup paths and digest. No generic upload CLI. Require A6 and A4 running.
   With authorized readback, compare two full postimages byte-for-byte with
   the prediction. Confirm unchanged status/protection, 8B, A4, B3 and scratch.
4. With playback approval, call `control_show8('list')`, then `'select'`,
   `'next'` six times with observation intervals, then `'boot'`. Save raw
   reports and timestamps. Require 8A generation 1, entries 0–5, wrap to 0,
   then boot 0. Check real pixels against the scenarios, black completion and
   hold, frame progress, watchdog, stack margins, USART queues/errors and DMA
   errors. STARTED alone is not proof of output. Measure SPI and the 30 µs
   DMA refill deadline separately. Verify reset returns to A4, not show 8.
5. Prefer returning to the exact read-only #165 firmware under **separate**
   MCU authorization. Restore every changed MCU page, including any tail
   beyond the shorter binary, from the verified preimage. Check complete MCU
   equality, repeat read-only playback and compare full NOR again. To restore
   originally blank 8A would require a separately reviewed, explicitly
   authorized erase of affected 8A sectors only, after proving all other bytes
   unchanged and preserving evidence. Verify against both original backups.
   No restoration, interruption or fault injection is part of this grant.
