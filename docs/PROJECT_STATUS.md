# Project handoff

**Development baseline:** Phase 6 merged into `dev` at `820125f`
([PR #158](https://github.com/zoosmand/xmas-illumination/pull/158)).
The portable model discovers, selects and plays v2 shows. No firmware profile
links it. [Verification](https://github.com/zoosmand/xmas-illumination/issues/157#issuecomment-7739263472):
128 host tests passed; all four firmware binaries unchanged. See the
[review notes](https://github.com/zoosmand/xmas-illumination/pull/158#issuecomment-7741193993)
before integrating with hardware, especially for v1 output recovery.

## Next: Phase 7 — chunked XMUP transfers and RAM staging

Start in a fresh session. Follow [AGENTS.md](../AGENTS.md), check branch and
PR state, then open a separate implementation issue and branch from synchronized
`dev`. Work **host-only** with the Python client and simulated device.

- Specify capability negotiation, wire format, session identity, deadlines,
  errors and independent conformance vectors **before implementation**.
  Preserve [v1 XMUP](upload-protocol.md), including STAGE and BACKUP. Never
  send library requests to devices that do not advertise support.
- Keep the 520-byte payload ceiling. Plan for up to 256 data bytes per chunk
  (16 full chunks per 4 KiB image) and one outstanding request. Test gaps,
  duplicates, overruns, stale sessions, interruptions and timeouts.
- Reuse the private candidate cache with selection excluded. Keep playback
  immutable and service work bounded. Verify exact coverage, final length,
  CRC and [v2 image validity](show-image-v2.md) before accepting staged data.
- Stop at RAM staging. Defer backup-gated installation and provisioning to
  Phase 8. No physical map, NOR writes or firmware integration. See the
  [library plan](NOR_SHOW_LIBRARY.md) and [bank model](show-bank-format.md).

## Last verified hardware, not authorization

STM32F103RET6, 20 pixels, recovery firmware from [#137](https://github.com/zoosmand/xmas-illumination/issues/137#issuecomment-7707491802).
W25Q64FV: Slow Smooth Mist A4 active, Smooth Mist B3 preserved, scratch erased.
The installed firmware supports v1 only. No new hardware operation is authorized.
Physical interruption testing requires separate approval and a reviewed
[restoration procedure](nor-recovery-qualification.md).
