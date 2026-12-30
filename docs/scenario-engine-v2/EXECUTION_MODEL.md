# Virtual time and execution

[Decisions](DECISIONS.md) · [Rendering](RENDERING.md)

## Playback (D07–D09)

Scale elapsed real milliseconds by integer speed (1–1000%, default 100%),
divide by 100 and retain the fractional remainder. Account for elapsed time
at the old rate before changing speed. Keep phase; never scale physical refresh,
DMA, storage timeouts, network, USART, OLED, watchdog or safety time.

Pause freezes animation time and holds the scene; brightness changes remain
visible. Resume from that phase without counting paused time. Speed may change
while paused. Stop resets position and clears the chain. Play, restart and
new selection start at the beginning. Next and previous wrap and skip unavailable
entries; bound the search even when none are playable. No automatic playlist
advance, checkpoints or seeking (D25).

## Switching shows (D24)

While the current scenario runs, stage and validate the candidate, including
integrity, operands, resource bounds and placement. On load or validation
failure, report the error without fading or changing playback. Staging does
not execute a second scenario.

Configure fade-out, black hold and fade-in independently. All zero means an
immediate switch at a safe frame boundary. Otherwise fade the outgoing show
to black, hold black as requested and fade in the new show. Skip zero-duration
stages. Transfer ownership only at a safe boundary; never mix shows, modify
DMA-owned data or submit partial frames. Apply current limits throughout.
[D50](TRANSITIONS.md) defaults to 0/0/0. Non-immediate switches use real
time, freeze the outgoing scene and require confirmed black before handoff.

## v3 timeline (D21)

These are semantic names, not frozen opcodes. Use 32-bit millisecond durations
and a 64-bit virtual timeline. Handle scheduler tick rollover. Advance WAIT
from the previous virtual deadline, not actual service or DMA completion.
WAIT 0 yields one service pass without advancing time or forcing transmission.
AT sets a nondecreasing deadline relative to the timeline origin; specify its
scope inside loops before freezing bytecode. Preserve legacy post-frame waits.

For example, successive WAIT 100 instructions target 100, 200 and 300 virtual
ms on 20, 256 and 512 LEDs. At 200% they target 50, 100 and 150 real ms.
Test drift, late service, speed changes, pause, rollover and overloaded playback.

- Immediate instructions change pending state. SHOW commits logically and
  atomically; the renderer never sees partially executed pixel work.
  [PRESENT](PRESENTATION.md) additionally requires one completed transmission.
- Continuous instructions start non-blocking effects at the current virtual
  instant. Express fractional velocity as integer distance over duration,
  e.g. 256 pixels per 60,000 ms. Render between commits.
- Timeline instructions advance deadlines or synchronize selected finite
  effects. Reject invalid or indefinite synchronization; allow stopping one
  or all effects. Target eight simultaneous effects without extra tasks.
- Given identical inputs, parameters, time and seed, reproduce the same
  logical state independently of refresh and network load. Allow runtime
  seeds only with an appropriate source.

Bound decoding, pixel work, loop nesting, catch-up and effect state. Start
evaluation from the legacy 16-instruction budget; measure before setting v3
limits. Yield long operations safely. On fatal execution faults cancel effects,
request full-chain black, record location and reason, and retain management
and selection. Test faults while DMA owns the previous frame.
