# Project handoff

**Development baseline:** Phase 10 implementation merged into `dev` in
[PR #169](https://github.com/zoosmand/xmas-illumination/pull/169).

## Last verified hardware, not authorization

The RET6 drives a 256-pixel chain with the
[256-pixel HTTP build](https://github.com/zoosmand/xmas-illumination/issues/191) without native
shows: 20-pixel scenarios, boot Slow Smooth Mist A4, pixels 20–255 black.
Native shows 9/10 ([#190](https://github.com/zoosmand/xmas-illumination/issues/190),
[#191](https://github.com/zoosmand/xmas-illumination/issues/191)) are host-tested sources only,
pending the maintainer's architecture changes.
The 20-pixel [HTTP library build](https://github.com/zoosmand/xmas-illumination/issues/176#issuecomment-7906960632) was the previous image.
Live GET and HEAD [health checks](http-api.md) passed, including all four
Postman assertions. Earlier [DHCP acquisition and ping](https://github.com/zoosmand/xmas-illumination/issues/171#issuecomment-7888639474)
and [DHCP cable recovery](https://github.com/zoosmand/xmas-illumination/issues/171#issuecomment-7888794412)
passed at 100 Mb/s full duplex. The previous
[Phase 10 restoration](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7887214847)
verified Slow Smooth Mist A4 as boot entry 0.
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

[#190](https://github.com/zoosmand/xmas-illumination/issues/190) addresses the
[Mist motion finding](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7886958705).
The [256-pixel Smooth Mist reference](scenarios.md#smooth-mist-reference-for-motion-and-frame-rate)
uses a separate SRAM renderer, not the installed VM.

[Phase 11 Ethernet](w5500-spi2.md) · [Host DHCP/NAT setup](../tools/dnsmasq/README.md).
Next: verify scheduled DHCP renewal with separate authorization.
