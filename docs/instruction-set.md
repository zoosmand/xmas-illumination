# Scenario instruction set version 1

This document is the authoritative specification for scenario instruction-set
version 1. Bytecode is stored in the image defined by
[`eeprom-image-format.md`](eeprom-image-format.md).

Version 1 intentionally provides a small deterministic core. More complex
native effects may be added in a later instruction-set version by assigning
currently reserved opcodes and fully specifying their semantics. A version-1
interpreter must reject every opcode not defined here.

## General encoding

- One byte identifies each opcode.
- Arguments immediately follow the opcode.
- Multi-byte integers are unsigned little-endian.
- Colors are encoded as red, green, then blue bytes, regardless of the GRB wire
  order used by WS2812 transport.
- Instructions have fixed lengths determined by their opcode.
- There is no implicit alignment or padding.
- Pixel indices are zero-based.
- Each scenario is independently bounded by its directory `offset` and `length`.

## Interpreter limits and initial state

| Item | Version-1 requirement |
|---|---:|
| Maximum loop nesting depth | 4 |
| Maximum instructions executed per process call | 16 |
| Initial global brightness | 255 |
| Initial framebuffer | all pixels black |
| Initial program counter | first byte of selected scenario |

The 16-instruction budget counts every decoded instruction, including `LOOP`,
`END_LOOP`, and instructions that discover they must wait. Reaching the budget
is a normal cooperative yield, not an error. The next process call resumes from
the saved context.

An implementation may execute fewer than 16 instructions in a call, but never
more. It must also yield for pending time waits and frame transfers as described
below. No instruction may busy-wait for time or a peripheral.

## Opcode table

| Opcode | Mnemonic | Arguments | Length |
|---:|---|---|---:|
| `0x00` | `END` | none | 1 |
| `0x01` | `CLEAR` | none | 1 |
| `0x02` | `FILL` | red:u8, green:u8, blue:u8 | 4 |
| `0x03` | `SET_PIXEL` | index:u8, red:u8, green:u8, blue:u8 | 5 |
| `0x04` | `SHOW` | none | 1 |
| `0x05` | `WAIT` | milliseconds:u16 | 3 |
| `0x06` | `SHIFT` | direction:u8 | 2 |
| `0x07` | `LOOP` | repetitions:u8 | 2 |
| `0x08` | `END_LOOP` | none | 1 |
| `0x09` | `BRIGHTNESS` | level:u8 | 2 |

Opcodes `0x0A` through `0xFF` are reserved and invalid in instruction-set
version 1.

## Instruction semantics

### `0x00 END`

Stop the selected scenario successfully. `END` does not automatically restart
the scenario and does not transmit a frame. The final displayed WS2812 frame
remains latched.

Structural validation requires exactly one `END`, as the final byte of the
scenario, at loop nesting depth zero. An earlier `END`, bytes after `END`, or
`END` inside a loop is invalid.

A stopped scenario remains stopped until application logic explicitly selects
or restarts a scenario. Peripheral and button servicing continue normally.

### `0x01 CLEAR`

Set every logical framebuffer pixel to `(0, 0, 0)`. This does not transmit.
Global brightness is unchanged.

### `0x02 FILL red green blue`

Set every logical framebuffer pixel to the supplied RGB color. This does not
transmit. Every 8-bit color value is valid.

### `0x03 SET_PIXEL index red green blue`

Set one logical framebuffer pixel. `index` must be less than the image header's
`pixelCount`; otherwise execution fails with a bytecode error. This does not
transmit.

### `0x04 SHOW`

Request transmission of the current logical framebuffer using the current
global brightness.

If the LED transport cannot accept a frame because it is busy, the interpreter
must leave the program counter on `SHOW` and yield. It retries on a later process
call without spinning.

When the transport accepts the frame, the interpreter advances past `SHOW` and
enters a frame-wait state. It must not execute a subsequent framebuffer-mutating
instruction until the transport reports idle after its reset-low interval. This
preserves the transport rule that the submitted framebuffer remains immutable
while busy. Completion is checked cooperatively; `SHOW` never blocks.

A transport clock or transfer error is an execution error and selects fallback
behavior at the application integration layer.

Brightness is applied only to transmitted values. It must not destructively
modify the logical framebuffer. For each color component, the exact scaled
value is:

```text
scaled = (component * level + 127) / 255
```

The calculation uses an intermediate type wide enough for the multiplication.
At level 255 the component is unchanged; at level 0 it is zero.

### `0x05 WAIT millisecondsLo millisecondsHi`

Advance past `WAIT`, store the current monotonic millisecond tick and requested
duration (or an equivalent wake deadline), and yield immediately. Resume
instruction execution only when at least the requested unsigned duration has
elapsed. The elapsed-time check must use wrap-safe unsigned arithmetic.

All `u16` durations from 0 through 65535 are valid. `WAIT 0` still yields once:
it may resume on the next interpreter process call, but not later in the call
that decoded it. Time spent waiting for a previous `SHOW` to complete does not
count toward a `WAIT` that has not yet been decoded.

### `0x06 SHIFT direction`

Shift the logical framebuffer by one pixel and fill the vacated pixel with
black. This does not transmit.

| Direction | Meaning |
|---:|---|
| `0` | Toward lower indices: new pixel `i = old pixel i + 1`; last pixel becomes black |
| `1` | Toward higher indices: new pixel `i = old pixel i - 1`; pixel 0 becomes black |

Every other direction value is invalid. Implementations must copy in an order
that preserves source pixels without allocating another full framebuffer.

### `0x07 LOOP repetitions`

Push a loop frame whose body begins at the instruction immediately following
`LOOP`.

- Values 1 through 255 execute the body exactly that many times in total.
- Value 0 repeats forever.

The matching `END_LOOP` is determined by structural nesting, not by a stored
jump offset. Entering a fifth nested loop exceeds the version-1 limit and is an
error; a conforming image validator rejects it before execution.

### `0x08 END_LOOP`

Operate on the innermost active loop frame:

- For an infinite loop, jump to its body start.
- If a finite loop has more than one iteration remaining, decrement the
  remaining count and jump to its body start.
- If its final iteration is complete, pop the loop frame and continue after
  `END_LOOP`.

`END_LOOP` without a matching active `LOOP` is invalid. Empty finite and
infinite loop bodies are permitted, but the per-call instruction budget still
forces cooperative yielding.

### `0x09 BRIGHTNESS level`

Set global brightness to `level` for subsequent `SHOW` instructions. Every
8-bit value is valid. This instruction does not alter logical framebuffer bytes
and does not transmit.

## Structural validation

Before any scenario from an EEPROM image is executed, validate its complete
byte range linearly using instruction lengths and a loop-depth counter.
Validation must reject:

- An unknown or reserved opcode.
- An instruction whose required bytes extend beyond the scenario boundary.
- `SET_PIXEL` with an index outside the image pixel count.
- `SHIFT` with a direction other than 0 or 1.
- A fifth nested `LOOP`.
- `END_LOOP` without a matching preceding `LOOP`.
- `END` while loop depth is not zero.
- `END` anywhere except the final byte.
- A scenario whose final byte is not the sole structurally valid `END`.
- Any arithmetic overflow while advancing the byte offset.

Color, brightness, loop repetition, and 16-bit wait values use their complete
encoded ranges and need no further range validation.

Structural validation does not try to prove that `END` is reachable. Therefore
a scenario may contain a structurally closed `LOOP 0` followed by its required
final `END` even though normal execution remains in the loop until scenario
selection cancels it.

## Runtime states and errors

A version-1 interpreter needs at least these externally distinguishable states:

- stopped;
- runnable;
- waiting for a time deadline;
- waiting for frame transport completion;
- error.

Runtime errors include:

- Executing outside the selected scenario bounds.
- Encountering bytecode that differs from or bypassed successful validation.
- Pixel index or loop-stack violations.
- Program-counter or boundary arithmetic overflow.
- LED transport clock or transfer failure.

An error must stop bytecode execution immediately. Application integration must
hold or restore WS2812 DATA low as the transport requires, discard the invalid
VM context, and activate a built-in flash-resident fallback scenario. It must
not retry corrupted EEPROM bytecode in a tight loop.

## Scenario cancellation and selection

Button-driven scenario selection may cancel any interpreter state, including a
time wait or infinite loop. If a frame transfer is active, application logic
must wait cooperatively for transport completion or bounded transport recovery
before clearing or modifying the submitted framebuffer. It then resets the VM
context, clears the framebuffer, loads the next validated scenario, and begins
from that scenario's first byte.

Cancellation and selection never write EEPROM in version 1.

## Assembly notation examples

Red frame repeated every second:

```asm
LOOP 0
    FILL 255 0 0
    SHOW
    WAIT 1000
END_LOOP
END
```

Encoded bytes:

```text
07 00 02 FF 00 00 04 05 E8 03 08 00
```

Set pixel 3 to half-bright blue, transmit it, and stop:

```asm
CLEAR
SET_PIXEL 3 0 0 255
BRIGHTNESS 128
SHOW
END
```

Encoded bytes:

```text
01 03 03 00 00 FF 09 80 04 00
```
