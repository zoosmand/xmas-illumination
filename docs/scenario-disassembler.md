# Scenario disassembler

`tools/scenario_disassembler.py` converts a validated 512-byte v1 image or
4,096-byte [v2 show](show-image-v2.md) into canonical sources. It requires Python
3.10 or later and uses only the standard library.

The disassembler performs no hardware or EEPROM access. Capture or obtain the
image separately before using the tool.

## Disassemble an image

```sh
python3 tools/scenario_disassembler.py \
    --output build/disassembled \
    image.bin
```

The output path must not already exist. On success it contains:

```text
build/disassembled/
├── manifest.json
├── scenario-00.asm
├── scenario-01.asm
└── ...
```

The manifest records format versions, pixel and scenario counts, declared image
length, CRC, complete input SHA-256, and each scenario's offset, length, file,
and bytecode SHA-256.

Publication is atomic: validation and decoding finish before a temporary output
directory is created, and that directory is renamed only after every source and
the manifest have been written. Invalid input leaves no partial output. An
existing output directory is never overwritten.

## Inspect one scenario

Print one zero-based scenario directly to standard output:

```sh
python3 tools/scenario_disassembler.py --scenario 0 image.bin
```

This mode still validates the complete image and every scenario before printing
anything.

## Validation

The tool rejects, on the first failure:

- files whose size and version do not match (512 bytes for v1, 4,096 for v2);
- v2 images with a pixel count other than 20, a nonzero reserved byte or
  any padding byte other than `0xFF`;
- incorrect magic, completion marker, versions, counts, lengths, or directory
  entry size;
- CRC mismatch;
- directory gaps, overlap, disorder, zero lengths, or out-of-range entries;
- unknown or truncated instructions;
- out-of-range pixel indices or SHIFT directions;
- unmatched loops or nesting deeper than four levels;
- `END` inside a loop, before the final byte, or missing at the final byte.

Only v1 ignores bytes beyond the packed length; recompilation normalizes
that padding to `0xFF`. For v2 every byte must round-trip exactly. Use the
manifest's `storageVersion` to choose the [compiler format](scenario-compiler.md#build-a-v2-show-offline)
when rebuilding: `--format v2` for version 2. The disassembler never retries
an invalid image as another format.

## Canonical source

- Mnemonics are uppercase.
- Numeric operands are unsigned decimal.
- Loop bodies use four-space indentation.
- Each instruction occupies one line.
- Every file ends with a newline.

Canonical formatting changes no bytecode. Passing the generated scenario files
to `scenario_compiler.py` in manifest order reproduces the same directory and
instruction bytes.

## Testing

```sh
make test
```

The tests cover the documented image, the installed red-green-blue image, all
version-1 opcodes and operand boundaries, 1 and 16 scenarios, compiler round
trips, ignored padding, atomic publication, stdout inspection, and the specified
negative conformance cases.
