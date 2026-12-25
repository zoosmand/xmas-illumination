# Version-1 scenario library

The examples use the version-1 instruction set. The four-scenario show targets
16 pixels; Mist is tested at both 16 and 20 pixels. Brightness is limited for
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

### `mist.asm`

A faint leading wisp and a broad blue-grey crest move toward higher pixel
indices. Fixed brightness (64/255) avoids rescaling the whole strip on each
shift. Adjacent samples change each transmitted RGB channel by at most one
level, including the loop boundary. Peak output is 17/255.

Each frame uses `WAIT 72` after `SHOW`. With a modeled 3 ms frame barrier
that gives about 13.3 frames/s and a 3.3 s loop (44 samples). This trades the old
six-second global brightness cycle for smoother local transitions. The VM
still shifts one whole pixel per frame, not a fractional pixel.

Mist uses 490 bytes of bytecode and 510 of 512 image bytes. It does not fit
alongside the four-scenario show. Compile separately for the RET6 strip:

```sh
python3 tools/scenario_compiler.py \
    --pixels 20 \
    --output build/mist.bin \
    scenarios/mist.asm
```

Use `--pixels 16` for the original strip. The standalone image SHA-256 values
are pinned for both lengths in `Tests/test_scenario_examples.py`.

## Smooth Mist: reference for motion and frame rate

Use **256-pixel Smooth Mist on the RET6** as the visual reference for future
continuous-motion scenarios. Aim for **100 frames/s (10 ms between frames)**
on this setup. Keep motion speed independent of frame rate: the crest moves
one pixel every 83 ms, with about eight intermediate updates per pixel.
Increasing the frame rate should make motion smoother, not faster.

The [SRAM renderer](../App/Src/mist_smooth.c) interpolates between the 44
A4 samples and uses temporal dithering. At brightness 64/255, each output
channel changes by at most one level per frame. When comparing a new effect,
look for smooth motion through the loop boundary, no visible brightness
jumps and consistent colour at the first pixel.

The [hardware run](https://github.com/zoosmand/xmas-illumination/issues/168#issuecomment-7870027262)
recorded 601 frame submissions in 6,008 ms. The maintainer
[confirmed normal first-pixel output](https://github.com/zoosmand/xmas-illumination/issues/168#issuecomment-7870086294)
after the [TIM1 start correction](hardware.md#production-ws2812-transport).
This reference applies to the dedicated SRAM build
(`make -f Tests/mist_sram.mk`) and to [native show 9](http-api.md#native-256-pixel-shows)
of the opt-in evaluation build (not installed firmware), not to ordinary `mist.asm` VM playback. Both
derive the profile from the verified A4 bytecode. 20-pixel images are never
reinterpreted as 256-pixel programs.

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
