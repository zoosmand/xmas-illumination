# Scenario Engine 2.0 requirements

[Decision register](DECISIONS.md) · [Roadmap](../SCENARIO_ENGINE_V2_PLAN.md)

The following requirements define the intended RET6 design, not capabilities
of installed firmware. A target still needs measurement; proposed items below
are not release commitments.

| ID | Required outcome |
|---|---|
| R01 | Support 1–512 physical WS2812 pixels. |
| R02 | Allow shorter scenarios; keep unused pixels black. |
| R03 | Extend image and NOR formats for patterns of 1–256 pixels. |
| R04 | Install HTTP uploads persistently. |
| R05 | Install serial uploads persistently. |
| R06 | Allocate and return a show number and generation after durable commit. |
| R07 | Provide adjustable show speed. |
| R08 | Recalculate timing live without phase jumps. |
| R09 | Preserve brightness control. |
| R10 | Maintain smooth playback within measured limits. |
| R11 | Store names and metadata. |
| R12 | Apply live playback parameters without restarting. |
| R13 | List, replace and delete installations safely. |
| R14 | Persist explicitly saved defaults. |
| R15 | Preview in RAM independently of installation. |
| R16 | Configure boot selection. |
| R17 | Retain read-only v1/v2 playback. |
| R18 | Share interpolation and rendering primitives. |
| R19 | Report playback and deadline diagnostics. |
| R20 | Install new shows without show-specific production firmware. |
| R21 | Limit estimated current on every output path. |
| R22 | Divide the canvas into independent segments. |
| R23 | Configure position, length and direction. |
| R24 | Repeat patterns. |
| R25 | Mirror patterns. |
| R26 | Animate segments concurrently. |
| R30 | Adjust scenario-specific parameters live; define typed ranges before freezing the format. |
| R32 | Generate motion procedurally from shared primitives. |
| R33 | Support deterministic seeded effects. |
| R34a | Pause, resume, stop, restart and navigate shows. |
| R35 | Contain execution faults without losing management access. |
| R37 | Manage playback from one local HTML file on Android and iOS. |
| R38 | Discover compatible controllers on demand; support manual connection. |
| R39a | Identify devices by configurable name. |
| R42 | List installed scenarios through a read-only HTTP operation and the mobile UI. |

## Reviewed scope

[Issue #196](https://github.com/zoosmand/xmas-illumination/issues/196) records
the scope review. The option letters refer to the [feature comparisons](FUTURE_FEATURES.md).

| ID | Choice | Outcome |
|---|---|---|
| R27 | A | Reject overlapping layers and blending. Animate disjoint segments of one scenario. |
| R28 | B | Switch immediately or fade through black after successful validation. |
| R29 | A | Manual selection only. Defer playlist execution, ordering and repeat rules. |
| R31 | B | Support one optional embedded palette, indexed colors and cycling. |
| R34b | A | Keep R34a controls; defer seeking and checkpoints. |
| R36 | B | Add a visual desktop simulator sharing the portable engine. |
| R39b | B | Derive a stable controller identity from the factory UID, independent of R39a. |
| R40 | B | Report standard capabilities and versions read-only over XMUP and HTTP. |
| R41 | A | Keep the mobile manager stateless across sessions. |
