# D49 — discrete frame presentation

**[D49 approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216985975); not implemented.** · [D48 logical time](IMAGE_V3_PAYLOAD.md#d48--time-and-bounded-execution) · [Rendering](RENDERING.md)

## What can a scenario require?

A short flash can start and end between two refreshes. At a hypothetical
20 ms cadence, a flash from 3 to 8 virtual ms at 100% is absent from both
samples at 0 and 20 ms. Increasing playback speed makes this more likely.
This is correct for continuous motion, but may lose a deliberate signal.

| Policy | Benefit | Cost or failure mode |
|---|---|---|
| SHOW only | No additional state; latest continuous sample wins | No way to require an individual pulse. Even a long WAIT is not evidence of delivery. |
| Transmit every SHOW | Simple author expectation | Couples all programs to transport throughput. A queue costs 1,536 B per extra 512-pixel RGB frame and can still fill. Waiting after every SHOW contradicts D48. |
| **Opt-in PRESENT** | Preserve normal SHOW and explicitly require one transmission for selected states | One pending request, completion tracking and a real-time timeout. Frequent requests can stall VM progress and fault. |

Use PRESENT **instead of** SHOW at a required commit. It means one
successful controller-side transmission of the whole processed frame through
reset-low, or an explicit failure. It does **not** prove LED reception,
perceptibility, a nonzero color or a minimum hold in milliseconds. There is
no optical feedback. Gain, commissioning and [current limits](POWER_MANAGEMENT.md)
always take priority. Do not use this as a safety signal.

## Candidate instruction contract

- One operand-free opcode, one encoded byte, like SHOW. No per-image timeout
  or refresh setting. See [D55 opcode](IMAGE_V3_BINARY.md#isa-2-opcodes)
  and [feature assignments](IMAGE_V3_BINARY.md#directory-and-features). Never translate to
  ordinary SHOW for a build without completion reporting. No changes to ISA 1.
- Perform the same atomic commit as SHOW at deadline D. Pin that committed
  scene and its phase at D, even when serviced late. Do not display a newer
  sample instead. Do not restart unchanged effects. Count the opcode once;
  save the following PC and yield only this VM. Do not fetch ahead.
- Continue advancing virtual now V unless paused. Do not advance D, reset
  the clock or use wire time as a WAIT. PRESENT cannot establish positive
  [loop duration](IMAGE_V3_ISA.md#control-flow-and-progress). Under the D48
  budgets, catch up after success without dropping required commits. Skip
  obsolete continuous samples, not PRESENT requests.
- Use the existing committed descriptors, one render snapshot and the normal
  output pair. Finish any DMA-owned transmission. Discard superseded work
  not yet submitted. Prevent normal refresh from overtaking the request.
  Reserve no frame queue, extra image or per-segment output buffer. A request
  token, start tick and state need approximately 12 B with three u32 fields,
  excluding transport-side matching and diagnostics. Verify actual layout.

```text
commit at D → wait for output → render D in slices → submit → await reset-low
                  ↑                                    │             │
                  └──────────── busy, not accepted ────┘             │
                                                  matching success ──┘
                                                        ↓
                                            resume at saved PC, same D
```

### Completion, cancellation and overload

1. Start one wrap-safe real-time deadline at the commit, covering previous
   DMA ownership, rendering, admission, transfer and reset. Busy is a yield,
   not a restart of the timeout. Recheck safety before submission. Never
   rewrite a DMA-owned sample. Continue watchdog, communication and safety
   service. A pause freezes V but does not abandon an already committed
   request or suspend its timeout. While paused, finish that request without
   fetching further instructions; keep live brightness and limiting effective.
2. Accept only the completion of the submission bound to this playback
   instance and request. An earlier frame, idle state, submission acceptance
   or DMA completion before reset-low cannot satisfy it. Prevent token reuse
   while stale callbacks are possible. Report rejection, DMA error, timeout
   or lost ownership distinctly; never silently convert failure to success.
3. Stop or an authorized switch taking ownership cancels the outstanding
   request. Invalidate its token, respect DMA ownership and follow the normal
   safe stop/switch path. Staging a candidate alone does not cancel playback.
   Safety faults override any request. On fatal presentation failure cancel
   effects, request full-chain black, record PC, reason and elapsed time,
   and retain management access. Black itself needs confirmed completion.
4. A succession of individually successful requests can still accumulate
   unbounded lag. Apply the independent D48 lag bound too. Track pending age,
   completions, cancellations, failures and maximum lag. Qualify both bounds
   under load before enabling this capability; neither is an image promise.

## Example and verification gates

Assume segment 0 is a steady red source. These are semantic instructions,
not accepted compiler input. Require both the rising and falling states:

```text
GAIN 0 255
PRESENT       D = 0, request red
WAIT 5        D = 5, not completion time + 5
GAIN 0 0
PRESENT       D = 5, request black
END
```

At 512 pixels data alone takes [15.36 ms](RESOURCE_BUDGET.md) per frame.
Two transmissions need at least 30.72 ms plus resets, before contention.
Even at 100%, black is already due when the first request completes. The
controller can preserve order, not a 5 ms pulse width. A repeating version
can exceed the lag bound even when no individual transfer times out.
Use ordinary SHOW for Mist and Rainbow; do not make every motion sample mandatory.

Future tests: run the same virtual events with a simulated transport on
20, 256 and 512 pixels, with speed changes, pause, tick wrap and late service.
Compare SHOW-only omission against ordered PRESENT completions. Inject a
previous frame's success, busy until timeout, submit failure, DMA fault,
missing reset, stale completion after stop, brightness zero, limiting, stalled
catch-up and a rejected switch. Require bounded VM work, no partial frames,
no false success and responsive management. Verify real wire timing separately
with authorization. No VM, driver or hardware verification is implied here.
