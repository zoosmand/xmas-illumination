# NOR show library for the 20-pixel RET6 (#145)

**Read-only integration; no library shows provisioned.** The goal is
to keep Slow Smooth Mist, Rainbow Flow and other shows on the controller and
switch between them over USART1 without erasing or programming NOR. Ethernet,
a display, larger strips and a new VM are not prerequisites. The [qualification build](show-control.md#approved-read-only-map)
has an approved read-only map; it grants no write access.

## What works today

A **scenario** is one bytecode entry. A **boot show** is one complete 512-byte
[v1 image](eeprom-image-format.md) containing up to 16 entries. The existing
[A/B sectors](nor-slot-format.md) are two generations of **one** show, not two
selectable shows. [Upload](scenario-uploader.md) replaces the whole show;
`next` changes entries within it. Keep the sources and backups off-device.

For example, this command builds a four-entry show locally, without connecting
to the board:

```sh
python3 tools/scenario_compiler.py --pixels 20 -o four.bin \
    scenarios/christmas-lights.asm scenarios/rainbow-breathe.asm \
    scenarios/rainbow-flow.asm scenarios/red-green-blue.asm
```

Measured at `a4cd87c` with the 20-pixel compiler:

| Source | Bytecode | Used alone, including header and directory |
|---|---:|---:|
| `mist.asm` | 490 B | 510 B |
| `christmas-lights.asm` | 174 B | 194 B |
| `rainbow-breathe.asm` | 132 B | 152 B |
| `rainbow-flow.asm` | 138 B | 158 B |
| `red-green-blue.asm` | 31 B | 51 B |
| `snowfall.asm` | 35 B | 55 B |

The four-entry example uses 507 bytes. Adding Snowfall requires 546. All six
require `16 + 6 × 4 + 1,000 = 1,040` bytes. Mist's two spare bytes cannot
hold even a directory entry. **At least three v1 shows** are needed: Mist,
the four-entry example and Snowfall would work. Neither boot slot is a
library bank. The installed profile cannot provision the blank library.

## First library release: eight larger shows

**Decided:** keep the existing boot pair and add eight independently
replaceable shows. Remove the 512-byte ceiling for the new shows from the
start. Revisit the count only after measuring the integrated REST build.
Do not require REST to use this library.

**Proposed sizing:** the [v2 image specification](show-image-v2.md) allows
4,096 bytes per library image, including its
header and directory. This is a working budget, not a finalized format.
Use a new image version with explicit little-endian lengths, bounded offsets,
CRC and 1–16 entries. Retain the current instruction set and exact 20-pixel
validation. With a 16-byte header and four bytes per entry, one scenario
could use 4,076 bytes including END. All six existing programs would fit in
one show with 3,056 bytes left, or be independently replaceable across six
shows. Upload replaces one whole show, not an individual directory entry.

The [offline compiler and disassembler](scenario-compiler.md#build-a-v2-show-offline)
support v2 while keeping v1 the default compilation format. Keep v1 readback
and boot semantics intact. Do not make a global change to
`SCENARIO_IMAGE_CAPACITY`. Reject unsupported versions before staging.
Check full-width arithmetic before narrowing offsets. Do not overload
reserved v1 fields. Wider pixel operands for [future strip scaling](SCALING_TO_2048_PIXELS.md)
are a separate instruction-set decision.

### NOR layout trade-off

The [offline two-sector bank model](show-bank-format.md) defines the logical
record and pair classification. It reserves no physical addresses.

Use logical IDs, never caller-supplied physical addresses. Each show gets
two independently erasable **banks**, each spanning two 4 KiB sectors.
The 4 KiB image cannot share one 4 KiB sector with outer metadata and a
separate commit page. One candidate layout uses the first sector for the
image and separate pages of the second for protected metadata and DONE.
Keep unused space erased; do not share an erase boundary with another bank.
Bind show ID, bank identity, version, generation/complement, length and
image CRC under the metadata CRC. Validate both records independently;
compare generations only within one show, using the existing modular
ordering and inhibiting writes on ambiguity.

| Per-show image ceiling | Sectors per bank | NOR for eight redundant pairs |
|---|---:|---:|
| 3,584 B (reserve two 256-byte pages in one sector) | 1 | 64 KiB |
| **4,096 B proposed** | **2** | **128 KiB** |
| 8,192 B (larger caches and transfers) | 3 | 192 KiB |

The proposed 32 sectors cost 1.5625% of the 8 MiB NOR, excluding the existing
boot pair, for 32 KiB of live image capacity. This avoids shared catalog
writes or garbage collection. It costs a second erase and adds interruption
states. Erase and verify the inactive **metadata sector first** to invalidate
the previous marker before touching its image sector. Never accept a stale
DONE over new bytes. Stop on any uncertain result; do not assume one erased
sector means the bank is blank.

### Gates for the future bank record and writer

One aligned sector per image lets the host, cache and NOR use the same
4,096 bytes without splitting an image around metadata. This is worth the
extra 64 KiB and second erase versus the 3,584-byte alternative for now.
Keep the second sector exclusive to its bank, not a shared settings store.

Specify interrupted states and their recovery **with** the bank record
before enabling writes. Never classify a bank from its image alone:

| Observed state | Required behavior |
|---|---|
| Entire bank FF | Blank, not playable; still require an explicit transaction |
| Metadata erased, image intact, partially erased or partially programmed | Uncommitted; preserve both sectors, retain the valid peer, inhibit replacement |
| Complete record except missing or torn DONE | Uncommitted; do not complete DONE in place |
| Partially erased or malformed metadata, wrong ID, or inconsistent CRC | Reject invalid record; stop for independent classification |
| Two valid records | Apply generation ordering within the show; inhibit writes on ambiguity |

No invalid state grants erase permission. A future discard procedure needs
proven ownership in an approved map, a validated retained bank, an exact
durable 8 KiB backup of the affected bank, independent recheck and a separate
operator decision. Missing metadata alone does not establish provenance.
If no valid peer survives, do not auto-provision. Interrupt the host model
during each erase, program and commit, including a stale marker surviving a
partial metadata erase. Never let a damaged bank displace a valid peer.

For the fitted FV part require **at most eight page-program operations per
256-byte page per erase cycle**, including metadata and commit pages. Use
disjoint aligned 32-byte image chunks, not arbitrary serial fragment sizes.
Never replay an uncertain program. This is the [qualified project envelope](nor-writer.md),
not a manufacturer retention guarantee. A change requires new qualification.

## Portable playback model (#157)

[ShowLibrary](../App/Inc/show_library.h) implements the selection rules below.
Only the [read-only qualification profile](show-control.md) links this model.
Its XMUP capability becomes available after probe and player attachment.

- Attach once after normal v1 boot or fallback. The application task retains
  the boot source and services the player through `ShowLibrary_Process`.
  Boot performs no library reads. Selection is RAM-only; ID 0 explicitly
  returns to boot entry 0. A cold reset uses the unchanged boot path.
- `List` and `Select` accept one ID at a time. Acceptance is not VM start.
  Poll `GetStatus` for both bank records, pair choice, last started show and
  zero-based entry. A completed list may report empty, damaged or ambiguous
  media. On equal or half-range generations A wins for playback only.
- The adapter supplies a non-reused view token and exact, bounded logical
  reads. Keep the pair stable through the final validation. A changed token,
  read failure, lost receipt or timeout discards both observations. Exclude
  maintenance in both directions: the owner must check `CanMaintain` before
  reserving storage and report view zero until maintenance finishes.
- Each pass services playback and at most one 32-byte read or one validator
  step. A full list reads 512 chunks; selection reads 768 including the
  winner reread. Match committed identity, generation, full-sector CRC,
  packed length and entry count before stopping. Reject out-of-range entries
  without switching. The two private 4 KiB buffers alternate roles; the
  playing buffer stays pinned even at END so `Next` never reads storage.
- Wait for DMA release, black transmission, completion with no new transport
  errors and the normal 100 ms hold. Only then start the VM and publish the
  new active record. Outside switches, v1 output errors restart through black.
  A failed switch, v2 output error or 1 s transition timeout latches
  output unavailable until reset. STARTED means VM start, not frame delivery.
- `make test` drives [the host model](../Tests/test_show_library.c) with
  logical banks, retained frames and simulated serial queue traffic. These
  are service-step bounds, **not** target latency, DMA or USART qualification.

## Selection without writes

1. Boot through the existing loader, unchanged. Do not scan 32 extra sectors
   on the boot path. If the boot pair fails, retain today's fallback behavior.
   Reset returns to the boot show; selection is volatile by design.
2. Negotiate library support separately from ordinary update and recovery
   capabilities. List one ID at a time with occupancy, generation, length,
   entry count and health. Distinguish invalid, ambiguous, unknown and blank.
   A host may associate names with IDs and image digests; names are not
   trusted identifiers. Do not claim a header-only listing verifies an image.
3. For an explicit selection, read and validate the requested pair in bounded
   steps while current playback continues. Check record identity, generation,
   CRCs, bytecode, 20 pixels and entry bounds before changing playback. If
   validation fails, keep playing the current show. Do not fall back silently
   to a different ID. Reject overlapping selection, upload or repair work.
4. Use a static candidate cache, separate from the immutable playing image.
   Wait for DMA release and the normal black transition before swapping
   ownership. Return the actual selected ID, generation and entry on status;
   distinguish request acceptance from completed playback. On transition
   failure use the existing safe output fault path. Keep `next` local to
   the selected show. Selection and listing never issue WREN or persist state.

## Host-only RAM staging

[Phase 7](show-transfer.md) defines the capability, frames and deadlines for
the Python client and simulated device. The device reuses the non-playing
cache. Ordinary staging cannot start the VM or authorize a write.
[Phase 8](show-install.md) exercises the separate backup and confirmation
transaction against disposable simulated banks only. The physical integration
and qualification gates below remain open.

## Memory, execution and transfer budget

Show length is not frame size. A 20-pixel RGB frame is still 60 bytes.
The VM executes instructions against its working frame and presents a
separate immutable transmit frame to DMA. Do not precompute every frame or
read SPI NOR on the WS2812 refill path. Retain four loop levels and at most
16 instructions per VM process call. More instructions before SHOW can
increase frame latency even when they fit in RAM.

A disposable host probe at `a4cd87c` passed 4,076 raw bytes directly to
`ScenarioVm_Start`: 1,018 FILLs, BRIGHTNESS 255, SHOW and END. The unmodified
VM reached offset 4,075 in 66 service calls and the fake transport checked
all 20 pixels. Replacing END with an incomplete FILL was rejected. This
tests bytecode execution, **not** a large image, the compiler, the uploader
or physical timing. Startup currently revalidates the whole program; bound
validation work per pass or demonstrate adequate worst-case service margins
before enabling this size.

- Reserve two static 4,096-byte buffers, one playing and one candidate. Keep
  the existing boot cache pinned. Reuse the candidate for staging only while
  selection is excluded. Stream the old target backup in bounded chunks;
  do not allocate a third full-size image or one cache per show.
- Starting with 8,888 bytes static SRAM in the recovery profile, adding
  8,192 bytes gives 17,080 bytes. After the separate 1,024-byte MSP reserve,
  47,432 bytes remain **before** new metadata, transport state, stack margin,
  Ethernet, display, REST and larger strips. This estimate is not a measured
  library build. Keep static allocation and one application owner.
- Keep the 520-byte XMUP payload ceiling. Propose at most 256 data bytes plus
  session, ID and position per frame: 16 chunks for 4 KiB. One 4 KiB data
  stream alone takes about 356 ms at 115200 baud, 8N1. Budget separately
  for framing, replies, backup, readback, both erases and verification.
  Require one outstanding request, exact ordered coverage, per-frame and
  whole-session deadlines, and independent final length/CRC checks. Reject
  gaps, duplicates, overruns, cross-session chunks and stale confirmations.
  Keep unconfirmed staging in RAM; no NOR changes during transfer.

## Independent installation and compatibility

- Specify a separate, capability-gated library transaction and versioned outer
  record binding the logical ID to the protected metadata. Do not reuse the
  fixed-size v1 STAGE or BACKUP messages. Do not repurpose the existing
  XNOR reserved fields or send library requests to legacy devices. Define
  serialization, session identity, deadlines and independent test vectors
  before implementation. No wire values or physical ranges are assigned here.
- In the first revision replace only a **non-playing** library show. Select
  the boot show first if necessary. Export and durably verify the target's
  existing logical image and ID/generation metadata, not the unrelated image
  currently playing. Bind confirmation to the session, target, old generation,
  backup digest and proposed image. Reject stale, ambiguous or changed media.
  First use requires explicit provisioning permission and two fully erased
  banks (four sectors), never merely an absent marker. First installation
  must not erase already blank media. No automatic provisioning.
- Stop through verified black; audit the target pair again. Independently
  enforce one-shot, ordered grants for each required erase in the same
  inactive bank, and restrict programs to approved page ranges. Keep
  the boot pair, scratch, other IDs and all unallocated space inaccessible to
  library writes. Verify header and payload before separate commit-last DONE,
  then rescan, read back and resume the prior playback selection. Installation
  does not implicitly play the new show. No loader access during maintenance.
- A torn peer must not make its last valid generation unplayable. Inhibit
  further writes to damaged media, preserve evidence and never retry uncertain
  mutations. A transport/idle failure may require global lockout. Existing
  [A/B repair](nor-repair.md) is not a library erase service. Define a reviewed
  recovery path before any physical library writes.
- Keep legacy XMUP semantics unambiguous: while a library show is selected,
  reject legacy image reads, staging and repair rather than returning or
  altering the wrong show. Continue to serve control and status. Require an
  explicit return to the boot show before legacy storage operations. Do not
  confuse the playing show with the newest committed record of a target ID.

## Review and verification gates

1. Review the 4 KiB sizing, volatile selection and host-side names. Specify
   the record, ownership states and protocol separately. Test the compiler,
   disassembler and parser at 512, 513, 4,095, 4,096 and 4,097 bytes, including
   one long program, mixed entries, malformed tails and v1 compatibility.
   Inventory and back up candidate media before proposing an address map.
   Neither unallocated NOR nor an FF sample establishes permission to erase.
2. Model independent pairs on disposable files. Test all six examples, wrong
   IDs, swapped sectors, stale sessions, rollover, equal/half-range ambiguity,
   empty and partially written records, lost replies and resets at every
   mutation boundary. Compare every non-target byte and reboot selection.
3. Prototype read-only list/select first. Demonstrate no mutation opcodes,
   bounded service passes, continuous playback on rejection and safe cache
   handoff under DMA and USART load. Then test backup-gated installation with
   the real host client and fake board registers. Report Flash, static SRAM,
   stack margins, selection latency and the 30 µs DMA refill deadline.
4. Require separate review and explicit operation-specific approval for a
   new map, firmware installation, provisioning, replacement, interruption
   or restoration. No existing hardware procedure covers a new library.
