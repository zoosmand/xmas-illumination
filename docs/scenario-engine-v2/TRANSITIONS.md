# D50 — switching v3 scenarios

**[D50 approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8217659714); not implemented.** · [D24 switching](EXECUTION_MODEL.md#switching-shows-d24) · [D49 presentation](PRESENTATION.md)

D24 allows an immediate switch or a fade through black, never two active
scenarios. This policy covers explicit v3 selection, including preview.
It does not replace [legacy switching](COMPATIBILITY.md#d30-legacy-compatibility),
commissioning, resize clears or emergency stop. Transition settings belong
to the playback manager, not CODE or a new image section.

## Choices

| Question | Alternatives | Decision |
|---|---|---|
| Which clock? | Virtual time follows speed but pause can pin the spare indefinitely. Real time makes duration independent of both shows. | Use elapsed real milliseconds for all stages, including while paused. |
| What fades out? | Running the old VM preserves motion but it can issue new PRESENT requests. A frozen scene stops motion but needs no further VM execution. | Freeze the last committed scene at a safe sample, not the partially edited scene or already limited RGB bytes. |
| When is black established? | Zero gain in RAM costs nothing but a rejected or superseded frame may leave LEDs lit. | For any nonzero stage require one matching full-chain black transmission through reset-low, even for zero hold. |
| What is the default? | 1,000/0/1,000 ms adds two seconds plus transport overhead. All zero adds no forced fade or black frame. | Default to 0/0/0 for an authorized selection. Startup remains off. |

## Switch sequence

```text
validate in spare while old VM runs ── rejected → keep current playback
                 │ accepted
          take output ownership, drain prior DMA safely
                 ├── all zero ───────────────────────────┐
                 └── fade out → confirm black → hold ───┤
                                                        ↓
                                      recheck → swap roles once
                                                        ↓
                                       start new VM at V=D=0 → fade in
```

1. **Stage.** Claim the [exclusive spare](OWNERSHIP.md#one-staging-owner).
   Validate the entire candidate, effective placement, settings, handle,
   authority and safety before accepting the switch. Until then keep the
   old VM, including any PRESENT, untouched. A failed candidate never fades
   the old show. Reject conflicting selections as busy; do not queue them.
2. **Take control.** The application task stops old instruction fetch and
   takes output scheduling away from the old VM. Only now cancel an outstanding
   old PRESENT, invalidate its token and discard unsubmitted stale work. An
   accepted DMA transfer must finish safely; its completion cannot count as
   the transition clear. Freeze the last complete logical sample using the
   existing render descriptor snapshot and timestamp. Use black if none.
   Do not retire the old image while any render reference remains.
3. **Choose the path.** For all zero, proceed at the safe boundary without
   a transition clear. Otherwise ramp transition gain linearly from unity to
   zero over fade-out; skip zero-duration ramps. If already off, skip fade-out.
   At zero, request a full-chain black frame. Start the hold timer **after**
   matching success through reset-low, not at submission. Zero hold permits
   immediate handoff after confirmation. No color frames during hold.
4. **Handoff.** Recheck authorization, candidate identity, configuration and
   safety immediately before activation. At a safe boundary drop old references,
   swap static image roles once and initialize the new VM from the beginning.
   No image copy, third image, second VM or crossfade. Preserve preview return
   ownership. New playback starts unpaused even if the outgoing show was paused.
   An immediate switch still sends full-chain black if the new VM initially
   has no committed scene; never retain an old tail while waiting for SHOW.
5. **Fade in.** Start the incoming virtual clock and real fade-in together
   at handoff. Ramp zero to unity, or use unity immediately for zero duration.
   The incoming VM runs normally. An early PRESENT can therefore transmit a
   dim or black frame: D49 guarantees transport, not visibility. Pause now
   freezes that VM, not the ramp. Mark transition complete at the end of the
   ramp; distinguish activation, transition completion and successful frame
   delivery in status. Release the switch claim subject to D33 preview rules.

Use independently bounded unsigned millisecond durations, validated before
staging. Compute each ramp from wrap-safe elapsed time divided by its duration,
clamped at the endpoint, not accumulated per frame. Never divide by zero.
Apply transition gain once before [final current limiting](POWER_MANAGEMENT.md#required-output-path);
never reset limiter history. Skip obsolete ramp samples, not the required
black boundary. A short ramp may have no intermediate physical frame.

## Controls and failures

- During staging, pause/resume targets the outgoing show. From takeover until
  handoff the outgoing scene is frozen; report pause/resume as busy rather
  than retargeting the command. From handoff onward controls address the new
  instance. Always allow stop and safety intervention. Stop cancels pending
  activation, prevents delayed restart and requests a confirmed full-chain
  clear. Do not undo a durable installation.
- Bound drain, clear retries and completion waits in real time independently
  of the requested stage lengths. Idle, rejection, a stale completion or DMA
  error is not black confirmation. Keep output inhibited on a failed clear;
  retry cooperatively within the recovery policy. On timeout, lost authority,
  stale identity or safety failure after takeover, fail the switch, request
  safe black, report the reason and keep management responsive. Never resume
  the retired VM or select another generation implicitly.
- Reuse the two image buffers, output pair and render snapshot already in the
  [cost model](IMAGE_V3_PAYLOAD.md#cost-and-verification-gates). Three u32
  durations, a stage tick, transfer token and stage word cost 24 B of raw
  fields, before timeout tracking, alignment and diagnostics. No additional
  1,536 B fade framebuffer. Measure actual layout, deadlines and stack use.

## Review vectors

| Case | Expected outcome |
|---|---|
| 0/0/0 with an old transfer in flight | Wait for safe completion, no forced transition black, swap once. |
| 0/0/500 | Confirm black before the 500 ms fade-in, even with no hold. |
| 250/100/500; fade-out starts at real 0, black confirmed at 270 ms | Earliest handoff 370 ms; nominal ramp end 870 ms if handoff is immediate then. Same at 50% or 200% playback. |
| Invalid candidate during paused playback or pending PRESENT | No takeover, cancellation, fade or change in pause state. |
| Pause during incoming fade, then stop | Incoming phase freezes; real ramp continues until stop. Clear, never restart. |
| Old success token, reset-low missing, stop during hold, or authorization revoked before swap | No false completion or unauthorized activation. Test each independently. |

Simulate every stage with a fake clock and transport, including tick wrap,
late service, busy staging and limiter recovery. Require one active VM, no
DMA-owned writes and no new color before all applicable gates pass. Set
maximum durations and fault thresholds only after resource and timing review.
