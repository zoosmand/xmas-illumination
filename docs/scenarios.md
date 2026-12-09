# Version-1 scenario library

The committed scenarios use only the finalized version-1 instruction set and
target the confirmed 16-pixel strip. Brightness is deliberately limited for
bench testing with the strip powered directly from its regulated 5 V source.

## Scenarios

### `red-green-blue.asm`

Fills all pixels red, green, and blue for one second each. Global brightness is
64/255. The sequence repeats forever.

### `christmas-lights.asm`

Displays alternating red and green pixels for 500 ms, swaps the two colours for
500 ms, and repeats. Global brightness is 64/255.

### `rainbow-breathe.asm`

Builds a fixed 16-pixel colour wheel and repeatedly changes non-destructive
global brightness through eight levels. Each level is held for 120 ms. The
maximum brightness is 224/255.

### `snowfall.asm`

Places three white or cool-blue snow points, displays them, and shifts them
toward higher pixel indices every 150 ms. After 16 shifts the outer loop clears
and recreates the points, producing a repeating snowfall/chase. Global
brightness is 64/255.

## Compile the complete show

The following order defines S2 selection order:

```sh
python3 tools/scenario_compiler.py \
    --pixels 16 \
    --output build/christmas-show.bin \
    scenarios/red-green-blue.asm \
    scenarios/christmas-lights.asm \
    scenarios/rainbow-breathe.asm \
    scenarios/snowfall.asm
```

The resulting image has:

- 4 scenarios;
- declared image length 404 bytes;
- 108 bytes free;
- complete 512-byte SHA-256
  `2cdaa9b7ee3c02c993ac3f38b2c663d3b600ed727b7f3541236c45546c7f331a`.

S2 advances through this directory order and wraps from snowfall to
red-green-blue. Every transition transmits and holds black before starting the
selected scenario.

The command only creates an image file. It does not access or write EEPROM.
EEPROM installation requires separate explicit authorization, a fresh backup,
marker-last programming, and complete read-back verification.

## Verification

`make test` compiles every scenario, validates it with the disassembler,
round-trips its bytecode, checks the complete bundle hash and size, and verifies
that committed scenarios contain an explicit bounded brightness level.
