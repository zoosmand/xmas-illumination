# Resource checkpoints

[Roadmap](../SCENARIO_ENGINE_V2_PLAN.md) · [Decisions](DECISIONS.md)

- STM32F103RET6 hard limits: 512 KiB Flash, 64 KiB SRAM. Provisional planning
  targets: at most 128 KiB Flash and 48 KiB SRAM including reservations. Justify
  each allocation. Review warnings, clean builds, `make check-firmware`, host
  tests, `git diff --check` and resource changes before review.
- Candidate layout for the 6 MiB planning target: 256 shows × 2 banks × 12 KiB.
  Each candidate bank uses three 4 KiB sectors to fit the 8 KiB image plus
  metadata and commit records. This leaves 2 MiB of 8 MiB **before** accounting
  for legacy regions and configuration. Validate against SRAM and the actual
  NOR map before choosing bank sizes or addresses.
- A 256-pixel RGB888 source costs 768 B. With D47 byte indices and a
  16-color RGB888 palette the payload is 256 + 48 = 304 B before headers.
  A full 512-pixel RGB888 output buffer costs 1,536 B; two cost 3,072 B.
  One byte of dither state per physical channel adds 1,536 B. A full chain
  of 16-bit PWM samples would take 24,576 B before reset; retain bounded
  DMA refill. Compare streaming and reuse before allocating buffers.
- 256 × 24 bits at 800 kHz = 7.68 ms data time. A proposed 100 FPS leaves 2.32 ms
  per 10 ms period for reset and non-overlapped work.
- 512 × 24 bits at 800 kHz = 15.36 ms. This rules out 100 FPS on one chain.
  At 50 FPS only 4.64 ms per 20 ms period remains for reset and work that
  cannot overlap transmission. Check DMA refill latency separately.

The native
[Mist](https://github.com/zoosmand/xmas-illumination/issues/190#issuecomment-8060892903)
and [Rainbow](https://github.com/zoosmand/xmas-illumination/issues/191#issuecomment-8061307609)
samples each recorded 301 frames in 3,013 ms (~10 ms/frame). These are
256-pixel prototype baselines, not timing guarantees under concurrent load.

Two maximum-sized images consume 16 KiB (25% of SRAM). See the
[ownership cost model](OWNERSHIP.md#cost-and-acceptance-gates) for shared
staging, identity records and remaining headroom.
See the [combined HTTP library and v3 estimate](IMAGE_V3_REVIEW.md#combined-resource-check).
Preserve the active image during replacement and bound simultaneous work.
Measure worst-case stacks, network buffers, VM and effect state, DMA refill,
watchdog progress and latency before accepting eight effects or segments.
Do not count static task stacks twice. No heap or additional application tasks.
