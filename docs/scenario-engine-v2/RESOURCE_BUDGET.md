# Resource checkpoints

[Roadmap](../SCENARIO_ENGINE_V2_PLAN.md) · [Decisions](DECISIONS.md)

- STM32F103RET6 hard limits: 512 KiB Flash, 64 KiB SRAM. Provisional planning
  targets: at most 128 KiB Flash and 48 KiB SRAM including reservations. Justify
  each allocation. Review warnings, clean builds, `make check-firmware`, host
  tests, `git diff --check` and resource changes before review.
- Approved sizing target, not a physical map: 256 shows × 2 banks × 12 KiB = 6 MiB of 8 MiB,
  leaving 2 MiB **before** accounting for legacy regions and configuration.
  The 8 KiB image ceiling needs SRAM and storage-map validation. No addresses set.
- 256 RGB pixels cost 768 B of payload per buffer. A second buffer and one byte
  of dither state per channel each cost another 768 B. Compare streaming or buffer
  reuse before reserving separate 8 KiB active and staging caches.
- 256 × 24 bits at 800 kHz = 7.68 ms data time. A proposed 100 FPS leaves 2.32 ms
  per 10 ms period for reset and non-overlapped work. The native
  [Mist](https://github.com/zoosmand/xmas-illumination/issues/190#issuecomment-8060892903)
  and [Rainbow](https://github.com/zoosmand/xmas-illumination/issues/191#issuecomment-8061307609)
  samples each recorded 301 frames in 3,013 ms (~10 ms/frame). These are
  prototype baselines, not timing guarantees under concurrent load.

Two maximum-sized images consume 16 KiB (25% of SRAM). Compare sharing
preview and upload staging under exclusive ownership against streaming.
Preserve the active image during replacement and bound simultaneous work.
Measure worst-case stacks, network buffers, VM and effect state, DMA refill,
watchdog progress and latency before accepting eight effects or segments.
Do not count static task stacks twice. No heap or additional application tasks.
