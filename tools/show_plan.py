"""Fixed, reviewable first-install plan for show 8. No hardware I/O."""
import hashlib
from pathlib import Path
import struct
import sys
import zlib

import scenario_compiler

BASE = 0x79C000
LEGACY_SHA256 = '8320de8265efa75fb5523c8bb2aeb01d4141c4b368fcbd3f14d329732ecfa1fc'
IMAGE_SHA256 = '96d7821818e2d8f0b29fffff3f943b346dded6da7b09ca23a1119ff47ef0b986'
BANK_SHA256 = '523e135b68bb1165dc365105a039d50bfa9ee6cc3c34a960113f2bcdfadb6982'


def bank() -> bytes:
    """Compile the reviewed six-entry image and seal 8A generation one."""
    folder = Path(__file__).resolve().parents[1] / 'scenarios'
    names = ('mist', 'christmas-lights', 'rainbow-breathe', 'rainbow-flow',
             'red-green-blue', 'snowfall')
    image, _ = scenario_compiler.compile_files(
        [folder / (name + '.asm') for name in names], 20, storage_version=2)
    if hashlib.sha256(image).hexdigest() != IMAGE_SHA256:
        raise ValueError('show image changed; review a new plan')
    header = struct.pack('<4sBBBBII', b'XBNK', 1, 8, 0, 2, 1, 0xfffffffe)
    header += image[8:10] + image[6:8] + struct.pack('<I', zlib.crc32(image)) + b'\xff' * 4
    header += struct.pack('<I', zlib.crc32(header))
    result = image + (header.ljust(256, b'\xff') + b'DONE').ljust(4096, b'\xff')
    if hashlib.sha256(result).hexdigest() != BANK_SHA256:
        raise ValueError('unexpected bank plan')
    return result


def expected_media(first: Path, second: Path, digest: str) -> bytes:
    """Check two distinct full captures against an independently reviewed digest."""
    if first.samefile(second):
        raise ValueError('need two independent backups')
    before = first.read_bytes()
    if (len(before) != 0x800000 or before != second.read_bytes()
            or hashlib.sha256(before).hexdigest() != digest
            or hashlib.sha256(before[0x7fd000:]).hexdigest() != LEGACY_SHA256
            or before[BASE:BASE + 16384] != b'\xff' * 16384):
        raise ValueError('unexpected media or nonblank show 8')
    return before[:BASE] + bank() + before[BASE + 8192:]


if __name__ == '__main__':
    # Only nonblank program slots are embedded in the dedicated SPI gate.
    record = bank()
    slots = record[:1056] + record[4096:4128] + record[4352:4356]
    Path(sys.argv[1]).write_text('static const uint8_t showPlan[] = {\n' +
        ''.join('    ' + ', '.join(f'0x{x:02x}' for x in slots[i:i+16]) + ',\n'
                for i in range(0, len(slots), 16)) + '};\n', encoding='ascii')
