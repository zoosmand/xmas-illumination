# RET6 interrupted-commit qualification and restoration (#141)

**Plan only. No physical operation is authorized.** The board now runs
[read-only library firmware](show-control.md), not the recovery reference
required below. Do not apply this plan to that build. The previous #137
recovery image passed boot, playback and read-only XMUP checks. It has not
performed a physical recovery. First qualify a deliberately constructed
fixture, not a power cut. Do not start even that fixture until the independent
restoration path below is implemented, reviewed and rehearsed offline.

## Reference and scope

Use the [#137 installation evidence](https://github.com/zoosmand/xmas-illumination/issues/137#issuecomment-7707491802),
not the older provisioning firmware or the #130 simulator pair. For this
plan **A is always protected**. The only possible target is inactive B,
`0x7FF000–0x7FFFFF`. Never infer that B is inactive from its address.

| Reference bytes | SHA-256 |
|---|---|
| Recovery binary, 24,272 bytes | `c880a933c47e9c8f9929e089b2e24273c3d95cbb07344aeec5ab63ef0eea726d` |
| Full installed MCU Flash, 512 KiB | `2a7ca569cc1cad55ea665665144701a49540844f28313f4819f7af174eb6d021` |
| Scratch + A4 + B3, 12 KiB | `8320de8265efa75fb5523c8bb2aeb01d4141c4b368fcbd3f14d329732ecfa1fc` |
| A4, Slow Smooth Mist, 4 KiB | `0040defe78639a027031da04bacc3331d446cc519fb31ee10cb7efa0d806bf6d` |
| B3, Smooth Mist, 4 KiB | `e163435a0ed4dd80f3d2a4de5622c16336898316e121182e29ee88573d8755d3` |

The 12 KiB capture starts at `0x7FD000`. Split it into three consecutive
4 KiB sectors. Scratch must be entirely FF. Extract images at sector offsets
`0x100..0x2FF`. Independently validate the [slot format](nor-slot-format.md),
including both CRC layers, generation/complement, exact DONE, 20 pixels and
all reserved bytes. The two images differ in timing. A normal upload of B3's
image would create **active B5**, not restore B3.

## Offline rehearsal on disposable copies

At `26fe458`, all 69 checksums of the external #137 archive passed. The
file-backed C simulator consumed **only A4 + B3**, not scratch. Stage the
archived B3 image as the replacement, verify the returned A4 logical backup,
persist it and confirm once. Use a fresh copy for each simulator fault from
`Tests/test_nor_upload_pty.py`. Restart the simulator and check selection.

| Simulated cut | Marker at B + `0x300` | Boot | Expected recovery result for B |
|---|---|---|---|
| `before-commit` | `FF FF FF FF` | A4 | Export and discard B5 |
| `torn-commit` | `44 4F FF FF` | A4 | Export and discard B5 |
| `after-commit` | `44 4F 4E 45` | B5 | Refuse active target; stop |

For both eligible cases the [recovery client](nor-repair.md#host-workflow)
exported B exactly, aborted, then exported again under a fresh token. One
confirmation yielded A4 + fully erased B and another simulator boot read A4.
Both committed baseline slots, an erased first 32 bytes of B3, a 12-byte B5
header prefix alone and a B5 missing its second image page all resulted in
refusal with no media change. These partial patterns are examples, not a
model of the physical erase process. Results and 13 checked artifacts are in
`issue-141-offline-26fe458/` outside the repository.

Expected B sector hashes for these exact inputs only (never substitute a
predicted hash for an independent physical capture):

| B state | SHA-256 of 4,096 bytes |
|---|---|
| B5 missing marker | `9a4c6a30dcdc40f5cdf899d769e9a3e41fa43ec9d602cc2d4f2701138394c0e6` |
| B5 torn marker | `96ac8707b0bbbe7f1add164e2bcc012f3aaa26b66447f1b83816b6317505cbbf` |
| B5 committed | `382aeb2a1f4b19ff5a5b91fec21a6b49ee87eb9a3c36707c9cd86f4069b8df1c` |
| Erased | `f47a8ec3e9aff2318d896942282ad4fe37d6391c82914f54a5da8a37de1300c6` |

## Physical gates (future, one decision at a time)

1. **Preflight.** Obtain permission for the specific observation or test.
   Isolate the serial port and SPI owner. Check stable supply, target UID,
   device ID, protection and clocks against [board evidence](hardware-ret6.md).
   Compare a fresh full halted-core MCU backup with the installed reference.
   Verify the fitted FV identity and UID, idle BUSY/WEL, no BP/CMP/SUS and
   unchanged QE. Preserve two independently matching raw captures, decoded
   records, A4 logical readback and transaction log outside the worktree.
   Require the exact starting state for this gate, not stale evidence. For
   the first fixture require the original table above. Verify A4 boot before
   host contact, INFO `07`, idle STATUS and absence of transport/DMA errors.
2. **Construct one fixture.** Prefer a spare equivalent board with its own
   verified identity and backups. On the baseline board this destroys B3.
   Require separate approval identifying the fixture tool hash, target,
   write-enable, erase and exact programming operations. The tool must be
   independently reviewed and restricted to B. Start with the missing marker:
   build B5 from the B3 image per the slot format, leaving the marker erased.
   Never try to turn a committed marker back to FF by programming. A later
   torn-marker fixture is a separate trial from a restored baseline. Never
   use a general erase command or modify ordinary upload eligibility.
3. **Classify before recovery.** After verified idle, capture twice again.
   Require exact expected fixture bytes, unchanged A4 and scratch, and reset
   selection of A4. Run only the unconfirmed `inspect` workflow for B; compare
   all exported bytes and active digest with the independent captures. Check
   cancellation returns to idle and media is unchanged. INFO alone proves
   neither eligibility nor selection. If anything differs, stop.
4. **Recover once.** Obtain new authorization for the verified target digest,
   WREN, one B erase and bounded latch cleanup. Use the documented `recover`
   workflow with a new non-overwriting file and independently measured digest.
   Preserve both exports. ACK is acceptance, not success. Require matching
   session COMPLETE, exact retained readback and two new physical captures
   showing all B bytes FF and all A/scratch bytes unchanged. Confirm reset
   selects A4 without host assistance. This is recovery, **not restoration**.
5. **Record acceptance.** Log request/response timestamps, black entry within
   5 s and completed 100 ms hold, CS activity and erase count, reload, resumed
   playback, watchdog, UART/DMA errors and TX stalls. Measure task high-water
   marks, MSP margin and worst DMA refill latency against 30 µs under traffic.
   Use non-halting instrumentation during timed work. Capture the firmware
   hash, tool versions, observed limits and visual feedback separately. Missing
   measurements remain open; an MCU reset is not a power cycle.

## Restoration decision and stop rules

The production client cannot write an arbitrary old generation. Do not use
it to reconstruct B3. The following is the acceptance contract for a **future
independent, offline, B-only restoration tool**, not a command available today.

- If the exact original pair is already present, do nothing. If A4 is proven
  intact and B is completely erased, either leave B erased with maintainer
  agreement or request separate B3 programming approval. No erase is needed
  on a verified blank sector.
- For a partial erase, incomplete header/image or interrupted restoration,
  preserve the failed state and stop. Require an independent explanation of
  every affected range, verified provenance, a fresh target digest and a
  separately reviewed disposal decision before requesting any B-only erase.
  Verify the entire erased sector before considering a new program grant.
  Unknown data, unexpected committed records, ambiguity, changed A or scratch,
  or an active B (including B5) **block this plan**. Never erase the winner,
  redirect to A, or silently change protection to regain the old layout.
- Require exclusive ownership with the application stopped, a verified
  immutable original B3 sector and fresh identity, protection, A4 and blank-B
  checks. Bind the tool to that board, address and input hash; exclude MCU
  programming and all other sectors. Follow the [FV writer bounds](nor-writer.md)
  for each separately authorized step. Restore only the archived header and
  two image pages first. Compare the full staged sector with B3 except for
  the still-erased marker. Only then program DONE once, last. Never reinforce
  a partial marker. Compare two independent 12 KiB captures byte-for-byte with
  the original baseline, verify the MCU image, then check reset selection and
  A4 readback. A partially restored generation 3 is **not** an eligible B5.
- For timeout, lost ACK, disconnect, unexpected protection or verification
  failure, do not repeat confirmation, WREN, erase or program. Do not reset,
  halt or take over SPI while confirmed work might still be running. Preserve
  logs; observe status through the existing owner if safe. If idle cannot be
  established or the device locks, stop for independent review. An expired
  host deadline is not evidence that the device stopped.

Only after fixture recovery **and** restoration are independently demonstrated
should a separate proposal specify a real interruption trigger, power domains,
backfeed prevention, capture timing and handling of every possible outcome.
Disconnecting the host does not stop confirmed work. A constructed torn marker
is not evidence of physical power-loss tolerance.
