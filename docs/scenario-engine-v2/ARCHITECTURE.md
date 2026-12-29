# Scenario Engine 2.0 architecture

[Decisions](DECISIONS.md) · [Roadmap](../SCENARIO_ENGINE_V2_PLAN.md)

A **pixel** is one RGB LED. A **frame** describes the entire physical chain at
one instant. A **pattern** is reusable spatial color data; an **effect** updates
colors over time. A **segment** is a contiguous logical range mapped to LEDs.

A **scenario** is a portable executable description of timing, effects, patterns
and parameters. A **show** is a selectable installation of one scenario with
its own identity, metadata and defaults. Installing the same image twice creates
two shows with independent settings. A **catalogue** lists installed shows.
Select shows manually after startup; playlists are deferred. The **engine**
executes scenarios and renders frames, independent of how the show was installed.

```text
HTTP API ─────┐
              ├─ Show Manager ── Storage Manager ── W25Q64 NOR
USART/XMUP ───┘       │           (validated images, catalogue, recovery)
                      └─ Playback Manager ── virtual clock ── Scenario VM
                                                                │
OLED ← unified status                  renderer ← pattern state ─┘
                                           │
                            physical framebuffer → WS2812 PWM/DMA
```

Both transports use one manager for validation, ID allocation, installation and
playback. Keep the loader read-only and writes in a separately authorized writer.
Use one physical output owner. Show identity belongs to storage, not to the
portable image. New shows should normally require no firmware rebuild.

Keep `App/` portable and hardware/scheduler adapters in `Core/`. Preserve static
allocation, no heap, one application task plus idle, cooperative 1 ms services,
bounded peripheral operations and VM execution budgets. No changes to the frozen
v0.0.1 target.

## Desktop simulator (D27)

Run the same scenario image through the same portable C validator, VM, clock,
palette, expansion and rendering code. Supply time and capture RGB frames on
the host instead of driving DMA. Preview a configurable 1–512 pixel chain in
real time with speed control, pause and single-frame stepping. Compare seeded
frames at fixed virtual times in automated tests. The viewer is not a firmware
build dependency and cannot qualify target timing or electrical behavior.

Before implementation choose a host-only viewer (e.g. Python or native) and
define stub identity and capability inputs. Compare final RGB codes using
the same brightness, current limiter and quantization path with configurable
calibration and budget. Include limiting and recovery, not just ideal frames.

## Controller identity and capabilities (D28)

Derive a stable read-only public ID from the STM32 factory 96-bit UID in the
hardware adapter. No extra NOR record is needed. A rename, DHCP change or
firmware update must not change it. Decide representation and exposure during
security review. The ID is neither a credential nor an installation handle.

At security review, evaluate a single Core UID provider for the DHCP MAC
(W5500Probe passes UID words to W5500Dhcp), UploadService and XmupEpoch.
Specify a domain-separated public derivation rather than exposing the raw
UID. Define its relationship to the existing UID-derived MAC; clients must
not infer one from the other. Review session and epoch uses without assuming
the UID is secret.

Use one read-only provider for XMUP and HTTP: identity, firmware, engine and
protocol versions, supported image formats, architectural limits, feature
flags, configured chain length and storage capacity. Report actual build
support, not roadmap targets. Keep runtime diagnostics separate. Test parity
between transports and enforce validation independently of client checks.

Before contract freeze, distinguish build constants from mutable configuration.
Define how clients detect stale values during a session, e.g. a configuration
revision distinct from show generations. Test a chain-length change while
connected and refresh affected controls.
