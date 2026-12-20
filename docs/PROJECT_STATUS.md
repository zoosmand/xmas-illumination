# Project handoff

**Development baseline:** Phase 10 implementation merged into `dev` in
[PR #169](https://github.com/zoosmand/xmas-illumination/pull/169).

## Last verified hardware, not authorization

The 20-pixel RET6 runs the [restored read-only #165 firmware](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7887214847)
(`0x22`), not the provisioning build. Reset boots Slow Smooth Mist A4, entry 0.
[Show 8A generation 1](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7886782445)
contains six v2 entries. The entire NOR matched the predicted image after
restoration, including blank 8B, preserved B3 and erased scratch.
**Do not repeat provisioning. No further board operations are authorized.**

## Phase 10 — qualification limits

[Issue #167](https://github.com/zoosmand/xmas-illumination/issues/167)
records the [controlled first use](show-provision.md) and
[playback sequence](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7887040192).
Selection, six Next commands, wraparound and return to boot were verified
on both builds. Transmit frame samples do not prove physical output.
Remaining visual checks, black-frame hold, SPI timing and the 30 µs DMA
refill deadline lack independent measurements.

The maintainer is handling [Mist motion](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7886958705).
The [256-pixel Smooth Mist reference](scenarios.md#smooth-mist-reference-for-motion-and-frame-rate)
uses a separate SRAM renderer, not the installed VM.

Next proposal: plan W5500 Ethernet on SPI2 after Phase 10 disposition and
receipt of the maintainer's reference project and API.
