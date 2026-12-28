# Phase 0 decision register

[Requirements](REQUIREMENTS.md) · [Roadmap and gates](../SCENARIO_ENGINE_V2_PLAN.md)

The maintainer approved these design directions. They do not grant operational
authority, freeze binary or wire formats, or establish measured performance.

| ID | Decision | Detail |
|---|---|---|
| D01 | 256 catalogue IDs, 1–256 in 16 bits; reserve 0 for boot selection. | [Storage](STORAGE.md) |
| D02 | Target 8 KiB images in fixed sector-aligned A/B banks. | [Budget](RESOURCE_BUDGET.md) |
| D03 | One installation per upload; identity belongs to storage. | [Architecture](ARCHITECTURE.md) |
| D04 | Sequential allocation with delayed reuse. | [Storage](STORAGE.md) |
| D05 | Persistent 32-bit generations reject stale references. | [Storage](STORAGE.md) |
| D06 | UTF-8 names, independent rename and optional descriptive metadata. | [Storage](STORAGE.md) |
| D07 | Integer speed 1–1000%, default 100%. | [Execution](EXECUTION_MODEL.md) |
| D08 | Scale animation time only; preserve phase. | [Execution](EXECUTION_MODEL.md) |
| D09 | Explicit playback controls, including pause separate from speed. | [Execution](EXECUTION_MODEL.md) |
| D10 | Independent refresh, 100 FPS target and 50 FPS fallback target. | [Rendering](RENDERING.md) |
| D11 | Selectable interpolation, fractional rendering and optional dithering. | [Rendering](RENDERING.md) |
| D12 | Separate chain, canvas and pattern lengths; clear unused output. | [Rendering](RENDERING.md) |
| D13 | Install without interrupting playback unless play is requested. | [Storage](STORAGE.md) |
| D14 | Configurable startup, safe dark fallback. | [Storage](STORAGE.md) |
| D15 | Temporary RAM preview with explicit promotion. | [Storage](STORAGE.md) |
| D16 | Explicit saves in a redundant journal. | [Storage](STORAGE.md) |
| D17 | Preserve legacy content and timing; separate identity namespace. | [Storage](STORAGE.md) |
| D18 | Placement, direction, repetition, mirroring, scaling and segmentation. | [Rendering](RENDERING.md) |
| D19 | Requirements gathering complete; outstanding proposals remain distinct. | [Scope](REQUIREMENTS.md) |
| D20 | Isolated writers, build profiles and permission groups. | [Storage](STORAGE.md) |
| D21 | Deadline-based v3 execution and logical commits. | [Execution](EXECUTION_MODEL.md) |
| D22 | Mandatory calibrated current limiting and safe failure. | [Power](POWER_MANAGEMENT.md) |

Before closing Phase 0, review the [open scope](REQUIREMENTS.md#scope-still-to-settle),
compatibility and authorization in Storage, discrete presentation in Rendering,
the mobile feasibility plan and the resource and electrical assumptions.
Implementation and physical qualification are separate milestones.
