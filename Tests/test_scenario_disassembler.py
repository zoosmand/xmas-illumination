#!/usr/bin/env python3
"""Tests for the version-1 scenario image disassembler."""

from contextlib import redirect_stderr, redirect_stdout
import binascii
import hashlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import scenario_compiler as compiler  # noqa: E402
import scenario_disassembler as disassembler  # noqa: E402


def documented_image() -> bytes:
    first = compiler.compile_scenario(
        "LOOP 0\nFILL 255 0 0\nSHOW\nWAIT 1000\nEND_LOOP\nEND\n", 16
    )
    second = compiler.compile_scenario("FILL 0 255 0\nSHOW\nEND\n", 16)
    return compiler.build_image([first, second], 16)


def replace_crc(image: bytearray) -> None:
    image_length = int.from_bytes(image[8:10], "little")
    crc = binascii.crc32(image[0:12] + image[16:image_length]) & 0xFFFFFFFF
    image[12:16] = struct.pack("<I", crc)


class ScenarioDisassemblerTests(unittest.TestCase):
    def test_documented_vector_round_trip(self):
        image = documented_image()
        parsed = disassembler.parse_image(image, "documented.bin")
        self.assertEqual(parsed.pixels, 16)
        self.assertEqual(parsed.image_length, 42)
        self.assertEqual(
            parsed.scenarios[0].source,
            "LOOP 0\n"
            "    FILL 255 0 0\n"
            "    SHOW\n"
            "    WAIT 1000\n"
            "END_LOOP\n"
            "END\n",
        )
        self.assertEqual(
            parsed.scenarios[1].source,
            "FILL 0 255 0\nSHOW\nEND\n",
        )
        rebuilt = compiler.build_image([
            compiler.compile_scenario(scenario.source, parsed.pixels)
            for scenario in parsed.scenarios
        ], parsed.pixels)
        self.assertEqual(rebuilt, image)

    def test_installed_example_round_trip(self):
        source = (Path(__file__).resolve().parents[1]
                  / "scenarios" / "red-green-blue.asm")
        image, _ = compiler.compile_files([source], 16)
        self.assertEqual(
            hashlib.sha256(image).hexdigest(),
            "e1915b91b2245dbe1edce00b1e705523655ec8fc7e37f54ff80362dee994bca0",
        )
        parsed = disassembler.parse_image(image)
        rebuilt = compiler.build_image([
            compiler.compile_scenario(parsed.scenarios[0].source, parsed.pixels)
        ], parsed.pixels)
        self.assertEqual(rebuilt, image)

    def test_all_opcodes_and_complete_operands(self):
        source = (
            "CLEAR\nFILL 0 255 1\nSET_PIXEL 31 255 0 254\nSHOW\n"
            "WAIT 65535\nSHIFT 0\nSHIFT 1\nLOOP 255\n"
            "    BRIGHTNESS 255\nEND_LOOP\nEND\n"
        )
        bytecode = compiler.compile_scenario(source, 32)
        parsed = disassembler.parse_image(compiler.build_image([bytecode], 32))
        self.assertEqual(compiler.compile_scenario(parsed.scenarios[0].source, 32),
                         bytecode)

    def test_one_and_sixteen_scenarios(self):
        end = compiler.compile_scenario("END\n", 1)
        self.assertEqual(len(disassembler.parse_image(
            compiler.build_image([end], 1)).scenarios), 1)
        self.assertEqual(len(disassembler.parse_image(
            compiler.build_image([end] * 16, 32)).scenarios), 16)

    def test_padding_is_ignored(self):
        image = bytearray(documented_image())
        image[100] = 0x12
        parsed = disassembler.parse_image(bytes(image))
        self.assertEqual(parsed.image_length, 42)

    def test_header_and_crc_errors(self):
        cases = []
        image = bytearray(documented_image())
        image[0] = 0
        cases.append((image, "invalid magic"))
        image = bytearray(documented_image())
        image[4] = 2
        cases.append((image, "unsupported storage version"))
        image = bytearray(documented_image())
        image[5] = 2
        cases.append((image, "unsupported instruction version"))
        image = bytearray(documented_image())
        image[6] = 0
        cases.append((image, "scenario count"))
        image = bytearray(documented_image())
        image[7] = 0
        cases.append((image, "pixel count"))
        image = bytearray(documented_image())
        image[8:10] = b"\x00\x00"
        cases.append((image, "minimum packed size"))
        image = bytearray(documented_image())
        image[10] = 5
        cases.append((image, "entry size"))
        image = bytearray(documented_image())
        image[11] = 0
        cases.append((image, "completion marker"))
        image = bytearray(documented_image())
        image[12] ^= 1
        cases.append((image, "CRC mismatch"))
        for image, message in cases:
            with self.subTest(message=message):
                with self.assertRaisesRegex(disassembler.DisassembleError, message):
                    disassembler.parse_image(bytes(image), "bad.bin")
        with self.assertRaisesRegex(disassembler.DisassembleError, "file size"):
            disassembler.parse_image(b"XMAS", "short.bin")

    def test_directory_errors(self):
        image = bytearray(documented_image())
        image[16:18] = struct.pack("<H", 25)
        replace_crc(image)
        with self.assertRaisesRegex(disassembler.DisassembleError,
                                     "does not match packed offset"):
            disassembler.parse_image(bytes(image))

        image = bytearray(documented_image())
        image[18:20] = b"\x00\x00"
        replace_crc(image)
        with self.assertRaisesRegex(disassembler.DisassembleError, "zero length"):
            disassembler.parse_image(bytes(image))

        image = bytearray(documented_image())
        image[22:24] = struct.pack("<H", 7)
        replace_crc(image)
        with self.assertRaisesRegex(disassembler.DisassembleError,
                                     "extends beyond image length"):
            disassembler.parse_image(bytes(image))

    def test_bytecode_errors(self):
        invalid = [
            (b"\xFF\x00", "unknown opcode"),
            (b"\x02\x01\x02", "truncated FILL"),
            (b"\x03\x10\x00\x00\x00\x00", "pixel index"),
            (b"\x06\x02\x00", "SHIFT direction"),
            (b"\x08\x00", "no matching LOOP"),
            (b"\x07\x01" * 5 + b"\x08" * 5 + b"\x00", "exceeds 4"),
            (b"\x07\x01\x00", "END occurs inside a LOOP"),
            (b"\x00\x00", "END is not the final byte"),
            (b"\x01", "missing final END"),
        ]
        for bytecode, message in invalid:
            with self.subTest(message=message):
                image = compiler.build_image([bytecode], 16)
                with self.assertRaisesRegex(disassembler.DisassembleError, message):
                    disassembler.parse_image(image, "bad.bin")

    def test_directory_output_manifest_and_round_trip(self):
        image = documented_image()
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            input_path = root / "image.bin"
            output = root / "sources"
            input_path.write_bytes(image)
            with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                result = disassembler.main([
                    "-o", str(output), str(input_path)
                ])
            self.assertEqual(result, 0)
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual(manifest["scenarioCount"], 2)
            self.assertEqual(manifest["crc32"], "0xADAD83E0")
            paths = [output / entry["file"] for entry in manifest["scenarios"]]
            rebuilt, sizes = compiler.compile_files(paths, manifest["pixelCount"])
            self.assertEqual(rebuilt, image)
            self.assertEqual(sizes, [12, 6])

    def test_stdout_mode_and_invalid_index(self):
        with tempfile.TemporaryDirectory() as temporary:
            image_path = Path(temporary) / "image.bin"
            image_path.write_bytes(documented_image())
            output = io.StringIO()
            with redirect_stdout(output), redirect_stderr(io.StringIO()):
                result = disassembler.main([
                    "--scenario", "1", str(image_path)
                ])
            self.assertEqual(result, 0)
            self.assertEqual(output.getvalue(), "FILL 0 255 0\nSHOW\nEND\n")
            with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                result = disassembler.main([
                    "--scenario", "2", str(image_path)
                ])
            self.assertEqual(result, 1)

    def test_invalid_input_and_existing_output_leave_no_partial_result(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bad = root / "bad.bin"
            output = root / "sources"
            bad.write_bytes(b"not an image")
            with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                result = disassembler.main(["-o", str(output), str(bad)])
            self.assertEqual(result, 1)
            self.assertFalse(output.exists())

            good = root / "good.bin"
            good.write_bytes(documented_image())
            output.mkdir()
            marker = output / "keep.txt"
            marker.write_text("keep", encoding="utf-8")
            with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                result = disassembler.main(["-o", str(output), str(good)])
            self.assertEqual(result, 1)
            self.assertEqual(marker.read_text(encoding="utf-8"), "keep")


if __name__ == "__main__":
    unittest.main()
