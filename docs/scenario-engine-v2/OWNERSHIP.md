# Image ownership and durable handles (D32–D35)

[Issue #199](https://github.com/zoosmand/xmas-illumination/issues/199) · [Storage](STORAGE.md) · [Resource checkpoints](RESOURCE_BUDGET.md)

The maintainer approved [D32–D35](DECISIONS.md#image-ownership-and-durable-handles)
for the RET6. Exact journal layout, resource qualification and power-cut
simulation remain open. No storage operations are authorized by this design.

## Keep playback independent of storage

Use two interchangeable static image buffers. The VM reads one immutable
active image. Copy or resolve everything needed during playback, including
palette references and effective show settings, without pointers into the
other buffer, transport memory or NOR. Only the application task changes
roles. DMA owns output samples, not image storage.

For example, play ID 8 generation 1 from RAM, replace A with generation 2
in B, then reuse A for generation 3. Playback still reports 8:1; inspection
reports 8:3. Pinning A instead would save RAM but block the second replacement
and make playback depend on NOR availability during erase/program.

Keep the superseded instance controllable by pause, resume and stop. Reject
new actions addressing the stale handle, including restart. Require explicit
selection of the current handle to reload. Block deletion by active **ID**,
even when generations differ, until stop completes or another show takes
over. Never retarget a saved boot reference or settings silently.

## One staging owner

The first admissible request dispatched by the shared manager claims the
spare buffer for its entire operation. Neither transport preempts the other.
Reject conflicts immediately as busy, with no pending queue. A client can
poll status and retry with fresh identity checks. Serialize catalogue changes
and storage scans with that claim even when they need no image space.

| Owner | Lifetime and result |
|---|---|
| Select or navigate | Read and validate in the spare. Hold through the [switch](EXECUTION_MODEL.md#switching-shows-d24). At a safe frame boundary retire the old VM references and swap roles, not image bytes. |
| Install or replace | Receive, validate, write and verify using bounded readback chunks. Release after durable completion; no swap unless explicitly playing. Report activation failure separately. |
| Staged preview | Hold until play, discard or bounded expiry. On play swap roles and retain only the prior source reference for return, not its RAM image or VM position. |
| Playing preview | Preview owns the active buffer. Reserve the spare for return. Reject unrelated uploads and navigation as busy. Promotion holds the same exclusive claim while writing the immutable preview to storage. Reject Return as busy until promotion finishes. Playback does not switch. |
| Return | Reload and revalidate the exact prior reference in the spare. Restart from the beginning. On stale reference or read failure keep preview running; allow explicit stop to black. With no prior source, stop. |

Keep status and safety controls responsive. Stop cancels a pending activation,
not an irreversible storage commit. Release an abandoned claim only after
bounded cancellation or reconciliation; invalidate late callbacks and chunks
with the old operation token. A timeout after commit may mean unknown outcome:
query the result, never blindly issue a second create. An unresolved peripheral
fault blocks conflicting storage work, not rendering from RAM.

For Next/Previous, hold one claim across at most 256 distinct catalogue IDs,
wrapping once. Skip empty, deleted, invalid or incompatible entries. Stop on
I/O failure, cancellation or deadline; distinguish these from no playable
candidate. Do not cache failures across requests initially. A full pass may
read 2 MiB of payload **plus metadata** even with one selected bank per ID.
At an illustrative 32 bytes per read that is 65,536 reads, not a latency
guarantee. Bound reads, CRC and validator steps per service pass. Measure
worst-case latency before choosing a timeout or adding a cache.

## Per-ID generations

Use a persistent unsigned 32-bit counter per ID. Unlike a global generation,
a hot slot cannot exhaust unrelated IDs. Zero means never issued. Install,
replace and delete each advance the affected counter exactly once on commit.
Rename and settings changes do not. For example:

| Event | Authoritative state of ID 8 |
|---|---|
| Create | Live 8:1 in A |
| Replace | Live 8:2 in B; 8:1 stale |
| Delete | Tombstone 8:3; neither bank playable |
| Reuse after allocation wraps | Live 8:4; all previous references stale |

Never wrap. At the maximum generation a live entry remains readable and
playable but cannot be replaced or deleted; a tombstone permanently retires
the ID. Report exhaustion distinctly. Scan at most one allocation cycle,
skipping retired IDs. Persist the next creation cursor with the new identity;
replacement and deletion do not move it.

## Identity journal

A bank-only scan cannot distinguish a never-used ID from one whose tombstone
and older bank were erased. Nor can a good old bank prove a newer generation
was never issued. Keep the authoritative identity history outside image erase
units. The cost is an extra commit and wear on shared metadata.

1. Check the expected handle under the exclusive claim. Prepare the inactive
   bank, read back and validate its complete contents. A finished bank alone
   is not visible. Deletion needs no new image.
2. Append one checked journal record binding ID, generation, live bank or
   tombstone, image integrity reference and resulting cursor. Verify the body,
   write the final commit marker last and reread. This record, not a transport
   ACK, publishes the change. Never expose a reserved handle as durable.
3. On restart select the newest complete checkpoint and replay its contiguous
   committed updates in order. An interrupted, uncommitted tail leaves the
   previous state; do not program over a torn record. A committed update wins
   even if the response was lost. Ignore unreferenced banks. Never revive
   an older generation on corruption, including after deletion.
4. Compact under the same claim into an independent erased region. Copy every
   high-water mark including tombstones, bank bindings and cursor, verify and
   commit the new checkpoint before reclaiming the old region. Use a separate
   ordered checkpoint sequence; forbid rollover. Bound reconstruction work
   and do not serve mutations until replay completes.

Distinguish interrupted writes from loss of previously committed data. Block
mutation on ambiguous ordering, missing history, read errors or integrity
failure. Quarantine a mismatched live bank; do not play an older handle.
Blank media is not proof of first use. Never auto-initialize counters.

**Remaining limit:** a complete rollback to an older consistent snapshot
cannot be detected from those same bytes. The two-field handle alone cannot
support safe reuse after total history loss. Require independent evidence of
current high-water marks or keep the catalogue unavailable. If recovery must
allow a fresh namespace, review a persistent incarnation bound to all client
and boot references before changing the contract. A UID alone survives erase
and cannot serve that purpose. Do not claim arbitrary rollback protection.

## Cost and acceptance gates

- Two 8 KiB images cost 16,384 B. Two 512-pixel RGB888 buffers add 3,072 B.
  A counter table alone costs 1,024 B. With an illustrative 12-byte live
  identity row **including** the counter, 256 rows cost 3,072 B instead.
  Total with that table: 22,528 B, leaving 26,624 B within the provisional
  48 KiB target for everything else, including stacks, VM, drivers, protocol
  buffers and scratch. This is not a linked memory result.
- Example only: two journal regions each with one 4 KiB checkpoint sector
  and one 4 KiB append sector cost 16 KiB, leaving 2,032 KiB after the 6 MiB
  bank target and before other reservations. A 3,072 B snapshot leaves
  1,024 B for checkpoint overhead. Check actual serialization, erase isolation,
  protection, wear, compaction frequency and power-cut behavior before sizing.
- Simulate two replacements without reload, stale restart, deletion while
  paused, preview return after replacement, simultaneous HTTP/XMUP claims,
  late chunks after timeout, stop during switch and an all-invalid scan.
  Assert a single active VM, no third image and no playback change on rejection.
- Cut power throughout bank preparation, journal commit and compaction.
  Test lost ACK, torn tail, duplicate or missing sequence, corrupt newest
  image, erased tombstone, blank journal, ID 256, cursor wrap and counter
  exhaustion. Require exactly the old or new committed state under the cut
  model, never a resurrected handle. Test history loss separately from cuts.
