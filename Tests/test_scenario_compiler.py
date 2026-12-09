#!/usr/bin/env python3
"""Tests for the dependency-free scenario compiler."""

from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import scenario_compiler as compiler  # noqa: E402


class ScenarioCompilerTests(unittest.TestCase):
    def test_documented_image_vector(self):
        first = compiler.compile_scenario(
            """LOOP 0
FILL 255 0 0
SHOW
WAIT 1000
END_LOOP
END
""", 16, "red.asm")
        second = compiler.compile_scenario(
            "FILL 0 255 0\nSHOW\nEND\n", 16, "green.asm")
        image = compiler.build_image([first, second], 16)

        expected_prefix = bytes.fromhex(
            "58 4D 41 53 01 01 02 10 2A 00 04 A5 E0 83 AD AD "
            "18 00 0C 00 24 00 06 00 "
            "07 00 02 FF 00 00 04 05 E8 03 08 00 "
            "02 00 FF 00 04 00"
        )
        self.assertEqual(image[:42], expected_prefix)
        self.assertEqual(image[42:], b"\xFF" * 470)
        self.assertEqual(
            hashlib.sha256(image).hexdigest(),
            "f404a912c783791b7ac1a6fe564b8b56e1e49922fad0cb92d886098829c8d5e4",
        )

    def test_all_instruction_encodings_and_comments(self):
        source = """
# comment
CLEAR
FILL 1 2 0x03 ; RGB
SET_PIXEL 15 4 5 6
SHOW
WAIT 0x1234
SHIFT 1
LOOP 2
BRIGHTNESS 128
END_LOOP
END
"""
        self.assertEqual(
            compiler.compile_scenario(source, 16),
            bytes.fromhex(
                "01 02 01 02 03 03 0F 04 05 06 04 05 34 12 "
                "06 01 07 02 09 80 08 00"
            ),
        )

    def test_one_and_sixteen_scenarios(self):
        one = compiler.compile_scenario("END", 16)
        self.assertEqual(len(compiler.build_image([one], 16)), 512)
        image = compiler.build_image([one] * 16, 16)
        self.assertEqual(image[6], 16)
        self.assertEqual(int.from_bytes(image[8:10], "little"), 96)

    def test_exact_capacity_and_overflow(self):
        exact = compiler.compile_scenario("CLEAR\n" * 491 + "END\n", 16)
        image = compiler.build_image([exact], 16)
        self.assertEqual(int.from_bytes(image[8:10], "little"), 512)
        overflow = compiler.compile_scenario("CLEAR\n" * 492 + "END\n", 16)
        with self.assertRaisesRegex(compiler.CompileError, "exceeds 512 by 1"):
            compiler.build_image([overflow], 16)

    def test_source_errors(self):
        cases = [
            ("NOPE\nEND", "unknown instruction"),
            ("FILL 1 2\nEND", "expects 3 argument"),
            ("FILL 256 0 0\nEND", "exceeds 255"),
            ("SET_PIXEL 16 0 0 0\nEND", "outside 0..15"),
            ("SHIFT 2\nEND", "must be 0 or 1"),
            ("END_LOOP\nEND", "no matching LOOP"),
            ("LOOP 1\nEND", "END occurs inside a LOOP"),
            ("END\nCLEAR", "instruction appears after END"),
            ("CLEAR", "missing final END"),
            ("LOOP 1\n" * 5 + "END_LOOP\n" * 5 + "END", "exceeds 4"),
        ]
        for source, message in cases:
            with self.subTest(message=message):
                with self.assertRaisesRegex(compiler.CompileError, message):
                    compiler.compile_scenario(source, 16, "bad.asm")

    def test_integer_syntax_is_limited_to_documented_ascii_forms(self):
        accepted = compiler.compile_scenario(
            "FILL 10 0x0A 0X0a\nWAIT 0010\nEND\n", 16
        )
        self.assertEqual(accepted, bytes.fromhex("02 0A 0A 0A 05 0A 00 00"))
        for token in ("0b11", "0o7", "1_0", "+5", "-0", "５"):
            with self.subTest(token=token):
                with self.assertRaisesRegex(compiler.CompileError,
                                             "invalid integer"):
                    compiler.compile_scenario(f"BRIGHTNESS {token}\nEND\n", 16)

    def test_missing_end_has_end_of_file_line_number(self):
        with self.assertRaisesRegex(
            compiler.CompileError,
            r"missing.asm:3: missing final END at end of file",
        ):
            compiler.compile_scenario("CLEAR\nSHOW\n", 16, "missing.asm")

    def test_utf8_bom_is_accepted_from_file(self):
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary) / "bom.asm"
            source.write_bytes(b"\xEF\xBB\xBFCLEAR\nEND\n")
            image, sizes = compiler.compile_files([source], 16)
            self.assertEqual(sizes, [2])
            self.assertEqual(len(image), 512)

    def test_cli_warns_for_two_byte_loader_tail_and_uses_umask_mode(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            source = directory / "scenario.asm"
            output = directory / "image.bin"
            source.write_text(
                "BRIGHTNESS 64\nLOOP 0\n"
                "FILL 255 0 0\nSHOW\nWAIT 1000\n"
                "FILL 0 255 0\nSHOW\nWAIT 1000\n"
                "FILL 0 0 255\nSHOW\nWAIT 1000\n"
                "END_LOOP\nEND\n",
                encoding="utf-8",
            )
            current_umask = os.umask(0)
            os.umask(current_umask)
            errors = io.StringIO()
            with redirect_stderr(errors), redirect_stdout(io.StringIO()):
                result = compiler.main([
                    "--pixels", "16", "-o", str(output), str(source)
                ])
            self.assertEqual(result, 0)
            self.assertIn("exact two-byte final loader read", errors.getvalue())
            self.assertEqual(stat.S_IMODE(output.stat().st_mode),
                             0o666 & ~current_umask)
            self.assertEqual(int.from_bytes(output.read_bytes()[8:10], "little"),
                             50)

    def test_image_errors(self):
        end = b"\x00"
        with self.assertRaisesRegex(compiler.CompileError, "1..16"):
            compiler.build_image([], 16)
        with self.assertRaisesRegex(compiler.CompileError, "1..16"):
            compiler.build_image([end] * 17, 16)
        with self.assertRaisesRegex(compiler.CompileError, "pixel count"):
            compiler.build_image([end], 0)

    def test_cli_does_not_create_output_on_failure(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            source = directory / "bad.asm"
            output = directory / "image.bin"
            source.write_text("CLEAR\n", encoding="utf-8")
            with redirect_stderr(io.StringIO()):
                result = compiler.main([
                    "--pixels", "16", "-o", str(output), str(source)
                ])
            self.assertEqual(result, 1)
            self.assertFalse(output.exists())

            output.write_bytes(b"previous")
            with redirect_stderr(io.StringIO()):
                result = compiler.main([
                    "--pixels", "16", "-o", str(output), str(source)
                ])
            self.assertEqual(result, 1)
            self.assertEqual(output.read_bytes(), b"previous")


if __name__ == "__main__":
    unittest.main()
