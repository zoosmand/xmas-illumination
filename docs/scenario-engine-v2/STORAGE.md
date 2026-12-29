# Installation, recovery and access

[Decisions](DECISIONS.md) · [Resource limits](RESOURCE_BUDGET.md)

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
ID and generation. On restart select the newest valid committed state;
a committed deletion outranks older images. Preserve the last valid state on
failure. Test power cuts at every boundary in simulation before hardware use.

Install without playing by default. Explicit install-and-play must distinguish
storage success from activation failure. Keep the active executable unchanged
during replacement until explicit reload. Reject deletion of a playing show.
Define stop and reload behavior for a superseded active handle before release.

For [show switches](EXECUTION_MODEL.md#switching-shows-d24), read NOR data
into bounded RAM staging and validate before disturbing playback. Preserve
the active data on rejection, including when staging space is unavailable.
This does not settle full-image caching versus pinned streaming.

RAM preview uses the same validation, no catalogue ID and no NOR writes.
Support upload, play, live adjustment, discard, return to the previous show
and authorized promotion to a permanent installation. Revalidate the previous
handle on return. Preview cannot boot and disappears on restart.

## Phase 0 storage gates

- **Active image ownership:** if playback streams bank A and a replacement
  commits bank B, another replacement could erase A while it is still in use.
  Choose between an independent RAM copy and pinning the executing bank
  (reject conflicting writes until release). Test two consecutive replacements
  without reloading and verify the original playback remains intact.
- **Staging arbitration:** define ownership, priority and deterministic busy
  or retry behavior for show switches (including Next/Previous), RAM preview
  and uploads. Test navigation during an upload and during preview under the
  [two-image budget](RESOURCE_BUDGET.md); do not assume a third image buffer.
- **Navigation:** scan at most one catalogue pass per request. At the proposed
  maximum, 256 × 8 KiB could require 2 MiB of reads plus CRC and validation.
  Bound reads, CRC and validation work per cooperative pass while playback
  continues. Decide whether to cache invalidity by ID and generation, how to
  invalidate on replacement and how to distinguish transient read failures.
- **Generation scope:** decide between per-ID and catalogue-wide counters.
  Specify durable counter and tombstone storage, exhaustion behavior and
  recovery after erasure. Test deletion, interrupted reclamation, restart and
  ID reuse. Prove that reconstruction cannot revive a stale handle before
  relying on bank records alone.

## Startup and settings (D14, D16)

See the [commissioning rules](COMPATIBILITY.md#d31-safe-installation-defaults)
for unknown lengths, reset and failed clears. Recover storage and settings,
clear the confirmed chain, then validate the selected
image and hardware compatibility. ID 0 resolves to boot selection, never a
physical slot. Support off, fixed show (normal configured mode) and last
explicitly saved configuration. No playlist startup.
Missing, stale, corrupt or incompatible selections must not start arbitrary
alternatives. Remain dark and manageable; report the fault. Only recover an
older bank if it satisfies the requested identity and validation rules.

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
[D36–D39](ACCESS.md) to both transports. Specify the mechanisms for
authentication, revocation, transport protection and legacy client permissions
before enabling management. LAN access is not authorization. No operations on
physical storage are authorized by these decisions.
