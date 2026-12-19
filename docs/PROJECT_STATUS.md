# Project handoff

**Development baseline:** Phase 9 merged into `dev` in
[PR #166](https://github.com/zoosmand/xmas-illumination/pull/166).

## Phase 10 — controlled first use and physical v2 playback

[Issue #167](https://github.com/zoosmand/xmas-illumination/issues/167)
tracks the [fixed 8A plan, test evidence and approval gates](show-provision.md).
The separate `show-provision` profile is installed. Keep UART access exclusive.
General installation and replacement remain simulations. Check branch and
PR state before continuing.

## Last verified hardware, not authorization

[Installed and verified #167](https://github.com/zoosmand/xmas-illumination/issues/167#issuecomment-7869232850)
on the 20-pixel RET6. Flags `0x62`, boot entry 0. Full NOR unchanged:
all eight pairs blank, Slow Smooth Mist A4 active, Smooth Mist B3 preserved,
scratch erased. The #165 read-only firmware is no longer installed.

[Smooth Mist](scenarios.md#smooth-mist-reference-for-motion-and-frame-rate)
is the 256-pixel smoothness and frame-rate reference. The maintainer confirmed
normal first-pixel output in the temporary SRAM run. Reset returns to the
installed 20-pixel firmware.

Next: separate approval for the fixed 8A transaction and physical playback.
**No further board access, firmware installation or NOR changes authorized.**
Black handoff and timing evidence are pending.
