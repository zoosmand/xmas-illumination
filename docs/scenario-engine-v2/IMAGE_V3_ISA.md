# D46 — Scenario Image v3 instruction encoding

**[D46 encoding and control flow approved](https://github.com/zoosmand/xmas-illumination/issues/206#issuecomment-8216110609).**

[Container](IMAGE_V3.md) · [Payload and execution](IMAGE_V3_PAYLOAD.md) · [Issue #206](https://github.com/zoosmand/xmas-illumination/issues/206)

Use the [D55 candidate opcodes](IMAGE_V3_BINARY.md#isa-2-opcodes) and
[D54 validator rules](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance).
Performance limits remain provisional. This is a new ISA profile, not an
extension accepted by [ISA 1](../instruction-set.md).

## Encoding alternatives

Compare the same program: SHOW, WAIT 100, END. Costs exclude container bytes.

| Encoding | Bytes | Decoder and compatibility cost |
|---|---:|---|
| **u8 opcode, fixed widths per opcode** | 7 | One width lookup; bounded operand checks. Unknown opcode rejects the program. |
| u8 opcode plus u8 payload length | 10 | Redundant length checks. Skipping an unknown effect could change later timing or state. |
| Uniform 16-byte slots | 48 | Simple indexing, but only 512 instructions even before subtracting container overhead. No random branches need this. |
| Unsigned base-128 durations | 4 | Saves three bytes here; a full u32 takes five operand bytes. Must reject overlong, overflowing and truncated encodings. |

Use the first option. Use packed little-endian fields with no alignment,
host-sized values, pointers, jumps or extension escapes. Decode from CODE
offset zero. An unassigned opcode is fatal even if a future disassembler
could guess its size. Only noncritical **sections** can be skipped. Never
change an assigned meaning in place. Require explicit ISA support before
activation; do not fall back to the legacy decoder.

## Candidate operand table

See [D55 ISA 2 opcodes](IMAGE_V3_BINARY.md#isa-2-opcodes) for all numeric
assignments, operand widths and reserved values. Prefer BIND to a reusable immutable source
over destructive SET_PIXEL/SHIFT and private mutable buffers (up to 8 × 768 B
per state). A solid is a repeated one-pixel source. Check authoring coverage
for sparse edits and seeded procedural effects before freezing this subset;
legacy programs need no translation.

IDs are zero-based. Check pattern and segment ordinals against actual counts,
not just field widths. A mask selects segment i by bit i; reject zero and
absent bits. With eight segments FF selects all eight, not a wildcard for
future segments. Check the [feature union](IMAGE_V3_BINARY.md#directory-and-features)
and [D47 mapping checks](IMAGE_V3_PAYLOAD.md#d47--sources-and-mapping) independently
of the instruction width table.

## Control flow and progress

Three options for repetition:

- **Structured loops with positive virtual duration** allow compact nested
  patterns and a bounded stack. This is the approved option.
- Backward relative branches also need instruction-boundary and cycle checks.
  A one-bit-per-byte target map alone could cost 1,024 B per 8 KiB image.
- Compiler unrolling needs no runtime stack but repeating a six-byte body
  1,400 times exceeds the whole image. It cannot represent endless motion.

LOOP count 1–65,535 executes the body exactly that many times. Zero means
forever. Allow depth four, one infinite loop at most, outermost and immediately
followed after its END_LOOP by the sole final END. END is mandatory at depth
zero even if unreachable. At runtime save the body PC and remaining count;
decrement finite counts at END_LOOP, pop on completion, otherwise resume at
the body, **not** at LOOP. Count every decoded instruction against the budget.

Require every loop body, even a finite one, to advance virtual time. A direct
positive WAIT suffices. Also accept a positive-duration nested finite loop:
with no conditional exits it must execute at least once. This permits grouping
without inserting artificial delays. WAIT 0 yields once but proves no progress;
SHOW, PRESENT, starting an effect and physical DMA completion are not time advances.
Forbid AT and SYNC inside loops so duration depends only on WAIT operands.
Use compiler expansion for small zero-time authoring repeats or a spatial
repeat for repeated pixels. The validator never expands a loop.

### Bounded validation

1. Walk bytes linearly through the exact CODE end. Before reading operands,
   require a defined width and width ≤ remaining bytes. Preserve PC, nesting,
   pending edits and timing summaries across passes. END inside an operand
   has no special meaning. Reject missing END, trailing bytes, bad nesting,
   incomplete edits and all invalid instructions, even in unreachable tails.
2. Start the deadline at zero. Push a fresh u64 duration subtotal at LOOP.
   Sum WAIT durations into the innermost subtotal. At END_LOOP require a
   positive subtotal. For a finite count, multiply and add into the enclosing
   subtotal or top-level deadline. Check before each operation; for example,
   reject if subtotal > (UINT64_MAX − parent) / count. For an infinite loop
   check a complete first iteration fits; never multiply by the zero sentinel.
   Guard later runtime additions too. Overflow is a fault, never rollover.
3. Outside loops AT is an absolute u32 millisecond deadline from scenario
   start. Require it ≥ the previous deadline, then assign it. At a FADE
   commit outside loops record the checked absolute end D + duration. SYNC
   uses max(D, selected ends), not D plus the original duration. A known
   completed fade remains synchronizable until cancelled or replaced.
4. Apply [D54 acceptance](IMAGE_V3_REVIEW.md#d54--deterministic-acceptance)
   including per-commit conflicts, relative FADE peak checks and post-loop
   uncertainty. Summarize pre-BIND source requirements and last bound kinds
   by segment. Check both entry and re-entry for repeating loops: CYCLE or
   RESAMPLE before a later BIND may be valid only on the first iteration.
   Check [D56 gain dependencies](IMAGE_V3_REVIEW.md#gain-after-a-loop-back-edge)
   on re-entry too. Bound summaries by segment count and depth, never iteration count.

Four runtime frames of two u16 fields cost 16 B of raw fields. Four validation
frames with u64 subtotal and u16 count cost 40 B before alignment, segment
summaries and cursors. Measure both concurrently: staging can overlap playback.
A width table through opcode 15 hex needs 22 byte entries if dense, not a
256-entry RAM dispatch table. These are estimates, not linked results.

Start evaluation with the [container pass budgets](IMAGE_V3.md#d45--integrity-and-acceptance).
Defer an instruction intact if it exceeds the remaining pass budget; do not
advance PC, depth or deadline first. A valid nine-byte SCROLL always fits a
fresh 32-byte pass. A yield is not a logical commit. Positive duration does
not guarantee real-time feasibility: a long burst before WAIT 1 can still
overload the VM. Retain independent pixel, lag and service limits under D48.

## Review vectors

Hex below is CODE only, not a file. The first example commits the initial
mapping three times and reaches END at virtual 300 ms.

```text
07 03 00  04  05 64 00 00 00  08  00
LOOP 3    SHOW WAIT 100        END_LOOP END
```

| Case | Expected result |
|---|---|
| Example above | 11 bytes, body PC 3, commits at 0/100/200 ms. Unrolled: 19 bytes. |
| Outer count 2 around that finite loop, one final END | Accept; 600 ms, no extra WAIT needed. |
| Change count to zero | Accept terminal infinite loop; validate final END without executing the loop. |
| Change WAIT to zero | Reject zero-time loop even though WAIT 0 yields. |
| Append AT 299 before END after the finite loop | Reject; AT 300 passes. |
| Four nested counts 65,535 around WAIT 2 | Reject u64 overflow without iterating. |
| CODE ends in 05 64 00, next section starts with zeros | Reject truncation; never borrow the following bytes. |
| LOOP count bytes split by a service budget | Resume at LOOP with no partial push. |

Use independent fixtures to compare compiler widths, disassembly, C validation
and simulator PC/deadline traces. Keep the [full verification matrix](IMAGE_V3_PAYLOAD.md#cost-and-verification-gates)
and legacy tests separate. No v3 interpreter exists yet.
