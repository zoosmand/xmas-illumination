# Project handoff

**[Scenario Engine 2.0](SCENARIO_ENGINE_V2_PLAN.md) — Phase 0.**
[D01–D71](scenario-engine-v2/DECISIONS.md) approved. [Scenario Image v3](scenario-engine-v2/IMAGE_V3_BINARY.md)
specification complete: [V3-C1 sign-off](scenario-engine-v2/IMAGE_V3_SIGNOFF.md)
in [#206](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8222695646).
Not implemented or frozen. [V01–V07 portable conformance and V08 target qualification](scenario-engine-v2/IMAGE_V3_REVIEW.md#verification-matrix)
remain pending. [Show Manager and storage — SM-C1](scenario-engine-v2/STORAGE.md#phase-0-storage-gates)
behavioral specification [approved in #208](https://github.com/zoosmand/xmas-illumination/issues/208#issuecomment-8230532867).
NOR mapping, protection review, simulation and implementation remain open.
Suggested next review: [timing](scenario-engine-v2/EXECUTION_MODEL.md) and [rendering](scenario-engine-v2/RENDERING.md).
HTTP and XMUP require full parity and authenticated messages without MCU TLS.
Protocol selection and phone trials are deferred. No Phase 0 firmware changes.

**Development baseline:** Phase 10 implementation merged into `dev` in
[PR #169](https://github.com/zoosmand/xmas-illumination/pull/169).

## Last verified hardware, not authorization

The 20-pixel RET6 runs the [HTTP library build](https://github.com/zoosmand/xmas-illumination/issues/176#issuecomment-7906960632).
Live GET and HEAD [health checks](http-api.md) passed, including all four
Postman assertions. Earlier [DHCP acquisition and ping](https://github.com/zoosmand/xmas-illumination/issues/171#issuecomment-7888639474)
and [DHCP cable recovery](https://github.com/zoosmand/xmas-illumination/issues/171#issuecomment-7888794412)
passed at 100 Mb/s full duplex. The previous
[Phase 10 restoration](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7887214847)
verified Slow Smooth Mist A4 as boot entry 0.
[Show 8A generation 1](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7886782445)
contains six v2 entries. The entire NOR matched the predicted image after
restoration, including blank 8B, preserved B3 and erased scratch.
**Do not repeat provisioning. Phase 0 requires no board operations.**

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

[Phase 11 Ethernet](w5500-spi2.md) · [Host DHCP/NAT setup](../tools/dnsmasq/README.md).
Next: verify scheduled DHCP renewal with separate authorization.
