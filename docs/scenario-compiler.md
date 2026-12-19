# Scenario compiler

`tools/scenario_compiler.py` compiles instruction-set version-1 source files
into a 512-byte v1 image (default) or a 4,096-byte v2 library show. It uses
Python 3.10+ and the standard library only, without hardware access.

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
    scenarios/red-green-blue.asm scenarios/rainbow-flow.asm
```

On success, the compiler reports each bytecode size, packed utilization,
and the complete image SHA-256. Both formats use
`0xFF` after `imageLength`. On failure, it prints a source path and line number
and does not create the requested output file.

## Build a v2 show offline

Use `--format v2` explicitly. The [v2 image](show-image-v2.md) requires exactly
20 pixels and still uses instruction set v1. The default `--format v1` never
upgrades an oversized image. **The uploader accepts only v1. The installed
[library firmware](show-control.md) can read but not install v2 shows.** These commands create local files only. Use a fresh
output directory for disassembly.

```sh
mkdir -p build
python3 tools/scenario_compiler.py --format v2 --pixels 20 \
    -o build/christmas-show.bin scenarios/mist.asm scenarios/christmas-lights.asm \
    scenarios/rainbow-breathe.asm scenarios/rainbow-flow.asm \
    scenarios/red-green-blue.asm scenarios/snowfall.asm
python3 tools/scenario_disassembler.py build/christmas-show.bin -o build/show-sources
python3 tools/scenario_compiler.py --format v2 --pixels 20 \
    -o build/rebuilt.bin build/show-sources/scenario-*.asm
cmp build/christmas-show.bin build/rebuilt.bin
```

The six entries use 1,040 of 4,096 bytes with 3,056 free. The header and
directory use 40 bytes. A single entry can use 4,076 bytes including END.
The [disassembler](scenario-disassembler.md) checks the entire file before
export, even when printing just one entry. Keep original sources outside
`build/`; `make clean` removes generated files.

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
configured pixels through dim red, green, and blue at one-second intervals.

The supported mnemonics and argument semantics are authoritative in
[`instruction-set.md`](instruction-set.md). The compiler enforces the four-level
loop limit, target pixel range, fixed instruction lengths, 16-scenario limit,
and selected storage capacity before packing directory offsets.

## Testing

Run the compiler and firmware host suites together:

```sh
make test
```

The compiler tests reproduce the documented 42-byte image prefix, CRC
`0xADAD83E0`, and padded-image SHA-256 from
[`eeprom-image-format.md`](eeprom-image-format.md).
