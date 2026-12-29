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

## Phase 0 storage gates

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
[D36–D39](ACCESS.md) to both transports. Specify the mechanisms for
authentication, revocation, transport protection and legacy client permissions
before enabling management. LAN access is not authorization. No operations on
physical storage are authorized by these decisions.
