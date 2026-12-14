#!/usr/bin/env python3
"""Compile, validate, and round-trip every committed scenario example."""

import hashlib
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import scenario_compiler as compiler  # noqa: E402
import scenario_disassembler as disassembler  # noqa: E402

SHOW_SCENARIOS = [
    ROOT / "scenarios" / "red-green-blue.asm",
    ROOT / "scenarios" / "christmas-lights.asm",
    ROOT / "scenarios" / "rainbow-breathe.asm",
    ROOT / "scenarios" / "snowfall.asm",
]
SCENARIOS = SHOW_SCENARIOS + [ROOT / "scenarios" / "mist.asm"]
EXPECTED_LENGTHS = [31, 174, 132, 35, 490]
EXPECTED_BUNDLE_SHA256 = (
    "2cdaa9b7ee3c02c993ac3f38b2c663d3b600ed727b7f3541236c45546c7f331a"
)
EXPECTED_MIST_SHA256 = {
    16: "a226f89b459fd44d7f2cc59ff1b085b9b59cb51661ea518b83998355965fe987",
    20: "f0915fcb1a6d0dc4182af72543ae9074ffc78d94cdbb7ec0278783837ccce5c2",
}


class ScenarioExampleTests(unittest.TestCase):
    def test_each_example_round_trips_exact_bytecode(self):
        for path, expected_length in zip(SCENARIOS, EXPECTED_LENGTHS):
            with self.subTest(path=path.name):
                source = path.read_text(encoding="utf-8")
                bytecode = compiler.compile_scenario(source, 16, str(path))
                self.assertEqual(len(bytecode), expected_length)
                image = compiler.build_image([bytecode], 16)
                parsed = disassembler.parse_image(image, path.name)
                rebuilt = compiler.compile_scenario(
                    parsed.scenarios[0].source, parsed.pixels,
                    f"disassembled-{path.name}",
                )
                self.assertEqual(rebuilt, bytecode)

    def test_complete_show_fits_one_eeprom_image(self):
        image, lengths = compiler.compile_files(SHOW_SCENARIOS, 16)
        self.assertEqual(lengths, EXPECTED_LENGTHS[:-1])
        self.assertEqual(int.from_bytes(image[8:10], "little"), 404)
        self.assertEqual(
            hashlib.sha256(image).hexdigest(), EXPECTED_BUNDLE_SHA256
        )
        parsed = disassembler.parse_image(image, "christmas-show.bin")
        self.assertEqual(parsed.pixels, 16)
        self.assertEqual(len(parsed.scenarios), 4)
        rebuilt = compiler.build_image([
            compiler.compile_scenario(scenario.source, parsed.pixels)
            for scenario in parsed.scenarios
        ], parsed.pixels)
        self.assertEqual(rebuilt, image)

    def test_mist_standalone_image_is_pinned(self):
        mist = SCENARIOS[-1]
        for pixels, digest in EXPECTED_MIST_SHA256.items():
            with self.subTest(pixels=pixels):
                image, lengths = compiler.compile_files([mist], pixels)
                self.assertEqual(lengths, [490])
                self.assertEqual(int.from_bytes(image[8:10], "little"), 510)
                self.assertEqual(hashlib.sha256(image).hexdigest(), digest)
                parsed = disassembler.parse_image(image, mist.name)
                code = compiler.compile_scenario(parsed.scenarios[0].source, pixels)
                self.assertEqual(compiler.build_image([code], pixels), image)

    def test_examples_keep_bench_brightness_bounded(self):
        for path in SCENARIOS:
            bytecode = compiler.compile_scenario(
                path.read_text(encoding="utf-8"), 16, str(path)
            )
            position = 0
            levels = []
            while position < len(bytecode):
                opcode = bytecode[position]
                mnemonic, spec = disassembler.OPCODES[opcode]
                position += 1
                arguments = []
                for kind in spec.arguments:
                    width = 2 if kind == "u16" else 1
                    arguments.append(int.from_bytes(
                        bytecode[position:position + width], "little"
                    ))
                    position += width
                if mnemonic == "BRIGHTNESS":
                    levels.append(arguments[0])
            self.assertTrue(levels, f"{path.name} has no brightness limit")
            self.assertLessEqual(max(levels), 224, path.name)


if __name__ == "__main__":
    unittest.main()
