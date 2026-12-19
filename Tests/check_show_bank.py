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
    if len(sys.argv) > 2:
        # Distinct looping programs keep emitting frames throughout a long scan.
        loop = vectors._fixture(*(bytes.fromhex(f'07 00 02 {i:02x} 00 00 04 08 00')
                                  for i in range(1, 17)))
        blank = b'\xff' * 8192
        fixtures = [
            bank(loop, 1, 0, 42), bank(good['mixed'], 1, 1, 41),
            bank(good['minimum'], 2, 0, 0xffffffff), bank(loop, 2, 1, 0),
            blank, blank,
            bank(loop, 4, 0, 7), bank(loop, 4, 1, 7),
            bank(loop, 5, 0, 10), blank,
            bank(vectors.invalid_vectors()['bad-crc'], 6, 0, 8), blank,
            bank(good['4096'], 7, 0, 1), blank,
            blank, bank(good['mixed'], 8, 1, 3),
            bank(loop, 1, 0, 43), bank(good['mixed'], 1, 0, 42),
        ]
        boot, _ = compiler.compile_files(files[1:3], 20, storage_version=1)
        fixtures.append(boot)
        for mode in ('normal', 'dma-error', 'timeout', 'clock', 'fallback', 'lost-binding'):
            subprocess.run([sys.argv[2], mode], input=b''.join(fixtures), check=True)
        if len(sys.argv) > 3:
            for mode in ('normal', 'fallback', 'blank', 'wrong-id'):
                media = [blank] * 16 + fixtures[16:] if mode == 'blank' else fixtures
                subprocess.run([sys.argv[3], mode], input=b''.join(media), check=True)


if __name__ == '__main__':
    main()
