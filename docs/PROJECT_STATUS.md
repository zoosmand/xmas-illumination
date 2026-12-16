# Project handoff

**Development baseline:** Phase 7 merged into `dev` in
[PR #162](https://github.com/zoosmand/xmas-illumination/pull/162).
[Chunked XMUP](show-transfer.md) stages validated v2 shows in RAM only.

## Phase 8 — backup-gated installation and provisioning

[Issue #163](https://github.com/zoosmand/xmas-illumination/issues/163)
tracks the [installation protocol and simulator](show-install.md). The host
client backs up the target winner before replacement; first use requires
explicit permission and two fully erased banks. The simulator verifies black,
rechecks the pair, commits last, rescans and restores the previous selection.
[Verification](https://github.com/zoosmand/xmas-illumination/issues/163#issuecomment-7764061972):
147 host tests passed; all four firmware binaries were unchanged.
No firmware profile links the model.

Before any hardware integration, review the
[library gates](NOR_SHOW_LIBRARY.md#review-and-verification-gates) and
[playback review](https://github.com/zoosmand/xmas-illumination/pull/158#issuecomment-7741193993).
The simulated array does not establish a map, SPI enforcement, trustworthy
connection epochs, recovery behavior or real-time margins. Agree the next
scope with the maintainer; check branch and PR state before starting.

## Last verified hardware, not authorization

STM32F103RET6, 20 pixels, recovery firmware from [#137](https://github.com/zoosmand/xmas-illumination/issues/137#issuecomment-7707491802).
W25Q64FV: Slow Smooth Mist A4 active, Smooth Mist B3 preserved, scratch erased.
The installed firmware supports v1 only. No new hardware operation is authorized.
Physical interruption testing requires separate approval and a reviewed
[restoration procedure](nor-recovery-qualification.md).
