# Scenario Engine 2.0 feature comparisons

[Scope decisions](REQUIREMENTS.md#reviewed-scope) · [Roadmap](../SCENARIO_ENGINE_V2_PLAN.md)

The selected option defines scope, not installed behavior. ✓ means included
in that option; — means excluded. Other options are comparisons, not planned
upgrades. Revisit deferred features after the firmware is stable and reliable.

## R27 — Layers (A)

| Option | Rendering model |
|---|---|
| A | One active scenario with non-overlapping segments |
| B | Overlap with replace and additive blending |
| C | B plus alpha and per-channel maximum |
| D | Full compositing with masks and arbitrary blending |

Overlapping layers were rejected. Repetition and mirroring do not require them.

## R28 — Transitions (B)

| Option | Switching model |
|---|---|
| A | Immediate replacement at a safe frame boundary |
| B | A plus configurable fade-out, black hold and fade-in |
| C | Crossfade between outgoing and incoming scenarios |
| D | Wipes, dissolves and other spatial transitions |

## R29 — Playlist execution (A)

| Feature | A — No playlist | B — Basic | C — Extended |
|---|:---:|:---:|:---:|
| Manual scenario selection | ✓ | ✓ | ✓ |
| Automatic sequential playback | — | ✓ | ✓ |
| Configurable playback duration | — | ✓ | ✓ |
| Repeat entire playlist | — | ✓ | ✓ |
| Configurable entry ordering | — | ✓ | ✓ |
| Persistent playlist in NOR | — | ✓ | ✓ |
| Multiple named playlists | — | — | ✓ |
| Random/shuffle playback | — | — | ✓ |
| Per-entry speed and brightness | — | — | ✓ |
| Per-entry transition settings | — | — | ✓ |
| Scheduled playback by time of day | — | — | — |

Time-of-day scheduling would require a reliable clock source and a separate
scope decision.

## R31 — Palettes (B)

| Feature | A — Basic | B — Embedded | C — Extended |
|---|:---:|:---:|:---:|
| Direct RGB colors | ✓ | ✓ | ✓ |
| Color interpolation | ✓ | ✓ | ✓ |
| Gradient rendering | ✓ | ✓ | ✓ |
| Scenario-defined palette | — | ✓ | ✓ |
| Indexed color references | — | ✓ | ✓ |
| Palette cycling | — | ✓ | ✓ |
| Multiple palettes per scenario | — | — | ✓ |
| Runtime palette editing | — | — | ✓ |
| Shared persistent palette library | — | — | ✓ |
| Mobile palette editor | — | — | ✓ |

## R34b — Seeking (A)

| Feature | A — Basic | B — Limited | C — Full |
|---|:---:|:---:|:---:|
| Start | ✓ | ✓ | ✓ |
| Stop | ✓ | ✓ | ✓ |
| Pause and resume | ✓ | ✓ | ✓ |
| Restart from beginning | ✓ | ✓ | ✓ |
| Next and previous scenario | ✓ | ✓ | ✓ |
| Jump to predefined checkpoints | — | ✓ | ✓ |
| Seek to arbitrary time | — | — | ✓ |
| Seek by percentage | — | — | ✓ |
| Reconstruct animation state | — | — | ✓ |
| Interactive timeline scrubbing | — | — | ✓ |

## R36 — Desktop simulator (B)

| Feature | A — Host tests | B — Basic simulator | C — Full simulator |
|---|:---:|:---:|:---:|
| Automated VM tests | ✓ | ✓ | ✓ |
| Scenario validation | ✓ | ✓ | ✓ |
| Deterministic rendering tests | ✓ | ✓ | ✓ |
| Frame comparison against references | ✓ | ✓ | ✓ |
| Visual LED strip preview | — | ✓ | ✓ |
| Configurable strip length | — | ✓ | ✓ |
| Real-time playback | — | ✓ | ✓ |
| Playback speed adjustment | — | ✓ | ✓ |
| Pause and frame stepping | — | ✓ | ✓ |
| Interactive scenario editor | — | — | ✓ |
| Visual palette editor | — | — | ✓ |
| VM instruction debugger | — | — | ✓ |
| Power consumption visualization | — | — | ✓ |
| Multiple physical strip layouts | — | — | ✓ |
| Direct upload to controller | — | — | ✓ |

## R39b — Controller identity (B)

| Feature | A — Name only | B — Hardware ID | C — Managed identity |
|---|:---:|:---:|:---:|
| Configurable device name | ✓ | ✓ | ✓ |
| Stable device identification | — | ✓ | ✓ |
| Survives DHCP changes | — | ✓ | ✓ |
| Survives device renaming | — | ✓ | ✓ |
| Survives firmware replacement | — | ✓ | ✓ |
| Distinguishes identical device names | — | ✓ | ✓ |
| Identity transferable to replacement hardware | — | — | ✓ |
| User-managed identity | — | — | ✓ |
| No additional NOR storage for identity | ✓ | ✓ | — |

## R40 — Capability reporting (B)

| Feature | A — Minimal | B — Standard | C — Extended |
|---|:---:|:---:|:---:|
| Firmware version | ✓ | ✓ | ✓ |
| Scenario engine version | ✓ | ✓ | ✓ |
| Device identity | ✓ | ✓ | ✓ |
| Protocol versions | — | ✓ | ✓ |
| Supported image formats | — | ✓ | ✓ |
| Architectural limits | — | ✓ | ✓ |
| Supported feature flags | — | ✓ | ✓ |
| Configured strip length | — | ✓ | ✓ |
| Storage capacity | — | ✓ | ✓ |
| Detailed hardware information | — | — | ✓ |
| Runtime memory statistics | — | — | ✓ |
| Rendering performance statistics | — | — | ✓ |
| Peripheral diagnostics | — | — | ✓ |
| Detailed build information | — | — | ✓ |

Runtime diagnostics remain separate from this report (R19).

## R41 — Mobile device memory (A)

| Feature | A — Stateless | B — Remember devices | C — Extended |
|---|:---:|:---:|:---:|
| Manual connection | ✓ | ✓ | ✓ |
| On-demand discovery | ✓ | ✓ | ✓ |
| Remember device identifiers | — | ✓ | ✓ |
| Remember device names | — | ✓ | ✓ |
| Remember last known addresses | — | ✓ | ✓ |
| Detect changed IP addresses through discovery | — | ✓ | ✓ |
| Forget individual devices | — | ✓ | ✓ |
| Clear remembered devices | — | ✓ | ✓ |
| Favorite devices | — | — | ✓ |
| Device grouping | — | — | ✓ |
| Export/import device lists | — | — | ✓ |
| Group playback control | — | — | ✓ |
