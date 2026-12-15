#!/usr/bin/env python3
"""Generate independent logical bank records for the offline C model."""

import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import zlib

import test_show_image_v2_vectors as vectors

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import scenario_compiler as compiler  # noqa: E402


def bank(image: bytes, show: int, side: int, generation: int) -> bytes:
    """Seal even malformed inner images so outer integrity cannot mask them."""
    header = struct.pack('<4sBBBBII', b'XBNK', 1, show, side, 2, generation, generation ^ 0xffffffff)
    header += image[8:10] + image[6:8] + struct.pack('<I', zlib.crc32(image)) + b'\xff' * 4
    header += struct.pack('<I', zlib.crc32(header))
    return image + (header.ljust(256, b'\xff') + b'DONE').ljust(4096, b'\xff')


def main() -> None:
    good = vectors.valid_vectors()
    mixed = bank(good['mixed'], 1, 0, 42)
    if hashlib.sha256(mixed).hexdigest() != '4d8095d9ba505b00bf471b1e3d14bbc9c0517f404052cb90f7d8893638750e14':
        raise AssertionError('reference bank changed')
    names = ('mist', 'christmas-lights', 'rainbow-breathe', 'rainbow-flow',
             'red-green-blue', 'snowfall')
    files = [ROOT / 'scenarios' / (name + '.asm') for name in names]
    show, _ = compiler.compile_files(files, 20, storage_version=2)
    # Full sixteen-bank fixture. Untouched neighbors have distinct identities.
    data = bytearray()
    for number in range(1, 9):
        for side in range(2):
            data.extend(bank(good['mixed'], number, side, 42 - side))
    # Old destination, retained winner, replacement. Test rollover both ways.
    for side in range(2):
        data.extend(bank(good['mixed'], 5, side, 0xfffffffe))
        data.extend(bank(good['minimum'], 5, 1 - side, 0xffffffff))
        data.extend(bank(show, 5, side, 0))
    for valid, cases in ((True, good), (False, vectors.invalid_vectors())):
        for image in cases.values():
            if len(image) == 4096:
                data.append(valid)
                data.extend(bank(image, 1, 0, 42))
    subprocess.run([sys.argv[1]], input=data, check=True)


if __name__ == '__main__':
    main()
