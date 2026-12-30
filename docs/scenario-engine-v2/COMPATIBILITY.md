# Legacy clients and installation defaults (D30–D31)

[Issue #198](https://github.com/zoosmand/xmas-illumination/issues/198) · [Storage](STORAGE.md) · [Power](POWER_MANAGEMENT.md)

The maintainer approved [D30–D31](DECISIONS.md#legacy-compatibility-and-installation-defaults)
for a future Engine 2.0 build. Existing profiles are unchanged. This design grants no board permissions.
Image version, transport version and engine version are independent.

## D30: Legacy compatibility

**Preserve read-only legacy content. Disable old controls by default.**
Keeping every old command active would let a bare number select a different
object or an unauthenticated request change output. Removing the readers
would strand existing shows. Instead, expose validated legacy content to
new clients separately from the writable catalogue. Read-only describes the
media, not permission to play it.

| Reference | Meaning in the proposed manager |
|---|---|
| Legacy boot | The validated v1 boot pair, not a physical bank address. Old `0,0` means entry 0 of this source only. |
| Legacy library | A v2 show number 1–8 and zero-based entry below the validated count (maximum 16 entries). |
| Catalogue | A 16-bit ID 1–256 plus generation for actions. New selector 0 resolves configured startup, possibly off. |
| RAM preview | Volatile, no catalogue identity and never a boot target. |

Use a source tag, not reserved catalogue numbers. Show legacy source, entry
count and validity separately. Bind a new client's selection to the observed
image (including bank identity, generation and integrity data where available).
Revalidate before switching; reject changed or unavailable media rather than
following a replacement. Do not treat a legacy bank generation as a catalogue
generation. Keep legacy selection volatile; defer persistent legacy boot
references unless a stable identity across restarts is specified.

Keep the original validators, field widths, entry boundaries, effects and
post-frame waits at 100% speed. Map a 20-pixel image once at logical offset
zero, clear the remaining physical pixels and reject a chain shorter than 20.
Do not silently crop, tile, rescale or retime. Orientation and mandatory output
limits still apply. Preserve the [legacy switch and bank rules](../NOR_SHOW_LIBRARY.md#portable-playback-model-157),
including the distinction between an invalid bank and an incomplete read.
No automatic import, migration, repair or prototype show 9/10 aliases.

### Old wire requests

Keep framing and field meanings. Advertise only supported operations; reject
unsupported requests even if a client skips discovery. Never synthesize a
legacy active record by narrowing a catalogue ID or reporting preview as boot.
The following column describes a possible **opt-in** adapter, not a requirement
to ship one. Leave controls unavailable unless the security review establishes
how to authorize them and the implementation can preserve their semantics.

| Existing surface | Proposed compatibility boundary |
|---|---|
| [XMUP INFO and updater](../upload-protocol.md#requests) | Report truthful capabilities. Updater status is not playback status. No raw image, backup, update, transfer, provision or maintenance bridge to catalogue operations. |
| [XMUP LIST, SELECT, STATUS](../show-control.md#xmup-v1-extension) | Withhold bit 5 unless the whole legacy group is supported. LIST and STATUS describe only legacy records. Reject unrepresentable state. SELECT accepts only legacy references, including `0,0`; ACK is acceptance, not VM start. |
| XMUP Next (bit 1) | Advance and wrap within the active legacy image only. Reject outside legacy playback; never navigate the catalogue or promote preview. Do not replay after uncertain ACK. |
| [HTTP scenario selection](../http-api.md#post-apiv1stripscenario) | Same legacy references and asynchronous acceptance. Preserve volatile brightness and visible prefix semantics; `pixels` cannot configure chain length. Neither header nor network location grants access. |
| [HTTP RAM upload](../http-scenario-upload.md) | Only validated 512-byte v1, 20 pixels, entry 0, as explicit RAM play. Never persist, promote or change startup. Reject if preview cannot be staged safely. |
| [HTTP strip test](../http-api.md#post-apiv1striptest) | Disabled; no diagnostic bypass of output ownership or safety checks. Health and clock reads grant no control rights. |

Use existing rejection semantics where representable; otherwise leave the
operation unsupported. Reject before disturbing current playback or settings.
Do not advertise a queued request as completed. Both transports must pass the
same role, busy, validation and safety checks. Wire errors, authentication and
session handling remain separate reviews.

## D31: Safe installation defaults

**Default to off until commissioned and explicitly started.** Neither the last observed
board nor the build maximum establishes the connected length. The 5 A label,
proposed 4 A split, 20% brightness and refresh targets are not safe defaults.

| State | Required behavior |
|---|---|
| Factory, missing or invalid installation | Boot off; length, current budget and calibration unset; effective brightness ceiling zero. Inhibit color output from every source. Keep diagnostics and authorized configuration available. |
| Commissioned, no explicit startup selection | Remain off on restart. A successful install stores only; preview, play and adjustment do not implicitly save or select boot. |
| Explicit saved startup | Recover a complete valid configuration. Resolve off, fixed handle or last explicitly saved configuration, not last played. Clear and validate before light output. Stale or incompatible target: stay dark and report why, never fall back to legacy boot or the first show. |
| Factory reset in RAM | Stop output, clear the known extent and return to uncommissioned settings. No erase or implicit save. Revert or restart recovers the last valid saved settings; persisting off requires an explicit authorized save. |

Require a confirmed physical length (1–512), orientation, qualified refresh,
validated brightness ceiling, chain budget, idle and channel calibration and
limiter recovery parameters before enabling color. Verify idle load for the
whole chain and enforce the [final-frame limit](POWER_MANAGEMENT.md#required-output-path)
even during setup. A runtime adjustment cannot raise the approved safety limits.
For new shows propose normal direction, offset zero, no implicit expansion,
100% speed and dithering off. [D50](TRANSITIONS.md) sets immediate switching
as the default. A requested gain never overrides the ceiling. Qualify maximum
transition durations and electrical values separately.

**Black is a request, not proof of darkness.** With a trusted extent, require
[clear completion](RENDERING.md#mapping-d12-d18) through reset-low before
activation. Clear the larger old/new extent before committing a resize so a
restart cannot forget a lit tail. If extent is unknown, do not guess a frame
length. Inhibit color, report output unconfirmed and require confirmation of
the full extent to clear. On failed clear, retry cooperatively and keep color
inhibited. LEDs may retain a previous frame. Black cannot correct excessive
idle load; report the electrical fault and require physical correction.

## Acceptance cases for later implementation

- Keep legacy show 8 entry 5 distinct from catalogue 8. Reject entry 6 on a
  six-entry image. Test old `0,0` with new boot off and with catalogue 256
  selected. Neither 256 nor a stale handle may alias boot or legacy content.
- Compare legacy frame order and post-frame waits with the baseline; test
  Next wrap, 19/20/512 pixels, black tail, a changed bank and failed reads.
- Exercise both transports with controls disabled, insufficient permissions,
  busy staging and malformed input. Verify no switch, settings change or write.
  Check that an accepted request can still fail validation without activation.
- Simulate blank settings, interrupted saves, corrupt records, stale boot,
  reset/revert and restart after preview. Check no unsolicited play or save.
- Inject unknown length, idle over budget, arithmetic failure, DMA failure and
  restart around a 512→20 resize. Check fault status, management availability,
  full-tail clearing and no color before safety and clear gates pass.
