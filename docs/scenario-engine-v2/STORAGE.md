# Installation, recovery and access

[Decisions](DECISIONS.md) · [Resource limits](RESOURCE_BUDGET.md)

**SM-C1 — Show Manager and Storage Contract, revision 1.** [D71 sign-off](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230532867)
adopts D58–D70 as the behavioral baseline. See the [remaining gates](#phase-0-storage-gates).

## Identity and names (D01–D06)

Allocate IDs 1–256 sequentially from a persistent cursor, reusing deleted
numbers only after wrap. Reject a full catalogue without modifying shows.
Use a 16-bit ID and persistent 32-bit generation. Replace keeps the ID;
install, replacement and deletion advance the generation. Retain tombstones
across restart and never silently wrap into a valid stale reference. Specify
exhaustion handling and test 0, 255, 256, overflow and interrupted cursor updates.

List without a handle; inspect by ID. Play, replace, delete and boot
references require both fields. Reject stale handles and refresh the client
catalogue. A stored boot handle must not silently follow a replacement.

Keep portable images free of installation IDs. Store up to 31 UTF-8 bytes plus
a terminator for the display name. Reject control characters, allow duplicate
names and generate e.g. `Show 001` when omitted. Allow renaming without changing
the executable. Truncate at character boundaries or scroll on OLED, substituting
unsupported glyphs. Keep pixel count, image version, size, CRC, capabilities
and defaults accessible. Author, description, revision, date and tags are
optional image details, not required in every list response.

## Transactions and preview (D13, D15)

Both transports use one installation owner. Validate format, integrity,
operands and execution bounds. A reservation is not success. Write only the
inactive bank, read back and validate, then commit before reporting durable
ID and generation. On restart recover the authoritative journal state;
a committed deletion outranks older images. Preserve the last valid state on
failure. Test power cuts at every boundary in simulation before hardware use.

Install without playing by default. Explicit install-and-play must distinguish
storage success from activation failure. Keep the active executable unchanged
during replacement until explicit reload. Reject deletion of a playing show.
[D32](OWNERSHIP.md#keep-playback-independent-of-storage) defines stop and reload for superseded playback.

For [show switches](EXECUTION_MODEL.md#switching-shows-d24), read NOR data
into bounded RAM staging and validate before disturbing playback. Preserve
the active data on rejection, including when staging space is unavailable.
Use the [exclusive spare buffer](OWNERSHIP.md#one-staging-owner), not a third image.

RAM preview uses the same validation, no catalogue ID and no NOR writes.
Support upload, play, live adjustment, discard, return to the previous show
and authorized promotion to a permanent installation. Revalidate the previous
handle on return. Preview cannot boot and disappears on restart.

## D58 — Show Manager operation outcomes

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230208395).
Applies to create, replace, delete and preview promotion. HTTP and XMUP
use the same outcomes. These are not wire fields or NOR record assignments.

The Show Manager owns admission and reports results. Storage alone determines
publication from the [identity journal](OWNERSHIP.md#identity-journal).
Playback alone confirms the [switch](TRANSITIONS.md). For example, replacing
8:1 with 8:2 can succeed while playback still reports 8:1. A client wanting
8:2 to play should select it, not repeat the replacement.

### Admission and progress

- Apply build and [access checks](ACCESS.md#d39-session-and-operation-lifetime)
  before claiming resources. Use the [single claim](OWNERSHIP.md#one-staging-owner);
  reject conflicts as busy without queuing. Check expected handles and active-ID
  deletion restrictions under the claim. Promotion uses the existing preview claim.
- Return an operation ID for accepted work. A provisional show number is not
  a handle. Keep the operation ID distinct from the installed handle and the
  playback instance. Never let an expired ID address a later operation, even
  after reset. Check owner, session and phase on every continuation.
- Report progress through preparation, publication, reconciliation and optional
  activation as applicable. Bound work per application pass and use wrap-safe
  real-time deadlines, independent of animation speed. Keep status, Stop and
  safety handling responsive. Stop suppresses pending activation, not storage.

### Publication and cancellation

| Boundary | Required storage outcome |
|---|---|
| Before issuing the journal commit marker | On abort, disconnect, expiry, revocation or failure, stop intake and drain issued I/O safely. Report **not published**. Even a verified new bank cannot advance identity or cursor. |
| Marker issued or possibly issued | Too late to promise cancellation. Report **pending** while reconciling, even if the client leaves. Never issue another create to resolve uncertainty. |
| Valid committed record confirmed by reread or recovery | Report **published** with the exact ID and generation, including tombstone generation for delete. A tombstone is not playable. |
| Recovery proves the update was never committed | Report **not published**. Preserve the previous authoritative state. |
| Deadline or fault prevents a trustworthy determination | Report **unknown**, suppress activation and block conflicting storage work until recovery. A timeout is not evidence of rollback. |

Recheck authority immediately before issuing the marker. Serialize this step
with cancellation in the application task. Keep the claim through cleanup or
transfer exclusion to recovery on fault. A late chunk or completion must not
advance another operation. Missing or damaged history is not proof of an
uncommitted tail.

Report activation separately: **not requested**, **pending**, **cancelled**,
**failed** (with reason) or **activated**. For explicit install-and-play,
retain the claim after confirmed publication through the switch. Recheck
permission and the exact handle before handoff. Failure cannot undo publication.
Promotion alone leaves the preview running. Activation means VM handoff, not
proof of visible light.

### Lost replies

Keep a bounded static result history separate from staging. Querying a result
never repeats work. After reconnect only the initiating principal with current
permission may read its retained result; a new session cannot resume the upload.
An expired or reset-away result means **unavailable**, not **not published**.
Recover the catalogue before reconciling. If the operation ID was also lost,
or the catalogue cannot establish the outcome, surface uncertainty for human
review. Neither a matching name nor identical image bytes prove which create
succeeded. Do not retry automatically. This is not exactly-once delivery across
reset. Token encoding, retention limits and request deduplication remain open.

### Acceptance cases (planned)

Run each case with both transports as initiator and the other as competitor:

- Race two creates. Admit one; reject the other without reserving a second ID.
  Abort after bank verification. Assert unchanged cursor and generation, then
  inject a late chunk during the next upload.
- Revoke permission immediately before and after marker issue. Expect no
  publication before; after, reconcile without activation. Inject a torn marker,
  a committed marker with lost reply and an unreadable journal separately.
- Lose the final response, reconnect and query as the owner and as another
  administrator. Expire the result and reset the device. Verify no duplicate
  create, stale token reuse or inference of failure from missing status.
- Stop between publication and handoff. Expect published storage and cancelled
  activation. Separately reject the switch and verify the new handle remains
  installed without silently retargeting the old VM or boot selection.

## D59 — Upload transactions and retries

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230232953).
Use one sequential transfer for create,
replace and staged RAM preview. Promotion consumes the immutable preview
without another upload. These rules apply only to freshly authenticated,
authorized requests, never to replayed messages.

1. **Begin.** Bind a client request number to the session, intent, exact
   image length, expected integrity value and all options (including the
   target handle for replace). Reject lengths outside 1–8192 bytes before
   claiming staging. No persistent write is needed to receive the image.
2. **Data.** Start at offset zero. Accept a nonempty chunk only within the
   advertised chunk limit and remaining length. Check offset before subtracting
   it from length. Advance the next expected offset only after copying the
   entire authenticated chunk into staging. Acknowledge the next offset,
   not durable storage.
3. **Finish.** Require the exact declared length. An early Finish reports the
   missing offset and leaves intake open. A complete Finish seals staging
   once. Check declared integrity and run full V3-C1 validation before any
   bank preparation or preview use. Failure ends the transfer without
   publication. Success proceeds under D58 or retains a staged preview.

### Retry within the initiating session

Keep one Begin receipt and a strictly increasing request-number high-water
mark per bounded session. Consume each fresh authorized Begin number even
on rejection. Pin the accepted receipt while its upload is outstanding:
check that receipt before the high-water mark. Reject any other fresh Begin
from that session as busy without evicting the pinned receipt. A consumed
number without a receipt is stale, never a new attempt. Never wrap; require a new session at
exhaustion. Request numbers are not authentication or anti-replay counters.

| Fresh request after a lost reply | Manager action |
|---|---|
| Same Begin number and identical options | Return the retained receipt or operation ID, not a second reservation. Changed options conflict. Older or evicted numbers are stale. |
| Data wholly below the next offset while receiving | Compare against staged bytes. Acknowledge the current offset only on an exact match. |
| Gap, partial overlap, conflicting bytes or invalid size | Reject without changing staging or progress. Report the expected offset to the owner. |
| Repeated Finish after sealing | Return current status or retained outcome, never validate, publish or activate twice. Reject further Data. |
| Repeated Abort | Report cancellation progress or the D58 outcome. Never undo publication. |

Only newly accepted bytes refresh the receive idle deadline. Bound total
transfer time independently. After disconnect do not resume or transfer
ownership. Use D58 result lookup and reconciliation, not a fresh Begin as
a substitute for a missing reply. Session reset invalidates old requests.

**Planned checks:** lose each acknowledgement in turn on both transports.
Exercise changed Begin options, stale numbers after eviction, oversized and
zero-length chunks, offset overflow, duplicate and overlapping ranges,
early and repeated Finish, invalid final CRC and expiry under duplicate
traffic. Assert at most one reservation, publication and requested activation
per accepted Begin. Measure receipt storage and worst-case chunk comparison
time before choosing limits. No wire encoding or timeout values are frozen.

## D60 — Catalogue reads

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230257526).
Give HTTP and XMUP the same bounded view of
committed installations. Keep legacy entries in their own read-only namespace.
A preview, reservation or unpublished bank never occupies a catalogue row.

- **List** live IDs in ascending numeric order, starting at 1. Return the
  current handle, display name, image version, canvas pixel count, byte length
  and verification state. Skip unused IDs and tombstones. Keep quarantined
  live IDs visible with a fault and mark untrusted fields unavailable.
- **Inspect** by ID returns the current handle and details, or not found.
  Reject 0 and values above 256. Never substitute a newer handle in a command
  based on an earlier inspection. Metadata alone is **unverified**; it does
  not prove image integrity, compatibility or permission to play.
- **Playback status** is separate. Match both ID and generation when marking
  the active row. If 8:1 is playing and 8:2 is installed, show 8:1 as
  superseded, not 8:2 as playing.

### Page consistency

Bound rows, encoded bytes and IDs examined per page. Scan cooperatively under
the shared claim, releasing it after each page. Never hold a claim while a
client decides whether to continue. Return busy on contention. A continuation
identifies the first unexamined ID and a session-bound catalogue revision.
Advance even across empty ranges; only an explicit end means completion.
Never skip a row that did not fit. Require capacity for at least one maximum
row or reject the request. End after ID 256 without wrapping.

Invalidate continuations when membership, a handle or listed metadata changes
(including rename or quarantine), on recovery or on session loss. Never reuse
a revision within a session. This is a volatile view identifier, not a new
persistent generation. Playback changes alone do not invalidate pages.
On stale continuation discard the partial list and restart; on busy retry
the same page within a bounded retry budget. Report unavailable history or
I/O failure as an error, never as an empty catalogue. Refresh per
[R42](MOBILE_MANAGER.md), including after rename.

**Planned checks:** compare both transports with empty, sparse and full
catalogues, duplicate names, maximum UTF-8 names and IDs 255–256. Exercise
empty intermediate pages, a row crossing the byte limit, contention, rename,
replacement and deletion between pages, reconnect, quarantine and read
failure. Require each live ID exactly once in a completed traversal and
no mixed revisions. Measure page latency and scratch space before fixing limits.

## D61 — Catalogue navigation

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230278416).
Next and Previous select a different
catalogue ID, not another generation of the same ID. Restart and explicit
selection remain separate commands. Use the same numeric order as D60.

| State at admission | Next | Previous |
|---|---|---|
| Stopped, no active source | Start at 1 | Start at 256 |
| Playing or paused at catalogue ID N | Start immediately above N, wrapping 256 to 1 | Start immediately below N, wrapping 1 to 256 |
| Superseded catalogue instance | Use its ID as the same exclusive starting point | Likewise |
| Preview owns staging or another operation holds the claim | Busy | Busy |
| Active legacy source | Require explicit catalogue selection | Require explicit catalogue selection |

Identify the expected playback instance (or stopped state) at admission.
Reject a stale starting state rather than advancing from someone else's
selection. The active ID is a position, not authority to reload a stale
handle. Keep [legacy controls](COMPATIBILITY.md#old-wire-requests) separate.

Hold [one claim](OWNERSHIP.md#one-staging-owner) through search and switch.
Visit at most 255 other IDs with an active catalogue source, or 256 from
stopped. Skip gaps, tombstones, quarantined entries and candidates that
fail validation or compatibility. Validate the authoritative bank, not
just the list metadata. Stop on I/O error, uncertain history, deadline,
cancellation or lost authority; none means an empty catalogue.

If no alternative qualifies, return **no candidate** without restarting,
resuming or fading the current show. Otherwise bind the first qualifying
handle and follow [D50](TRANSITIONS.md), starting at the beginning even
when leaving a paused show. Report the selected handle and switch outcome.
Never continue scanning after initiating a switch. Do not retry a relative
command automatically after a lost response; refresh playback status.

**Planned checks:** traverse sparse IDs 1, 8 and 256 in both directions
from stopped and across wrap. With only 8:2 installed and 8:1 paused,
expect no candidate and unchanged playback. Add an invalid neighbour, then
a valid one; distinguish skipping the invalid image from stopping on a read
fault. Race a stale request against a completed switch, and Stop against a
scan. Verify bounded work, no delayed activation and no boot changes.

## D62 — Catalogue rename

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230297017).
Rename is an explicit, durable administrator
operation on one installed handle. It changes neither image bytes nor
generation. It does not save unrelated RAM edits, restart playback or change
boot selection. Legacy entries and RAM previews have no catalogue rename.

Require the expected handle **and** the session-bound D60 catalogue revision
returned by List or Inspect. Check both under the exclusive claim before
writing. The handle catches replacement; the revision catches a competing
rename of the same generation. An unrelated catalogue change can also force
a refresh. Accept this cost instead of maintaining per-entry name counters.
On conflict, inspect again and ask the caller to confirm the new intent.

- Require 1–31 bytes of valid UTF-8, excluding the stored terminator. Reject
  control characters (U+0000–001F and U+007F–009F), malformed input and
  overflow rather than truncating. Preserve bytes and allow duplicate names.
- After all preconditions pass, an identical byte sequence succeeds without
  a write or revision change. Otherwise commit only the name override in the
  settings journal, keyed by full handle. Recheck authority before commit.
  Apply D58 cancellation and reconciliation to that journal's commit marker,
  not the identity journal. Publish the name and invalidate old continuations
  together after confirmation. Block affected reads during uncertain recovery.
- A matching active handle may display the new name without reloading the VM.
  Never relabel a superseded instance. A replacement or reused ID does not
  inherit an older handle's override. Use the incoming installation name or
  the D06 generated default. Never change identity history to recover a name.

**Planned checks:** race two administrators from the same revision; only
the first changed name wins. Test identical input, duplicate names, 31 and
32 bytes with multibyte characters, embedded NUL, malformed UTF-8, replacement
and reuse. Interrupt the name commit and compaction; under the power-cut
model recover the old or new complete name, never a partial name or changes
to image, boot handle or unsaved controls.

## D63 — Saving live parameters

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230334592).
Save the complete set of up to eight
[D53 controls](PARAMETERS.md) for the active installed v3 handle as one
unit. Do not include name, placement, global speed, device brightness,
installation settings or boot selection. Saving does not restart playback.

1. An administrator supplies the exact handle, playback instance and observed
   parameter revision. Under the exclusive claim, validate the target and
   copy the requested values at a clean D53 boundary into static storage.
   Reject stale, preview, superseded or undeclared targets. Never capture
   transient rendered values such as power-limited gain.
2. Keep the snapshot immutable. Later live edits may proceed under D53.
   Before issuing the settings commit marker recheck permission, handle
   and instance. If playback stopped or changed, cancel before issuance.
   A later parameter edit alone does not retarget or cancel the save.
   Follow D58 for cancellation, uncertainty and result lookup.
3. Confirm the whole record before updating the saved baseline. Return the
   captured revision, not the latest live revision. Never overwrite RAM edits
   on completion. Compare current values with the confirmed baseline to
   report unsaved differences. Skip a write for an identical baseline.
   If publication is uncertain, report baseline unknown and block Save and
   Revert for that handle until reconciliation.

For example, Save captures gain 120 at revision 7. A slider changes it to
140 at revision 8 before commit. Success saves 120, leaves 140 playing and
reports unsaved changes. Revert now restores 120. Reject Revert as busy
while the save is pending so it cannot load a moving baseline.

Reset to image defaults changes RAM only. Explicitly saving those defaults
when an override exists commits a checked reset record for the whole set;
recovery must not revive the older override. Distinguish no override from
corrupt saved data. Never load a partial set or inherit one across generations.

**Planned checks:** race edits over both transports against Save, Stop and
revocation on either side of marker issuance. Cut power during save, reset
publication and compaction. Check that recovery selects one complete set,
unchanged saves cause no write and unrelated settings remain untouched.

## D64 — Show playback defaults

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230355405).
Group three show-wide settings for an
installed v3 handle: playback speed, requested show brightness and canvas
placement. Keep these separate from D63 effect controls, the installation's
orientation and brightness ceiling, transition policy and boot selection.

- **Speed:** use [D07–D08](EXECUTION_MODEL.md#playback-d07d09), 1–1000%,
  default 100%. Preserve phase. Zero is not pause.
- **Brightness:** save the requested show gain, never the transient output
  after fading or limiting. Reapply the current [device ceiling and power
  limits](POWER_MANAGEMENT.md) on every frame. Saving cannot raise either.
- **Placement:** default to offset zero. Check the entire canvas against the
  confirmed chain before applying. Never silently crop, scale or move it.
  Clear unused pixels in the next full-chain frame, including the old span.

An operator may edit one or more fields in RAM. Require the exact current
handle, playback instance and a playback-settings revision independent of
the D53 parameter revision. Validate the resulting group together at a clean
application boundary. Reject the whole edit on invalid placement or stale
state. Apply without restarting or modifying an in-flight frame. Pause keeps
animation time frozen while brightness and placement edits remain visible.

An administrator explicitly saves **all three** requested values together.
Show the complete group before confirmation. Use D63 snapshot, revision,
Revert and reset rules with a separate settings record. Never include a
pending effect edit or change another generation's defaults. Restart or
reselection reloads validated saved values. If a changed installation no
longer fits the saved placement, reject activation rather than moving the
show. Allow an administrator to clear this group's saved overrides for an
inactive exact handle after checking the observed saved record revision;
otherwise an invalid placement could prevent its own repair. This reset
does not activate the show or alter installation settings.

**Planned checks:** edit speed and an out-of-range offset together; neither
changes. Move a paused canvas and check both exposed ends for stale pixels.
Save under active current limiting and verify the requested gain survives,
not the limited output. Race a save against a D53 edit and verify separate
baselines. Shorten the configured chain, reject an incompatible placement,
clear that handle's overrides and revalidate canvas fit before selection.

## D65 — Boot selection

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230378747).
Distinguish a fixed show that follows its
saved defaults from a startup snapshot that preserves a chosen configuration.
Only an explicit administrator action changes the boot record. Setting boot
does not switch playback. Playing, stopping, installing, navigating and
saving D63 or D64 never select a boot target.

| Mode | Stored selection | On startup or explicit selector 0 |
|---|---|---|
| Off (factory default) | No target | Request dark output under D31. |
| Fixed show | Exact catalogue handle | Load that generation with its latest valid saved D63 and D64 values, using defaults for absent overrides. |
| Last explicitly saved configuration | Exact handle plus a copy of the resolved, saved D63 and D64 values at Set Boot | Use the captured values, independent of later edits, saves or compaction. Start at the beginning, not the last animation position. |

For example, set boot when saved speed is 80% and a temporary slider reads
120%. Later save 150% for the same handle. Fixed starts at 150%; the snapshot
starts at 80%. Neither captures 120%. A normal selection by handle still
uses the current saved defaults. Show the startup values and current saved
baseline separately; loading a snapshot never rewrites that baseline.

- Show the resolved selection before confirmation. Require the observed boot
  revision and, for a snapshot, the observed saved settings revisions. Under
  the exclusive claim, reject stale input, validate the exact target against
  the saved installation and recheck authority before publication. Off needs
  no playable target. Reject preview, volatile legacy references and selector
  0 as stored targets. Never resolve a reference recursively.
- Publish one complete boot record under D58 settings-journal rules. Store
  snapshot values inline, not references to reclaimable records. Never copy
  installation settings, safety limits, credentials, pause state or VM time.
  Include the extra record size in journal sizing and compaction tests.
- At startup follow [D31](COMPATIBILITY.md#d31-safe-installation-defaults).
  Revalidate the handle, image, values and placement under current safety
  limits. Replacement or deletion leaves a stale target, never a retargeted
  one. On startup failure remain dark and manageable; report the cause.
  A failed manual selection of a non-off target follows normal switch
  rejection rules and does not interrupt an otherwise safe active show.

**Planned checks:** compare both modes after unsaved and saved edits, rename,
replacement, deletion, ID reuse and a chain resize. Test stale confirmation,
selector 0 with Off, corrupt records and power cuts during publication and
compaction. Require an intact old or new record under the cut model, never
mixed values or automatic fallback to another show.

## D66 — Installation changes

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230407787).
Treat physical length, orientation, qualified
refresh and the complete [D31 safety configuration](COMPATIBILITY.md#d31-safe-installation-defaults)
as one installation record. Keep device name, D65 boot selection, show
settings and credentials separate. Only administrators may stage, revert,
reset or save installation changes. Never infer connected hardware from a
saved record after a physical change.

1. **Stage in RAM.** Check the observed installation revision and validate
   the complete candidate. Report invalid fields without partially applying
   them. Staging alone neither changes output nor writes storage. A draft
   cannot authorize color on a longer chain or relax a saved limit.
2. **Enter maintenance.** Before changing hardware or applying a different
   installation, explicitly save and confirm D65 Off. Under the exclusive
   claim recheck Off and block competing activation and boot changes through
   clear and publication. Stop playback, cancel
   pending activation and require a confirmed full clear of the old known
   extent before disconnecting pixels. With unknown extent follow D31;
   never guess. Off prevents automatic startup, not manual playback.
3. **Disarm before physical changes.** Explicitly save an uncommissioned
   installation and confirm it is durable before changing the connected
   hardware. This prevents a reset from restoring old limits on new hardware.
   While disarmed deny color and non-Off boot settings even after restart.
   A RAM-only reset is not durable disarming.
   Keep the old clear extent available for the resize check; if lost, require
   the administrator to reconfirm the full extent. Physical work requires
   separate authorization.
4. **Save and verify.** Under the exclusive claim, inhibit activation,
   recheck revisions, authority, confirmed hardware and the complete safety
   profile. Require a full black transmission through reset-low over the
   larger confirmed old/new extent before committing a resize. A controller
   cannot clear disconnected pixels. Recheck authority before issuing the
   commit marker. Publish the entire installation under D58 settings-journal
   rules. Keep color inhibited on uncertain publication or failed clear.
5. **Resume explicitly.** Require a verified installation matching the
   hardware and all D31 gates. Do not restart playback or restore a previous
   boot target automatically. Revert discards a draft; it cannot undo a
   durable disarm. Re-enabling automatic startup requires a separate Set Boot.

For a settings-only change with unchanged hardware, omit disarming but keep
the Off, stop, validation and clear gates. Avoid rewriting an unchanged
record. A failed operation never implies that physical output is dark.

**Planned checks:** simulate power loss before and after disarm and during
recommissioning, failed clears, stale revisions, competing Play or Set Boot,
invalid idle budget and 512→20 and 20→512 changes. Require no automatic
color after maintenance starts with confirmed Off, no manual color while
disarmed and no mix of old calibration with new length.

## D67 — Settings journal recovery

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230431652).
Use one logical settings journal with two
independently erasable regions, separate from the D35 identity journal,
image banks, legacy data and credentials. Only the settings writer modifies
these regions. A settings record never creates, deletes or retargets a show.

| Key | One complete value per committed update |
|---|---|
| Installation | D66 commissioned profile or explicit disarm |
| Boot | D65 Off, fixed handle or complete snapshot |
| Device name | Display name, independent of controller identity |
| Name + exact handle | D62 override |
| Parameters + exact handle | D63 set or explicit reset |
| Playback + exact handle | D64 group or explicit reset |

### Publication and compaction

Serialize with the shared claim. Append one versioned record per changed
group with checked key, sequence, length, payload and integrity check.
Verify the body, issue the final marker last and reread under D58. Never
reuse a torn slot. Use strictly increasing non-wrapping update sequences;
retain the last committed sequence per key as its saved revision. A reset
is a value, not removal of revision history for a current key.

Before running out of space, build a complete checkpoint in the other
region. Preserve revisions, sequence high-water mark, explicit resets,
Off, disarm and stale boot references. Drop obsolete per-show keys only
when recovered D35 history proves their generations superseded or deleted.
Quarantine alone is not deletion. Verify and commit the new checkpoint
with a higher non-wrapping checkpoint sequence before reclaiming the old
region. A copy does not count as a user edit. Bound all work per pass.

### Recovery and failure

Select the newest proven complete checkpoint and replay contiguous committed
updates. A demonstrably uncommitted tail leaves the previous state. If
committed history may be missing or damaged, **do not fall back** to an
older profile, boot target or override. In particular a torn recommissioning
after confirmed disarm must recover disarmed, never the pre-maintenance
profile. On ambiguous authority inhibit color and settings mutation, report
the fault and retain diagnostics. Blank media does not authorize formatting.
A complete rollback to consistent older bytes is not detectable from this
journal alone.

**Planned gates:** prove each region fits three per-show keys for all 256
IDs (768 values), all global keys, checkpoint overhead and room for the
largest next update, including worst-case retained keys during replacement.
Check capacity before accepting a mutation that would exceed it. Budget
wear, static scratch and scan time before assigning addresses. Inject cuts
through append, reset, checkpoint publication and reclamation. Separately
test committed corruption, missing sequences, exhaustion and failed reads.
Require unchanged identity history and no resurrection of cleared settings.

## D68 — Catalogue image banks

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230457227).
Keep the portable V3-C1 file byte-for-byte
intact. Give each catalogue ID two independent banks. Derive their ranges
from the approved storage map and checked ID, never from uploaded offsets
or on-media addresses. The [planning envelope](RESOURCE_BUDGET.md) is three
4 KiB sectors per bank, not an address assignment:

| Relative sectors | Purpose |
|---|---|
| 0 | Installation descriptor and final bank-ready marker |
| 1–2 | Exact image bytes from offset zero of sector 1, at most 8192 bytes |

Keep unused payload space erased and outside the image length. The descriptor
binds storage format version, ID, generation, bank side, initial display name,
image length and image integrity reference. Protect the descriptor separately
and bind its integrity reference in the D35 journal record. Rename uses D62,
not a descriptor rewrite. The ready marker means **prepared**, not published.

### Prepare and publish

1. Under the exclusive claim, resolve the authoritative identity. For a live
   entry use only its opposite bank. For a proven unused ID or committed
   tombstone neither bank is live; choose A deterministically. Never choose
   by comparing bank generations. Refuse ambiguous history.
2. Check the complete erase and program ranges against the writer allowlist.
   Erase and verify the target, write the descriptor body and exact payload,
   then read back in bounded chunks. Compare every image byte against the
   immutable validated staging or promotion image and verify descriptor,
   bounds and integrity. No third image buffer is required.
3. Write the ready marker last and reread it. Only then publish through
   the [D35 identity journal](OWNERSHIP.md#identity-journal) under D58.
   A cancelled attempt may leave a ready orphan. Never adopt it on restart,
   even if it matches the next expected generation. Deletion publishes a
   tombstone without erasing either bank; it is not secure erasure.
4. On load require the journal-selected side, matching descriptor and ready
   marker. Check exact image integrity and full V3-C1 acceptance before
   activation. Quarantine mismatches; do not substitute the other bank.

**Planned checks:** exercise IDs 1 and 256, maximum payload and one byte
over, swapped descriptors, changed initial names, torn markers, orphaned
banks and reuse after deletion. Inject cuts before and after each publication
boundary. Verify the active bank, neighbouring IDs and protected regions
remain untouched. Verify the full 6 MiB candidate against occupied sectors,
journal budgets and hardware protection before assigning addresses or
freezing field widths, integrity algorithms or marker encodings.

## D69 — NOR writer isolation

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230482959).
Keep the existing default read-only build
and library reader free of NOR writers. Define a separate future management
profile, not an extension of legacy provisioning or recovery builds. No
profile or hardware permissions change in Phase 0.

| Component | Permitted mutation in the future management profile |
|---|---|
| Catalogue bank writer | Only the D68 target bank selected under the live claim |
| Identity journal writer | Only D35 append, checkpoint and reclamation destinations |
| Settings journal writer | Only D67 append, checkpoint and reclamation destinations |
| Transports, loader, playback, VM and ordinary readers | None |

Use one reviewed, versioned storage map. Give each writer logical targets,
not caller-supplied physical addresses. Keep legacy boot and library banks
(including blank 8B), scratch, recovery data, credentials and unassigned
space outside all three allowlists. No raw write service, chip erase,
status-register write or protection change. An administrator cannot bypass
these limits.

Before the first mutation validate the whole operation plan. At dispatch
recheck the claim, writer, phase, target and actual physical footprint of
each command. Reject zero length, overflow, unaligned erase, page-crossing
program commands and any range extending beyond its single authorized
destination. Split valid logical writes at page boundaries before dispatch.
Never round an erase outward or reclaim the last authoritative checkpoint.
Reject a stale callback before it can schedule another command.

**Map qualification remains open.** Reconcile preserved contents and backups
with erase geometry and the exact device's protection table, including
BP/SEC/TB and applicable complement settings. Record hardware protection
separately from software exclusion. Unknown layout, unverified protection
or a conflict with required preservation blocks mutation; do not unlock
or relocate data automatically.

**Planned checks:** extend linked-image checks per profile, excluding legacy
maintenance entry points from management and all mutating paths from reader
builds. In a host NOR model, exercise both ends of each region, adjacent
sectors, page wrap, arithmetic overflow, wrong writer, stale claim, active
bank and protected targets. Assert rejected plans issue no mutating command
and faults mid-operation prevent subsequent unauthorized commands. Compare
all untouched regions against the initial model. No board tests authorized.

## D70 — Storage fault handling

[Approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230505523).
Report catalogue availability, settings
authority, write eligibility and output safety separately. A failed read
does not by itself prove corruption. A valid RAM image does not by itself
authorize color. Apply all relevant restrictions together.

| Condition | Manager response |
|---|---|
| Startup recovery incomplete | Report recovering, not an empty catalogue. Hold mutations and startup activation until the required checks complete. |
| Proven bank mismatch with intact identity history | Quarantine that handle. Keep the fault visible and allow selection of other verified candidates. Never try the older bank. |
| Identity history missing or ambiguous | Disable catalogue reads, selection and mutation that depend on that history. Never infer a new namespace from bank scans. |
| NOR timeout or uncertain command completion | Block conflicting I/O, invalidate stale completions and reconcile under D58. Do not retry a mutation automatically. |
| Writer map or protection not qualified | Refuse writes. Allow only independently validated reads and playback under the normal safety gates. |
| Settings authority ambiguous, installation unsafe or disarmed | Inhibit color from every source, including RAM. Follow D31 clearing rules and report unconfirmed output if the clear cannot be verified. |

### Playback during recovery

A storage-only fault during playback may leave the immutable D32 instance
running **only** while the application still has a trusted commissioned
profile, intact playback state and working safety enforcement. Keep Stop
and safety intervention available. Do not reload from a failed source.
Loss of settings authority takes precedence over RAM continuity. A cold
start cannot rely on a previous run's RAM state.

For example, a timeout reading the next show leaves the current safe show
running and reports a read error, not “no candidate”. Evidence that the
committed installation profile is untrustworthy instead requires a safe
stop, even when the current image is intact.

### Return to service

Use bounded cooperative recovery under the shared claim. Recheck affected
authority and invalidate stale catalogue views before lifting restrictions.
A successful probe alone cannot resolve a pending commit or restore lost
history. Recovery does not resume a cancelled switch or restart a stopped
show. Never auto-format, alter protection or repair from a guessed bank.

**Planned checks:** inject each fault at startup and during playback, then
combine a bank fault with loss of settings authority. Verify status and Stop
remain responsive, no unsafe output is authorized, unrelated valid entries
survive isolated quarantine and recovery never replays a pending mutation.

## Phase 0 storage gates

[D71](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230532867) completes the SM-C1 behavioral
specification only. It does not assign physical addresses, freeze wire or
media formats, or authorize implementation, migration or board operations.
The following cross-contract checks are planned, not baseline test results.

| Area | Combined acceptance case |
|---|---|
| D58–D59 | Lose Finish and the publication reply across a session change. Reconcile one installation without resuming or replaying it. |
| D60–D62 | Rename between pages, then replace during playback. Reject the old view, preserve the old instance and navigate by ID without reloading it. |
| D63–D65 | Save while editing, capture startup defaults and edit again. Distinguish live, saved and boot values after restart. |
| D66–D67 | Cut power during recommissioning and compaction. Preserve confirmed disarm until a complete new installation commits. |
| D68–D70 | Cut power after bank preparation but before journal publication, then inject read and safety faults. Never adopt an orphan or continue color without trusted limits. |

[D32–D35](OWNERSHIP.md) settle image ownership, staging, generation scope and
journal authority. Bank headers alone cannot establish the latest identity.
Never substitute an older generation for a missing or damaged current one.

Before freezing the implementation:

- Measure SRAM and navigation latency, including a full 256-ID scan.
- Exercise competing requests, preview return and consecutive replacements.
- Verify journal sizing, wear and erase isolation. Simulate interrupted
  publication and compaction separately from loss of committed history.
  See the [acceptance cases](OWNERSHIP.md#cost-and-acceptance-gates).

## Startup and settings (D14, D16)

See the [commissioning rules](COMPATIBILITY.md#d31-safe-installation-defaults)
for unknown lengths, reset and failed clears. Recover storage and settings,
clear the confirmed chain, then validate the selected
image and hardware compatibility. ID 0 resolves to boot selection, never a
physical slot. Support off, fixed show (normal configured mode) and last
explicitly saved configuration. No playlist startup.
Missing, stale, corrupt or incompatible selections must not start arbitrary
alternatives. Remain dark and manageable; report the fault. For catalogue shows,
activate only the bank bound by the [authoritative journal record](OWNERSHIP.md#identity-journal).
Never fall back to an older bank.

Separate installation settings (chain, orientation, safety, device name,
boot and refresh) from show overrides (name, placement, speed, brightness,
effect parameters). Apply in RAM, revert to saved values, or reset to factory
defaults in RAM. Save settings and set boot explicitly. Never save animation
position, pause state, preview, counters or slider changes automatically.
Use independent erase units and append versioned, typed records with sequence,
length, payload, CRC and final commit marker. Verify before commit, skip unchanged
values and preserve the last valid configuration through interrupted compaction.

## Compatibility and authority (D17, D20)

Retain read-only v1/v2 readers and timing, including legacy multi-entry shows.
Use a separate read-only namespace, not catalogue IDs or prototype 9/10 aliases.
Preserve A4, B3, library 8A/8B and recovery data. Unknown layouts restrict
operation; never auto-format, convert or erase. Before any migration reconcile
actual contents, backups, erase boundaries and hardware protection coverage.
Keep old wire formats without bypassing generation checks or truncating IDs.
[D30](COMPATIBILITY.md#old-wire-requests) disables old controls by default.

The current read-only profile stays read-only. In a future management build
only dedicated writers may modify separately allowlisted installation and
settings regions. Validate entire ranges including erase units. No raw writes,
chip erase, protection changes or direct mutation from transports, playback
or loader. Enforce profile restrictions at link time and access checks at runtime.

- Viewer: discover, inspect, list and read status.
- Operator: also control playback, adjust runtime settings and preview.
- Administrator: also install, replace, delete and persist settings or boot.

A role never overrides build restrictions or hardware authorization. Apply
[D36–D42](ACCESS.md) to both transports. Specify the mechanisms for
authentication, revocation, message protection and legacy client permissions
before enabling management. LAN access is not authorization. No operations on
physical storage are authorized by these decisions.
