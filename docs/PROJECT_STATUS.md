# Project handoff

**Development baseline:** Phase 8 merged into `dev` in
[PR #164](https://github.com/zoosmand/xmas-illumination/pull/164).
[Transfer](show-transfer.md) and [installation](show-install.md) remain
host simulations, not device capabilities.

## Phase 9 — read-only firmware integration and qualification

[Issue #165](https://github.com/zoosmand/xmas-illumination/issues/165)
tracks the [library build, XMUP extension and qualification](show-control.md).
The [inventory and backup](https://github.com/zoosmand/xmas-illumination/issues/165#issuecomment-7866470199)
preceded approval of `0x780000–0x79FFFF` for reads only. The opt-in library
build maps all eight pairs there; the captured range was entirely FF.
Transfer, installation and repair are not linked in this build.
[Mapped build verification](https://github.com/zoosmand/xmas-illumination/issues/165#issuecomment-7866986746):
148 host tests passed; the four existing firmware binaries are unchanged.

## Last verified hardware, not authorization

[Installed and tested #165](https://github.com/zoosmand/xmas-illumination/issues/165#issuecomment-7867621241)
on the 20-pixel RET6. The read-only library build (flags `0x22`) replaces
#137 recovery. All eight pairs reported blank. Empty selection was rejected
while A4 continued. Full NOR unchanged: Slow Smooth Mist A4 active, Smooth
Mist B3 preserved, scratch erased.

Next: review the [remaining qualification gates](show-control.md#qualification-boundary).
No further board access or NOR writes are authorized. Successful v2 playback
needs valid media and a separate provisioning decision. Check branch and PR
state before starting.
Physical interruption testing requires separate approval and a reviewed
[restoration procedure](nor-recovery-qualification.md).
