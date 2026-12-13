# Scenario compiler

`tools/scenario_compiler.py` compiles instruction-set version-1 source files
into one deterministic 512-byte EEPROM image. It requires Python 3.10 or later,
uses only the standard library, and does not access hardware.

## Usage

Pass one source file per scenario in selection order. The physical pixel
count is mandatory: use `--pixels 20` for RET6 or `--pixels 16` for v0.0.1.
Recompile older sources for RET6; review fixed indices and shift counts
because compilation does not stretch an effect to fill extra pixels.
The output is the inner image, not a complete NOR slot.

```sh
python3 tools/scenario_compiler.py \
    --pixels 20 \
    --output build/scenarios.bin \
    scenarios/red.asm scenarios/green.asm
```

On success, the compiler reports each bytecode size, total EEPROM utilization,
and the complete image SHA-256. The output is always exactly 512 bytes and uses
`0xFF` after `imageLength`. On failure, it prints a source path and line number
and does not create the requested output file.

## Source syntax

- One instruction per line.
- Instruction and mnemonic case is ignored.
- Arguments are separated by whitespace.
- Integer arguments are ASCII decimal digits or `0x`/`0X` hexadecimal digits.
- `#` and `;` begin comments.
- Blank lines are ignored.
- Every source must contain exactly one final `END` at loop depth zero.

Example:

```asm
# Blink red forever.
LOOP 0
    FILL 255 0 0
    SHOW
    WAIT 1000
    CLEAR
    SHOW
    WAIT 1000
END_LOOP
END
```

A ready-to-compile single-scenario example is available at
[`scenarios/red-green-blue.asm`](../scenarios/red-green-blue.asm). It cycles all
16 pixels through dim red, green, and blue at one-second intervals.

The supported mnemonics and argument semantics are authoritative in
[`instruction-set.md`](instruction-set.md). The compiler enforces the four-level
loop limit, target pixel range, fixed instruction lengths, 16-scenario limit,
and 512-byte EEPROM capacity.

## Testing

Run the compiler and firmware host suites together:

```sh
make test
```

The compiler tests reproduce the documented 42-byte image prefix, CRC
`0xADAD83E0`, and padded-image SHA-256 from
[`eeprom-image-format.md`](eeprom-image-format.md).
