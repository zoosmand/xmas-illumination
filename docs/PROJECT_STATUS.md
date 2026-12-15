# Project handoff

**Firmware development baseline:** show library Phase 5 merged into `dev` at
`af18539` ([PR #154](https://github.com/zoosmand/xmas-illumination/pull/154)).
[Verification](https://github.com/zoosmand/xmas-illumination/issues/153#issuecomment-7738168857):
127 host tests, 29,502 simulated interruption points, four unchanged firmware
binaries. This is offline evidence, not power-loss qualification.

## Next: Phase 6 — read-only discovery, selection and playback

Start a fresh session. Follow [AGENTS.md](../AGENTS.md), check for unfinished
work and create a new issue branch from synchronized `dev` when requested.
See the [library plan](NOR_SHOW_LIBRARY.md), [bank model](show-bank-format.md)
and [v2 image contract](show-image-v2.md).

- Preserve the v1 boot pair and reset behavior. Model eight additional shows
  (IDs 1–8), each with two banks and up to 16 scenarios per 4 KiB image.
  The v2 tools and portable validators exist; firmware does not yet link them.
- Use simulated storage and LED transport first. Scan a stable pair while the
  current show plays. Reject unresolved selections without disrupting playback.
  Revalidate the winner; `ShowBank_Select` is not a VM ticket or write grant.
- Reuse the private candidate workspace rather than adding a third image cache.
  Keep the playing image immutable. Wait for DMA release and the verified black
  transition before switching. Test failure paths and bounded service work.
- From #154 review: if validation can be preempted, distinguish lost ownership
  (`UNKNOWN`) from damaged media. Future writer qualification must consider
  arbitrary erase order, not just the ascending-byte simulation.
- Chunked XMUP transfers and backup-gated installation come later. No physical
  library map is approved. Defer strip scaling, Ethernet, display and REST.

## Last verified hardware, not authorization

STM32F103RET6, 20 pixels, recovery firmware from [#137](https://github.com/zoosmand/xmas-illumination/issues/137#issuecomment-7707491802).
W25Q64FV: Slow Smooth Mist A4 active, Smooth Mist B3 preserved, scratch erased.
The installed firmware supports v1 only. No new hardware operation is authorized.
Physical interruption testing requires separate approval and a reviewed
[restoration procedure](nor-recovery-qualification.md).
