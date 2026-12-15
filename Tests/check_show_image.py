#!/usr/bin/env python3
"""Feed the portable C tests the host decoder's verdict and exact image bytes."""

from pathlib import Path
import struct
import subprocess
import sys

import test_show_image_v2_vectors as vectors

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import scenario_compiler as compiler  # noqa: E402
import scenario_disassembler as decoder  # noqa: E402


def main() -> None:
    records = bytearray()

    def add(data: bytes, expected: bool) -> None:
        try:
            decoder.parse_image(data, required_version=2)
            valid = True
        except decoder.DisassembleError:
            valid = False
        if valid != expected:
            raise AssertionError('unexpected host verdict')
        records.extend(struct.pack('<BH', valid, len(data)))
        records.extend(data)

    for data in vectors.valid_vectors().values():
        add(data, True)
    for data in vectors.invalid_vectors().values():
        add(data, False)
    names = ('mist', 'christmas-lights', 'rainbow-breathe', 'rainbow-flow',
             'red-green-blue', 'snowfall')
    examples = [ROOT / 'scenarios' / (name + '.asm') for name in names]
    add(compiler.compile_files(examples, 20, storage_version=2)[0], True)
    legacy = compiler.build_image([b'\0'], 20)
    add(legacy, False)
    add(legacy.ljust(4096, b'\xff'), False)

    # Defer a two-byte LOOP at byte 31, then span both byte and opcode yields.
    prefix = b'\x02\x01\x02\x03' * 7 + b'\x05\x00\x00'
    add(vectors._fixture(prefix + b'\x07\x02' + b'\x01' * 32 + b'\x08\x00'), True)
    add(vectors._fixture(prefix + b'\x07\x02' + b'\x01' * 32 + b'\x00'), False)
    # Move each multi-byte instruction across the 32-byte budget boundary.
    for instruction in ('02 00 ff 03', '03 13 ff 02 01', '05 ff ff', '06 01', '09 ff'):
        for extra in range(4):
            start = b'\x02\x00\x00\x00' * 7 + b'\x01' * extra
            add(vectors._fixture(start + bytes.fromhex(instruction) + b'\0'), True)
    # Compare every possible instruction byte at a fresh pass boundary.
    for opcode in range(256):
        add(vectors._fixture(b'\x01' * 16 + bytes([opcode, 0])), opcode in (1, 4))
    subprocess.run([sys.argv[1]], input=records, check=True)


if __name__ == '__main__':
    main()
