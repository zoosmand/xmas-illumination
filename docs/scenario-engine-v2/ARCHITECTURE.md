# Scenario Engine 2.0 architecture

[Decisions](DECISIONS.md) · [Roadmap](../SCENARIO_ENGINE_V2_PLAN.md)

A **pixel** is one RGB LED. A **frame** describes the entire physical chain at
one instant. A **pattern** is reusable spatial color data; an **effect** updates
colors over time. A **segment** is a contiguous logical range mapped to LEDs.

A **scenario** is a portable executable description of timing, effects, patterns
and parameters. A **show** is a selectable installation of one scenario with
its own identity, metadata and defaults. Installing the same image twice creates
two shows with independent settings. A **catalogue** lists installed shows.
A **playlist** would reference shows in order with durations and repetitions;
its execution rules remain open. The **engine** executes scenarios and renders
frames, independent of how the show was installed.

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
