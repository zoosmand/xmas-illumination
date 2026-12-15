"""Independent RET6 show image fixtures. No production encoder or parser imports."""

import hashlib
import struct
import unittest
import zlib


# Packed length, CRC and full-file SHA-256 from a separate bitwise CRC calculation.
REFERENCE = {
    'control': (58, 0x64584885, '6c196280300130e900a02cc7c812ca949bc655bd859405af1a345200dc85b586'),
    'minimum': (21, 0xF83EC7F4, '2fee441c7fd3c6fddfd3c035083046b927fd1e4d3cad0ed428c7321cf256eab5'),
    'mixed': (40, 0xF79FE704, '3ac019bcd9c7f6dffb8a21378d61a92fb4df43e6cd7c65f80c89da487a1c3307'),
    'sixteen': (96, 0x3354956B, '070786d65fc3140e91d0c8353fc81088ccaf7321451534140bd19e8e3c509586'),
    '512': (512, 0x40203360, 'e0a7f4a5ee978d91dd73e5a7c41f38d074f1c678d5d88a30dd2c582aae1545b3'),
    '513': (513, 0x24FDA821, '15339b2ffb8bc4be58b3a688430b66802c3693b6ea5ec1a3d6ee9f83ca00e74b'),
    '4095': (4095, 0x93E72334, '768dc50deed791ba1164b5016adc4f79ab787707b9fcf7f99799722ea07dbfbc'),
    '4096': (4096, 0x634E09B3, '0ca0a2266eba227139e2ce6584220652194555c215d129853338eb5bc76555e3'),
}


def _seal(data: bytearray) -> bytes:
    length = int.from_bytes(data[8:10], 'little')
    struct.pack_into('<I', data, 12, zlib.crc32(data[16:length], zlib.crc32(data[:12])))
    return bytes(data)


def _fixture(*entries: bytes) -> bytes:
    """Pack literal instruction bytes, including intentionally malformed cases."""
    offset = 16 + 4 * len(entries)
    length = offset + sum(map(len, entries))
    if length > 4096:
        raise ValueError('oversized fixture')
    data = bytearray(b'\xff' * 4096)
    struct.pack_into('<4sBBBBHBB', data, 0, b'XMAS', 2, 1, len(entries), 20, length, 4, 0)
    for index, entry in enumerate(entries):
        struct.pack_into('<HH', data, 16 + 4 * index, offset, len(entry))
        data[offset:offset + len(entry)] = entry
        offset += len(entry)
    return _seal(data)


def valid_vectors() -> dict[str, bytes]:
    return {
        # Carry four open loops across both the instruction and byte budgets.
        'control': _fixture(bytes.fromhex('07 00 07 01 07 02 07 FF 09 00 06 00 06 01 09 FF')
                            + b'\x01' * 17 + bytes.fromhex('08 08 08 08 00')),
        'minimum': _fixture(b'\x00'),
        'mixed': _fixture(bytes.fromhex('02 12 34 56 04 05 34 12 00'),
                          bytes.fromhex('03 13 01 02 03 04 00')),
        'sixteen': _fixture(*([b'\x00'] * 16)),
        **{str(n): _fixture(b'\x01' * (n - 21) + b'\x00') for n in (512, 513, 4095, 4096)},
    }


def invalid_vectors() -> dict[str, bytes]:
    """Recompute integrity after structural edits so CRC alone cannot reject them."""
    good = valid_vectors()
    mixed = good['mixed']
    bad = {
        'short-file': good['4095'][:-1],
        'long-file': good['4096'] + b'\xff',
        'bad-crc': mixed[:12] + bytes([mixed[12] ^ 1]) + mixed[13:],
        'dirty-tail': mixed[:-1] + b'\x00',
        'oversized-length': mixed[:8] + b'\x01\x10' + mixed[10:],
        'too-many-entries': _fixture(*([b'\x00'] * 17)),
        'below-minimum': _fixture(b'', b'\x00'),
        'unmatched-loop-end': _fixture(b'\x08\x00'),
        'end-in-loop': _fixture(b'\x07\x01\x00'),
        'unknown-middle': _fixture(b'\x01\x0a\x00'),
        'truncated-at-capacity': _fixture(b'\x01' * 4074 + b'\x05\x00'),
        'early-end': _fixture(b'\x00\x00'),
        'missing-end': _fixture(b'\x01'),
        'truncated-wait': _fixture(b'\x05\x00', b'\x00'),
        'fifth-loop': _fixture(b'\x07\x01' * 5 + b'\x08' * 5 + b'\x00'),
        'bad-shift': _fixture(b'\x06\x02\x00'),
        'last-opcode': _fixture(b'\x01' * 4075 + b'\xff'),
    }
    # Keep both program boundaries valid if either directory check is skipped.
    extra = bytearray(mixed)
    extra[8] = 41
    extra[40] = 0
    bad['unclaimed-after-end'] = _seal(extra)
    for name, pos, value in [
        ('magic', 0, b'Y'), ('version', 4, b'\x01'), ('instruction', 5, b'\x02'),
        ('zero-count', 6, b'\x00'), ('pixels', 7, b'\x10'), ('stride', 10, b'\x05'),
        ('v1-marker', 11, b'\xa5'), ('inside-directory', 16, b'\x17'),
        ('offset-past-end', 20, b'\x29'),
        ('compensated-overlap', 20, b'\x20\x00\x08\x00'),
        ('zero-length', 18, b'\x00'), ('overlap', 20, b'\x20'), ('gap', 20, b'\x22'),
        ('overflow', 22, b'\xff\xff'), ('unclaimed-end', 22, b'\x06'),
        ('pixel-index', 34, b'\x14'),
    ]:
        data = bytearray(mixed)
        data[pos:pos + len(value)] = value
        bad[name] = _seal(data)
    return bad


class ShowVectorTests(unittest.TestCase):
    def test_reference_bytes(self):
        vectors = valid_vectors()
        self.assertEqual(vectors.keys(), REFERENCE.keys())
        for name, data in vectors.items():
            with self.subTest(name=name):
                used, crc, digest = REFERENCE[name]
                self.assertEqual(len(data), 4096)
                self.assertEqual(struct.unpack_from('<H', data, 8)[0], used)
                self.assertEqual(struct.unpack_from('<I', data, 12)[0], crc)
                self.assertEqual(hashlib.sha256(data).hexdigest(), digest)
                self.assertEqual(data[used:], b'\xff' * (4096 - used))

    def test_resealed_negative_fixtures(self):
        bad = invalid_vectors()
        self.assertEqual(len(set(bad.values())), len(bad))
        self.assertTrue(set(bad.values()).isdisjoint(valid_vectors().values()))
        for name, data in bad.items():
            if name in ('short-file', 'long-file', 'oversized-length'):
                continue
            with self.subTest(name=name):
                used = int.from_bytes(data[8:10], 'little')
                actual = zlib.crc32(data[:12] + data[16:used])
                self.assertEqual(actual != int.from_bytes(data[12:16], 'little'), name == 'bad-crc')

    def test_packed_length_4097_never_truncated(self):
        with self.assertRaisesRegex(ValueError, 'oversized'):
            _fixture(b'\x01' * 4076 + b'\x00')


if __name__ == '__main__':
    unittest.main()
