"""Exercise the C library and XMUP parser over a deterministic virtual UART."""

import struct
import subprocess
import sys
import unittest
from unittest.mock import patch
import zlib

from check_show_bank import ROOT, bank, compiler, vectors
import scenario_uploader as client

SIM = sys.argv.pop(1) if len(sys.argv) > 1 else 'build/Tests/test_show_library'
FILE = vectors.valid_vectors()['minimum']
NONCE = bytes(range(1, 9))
KEY = bytes.fromhex('010000000200000008')
FRAMES = [bytes.fromhex(line) for line in (ROOT / 'docs/show-transfer.md').read_text()
          .splitlines() if line.startswith('584d')]


def manifest(image=FILE):
    return struct.pack('<HI', len(image), zlib.crc32(image))


class Device:
    """One connection. Each envelope advances simulated time, not wall time."""

    def __init__(self):
        self.process = subprocess.Popen([SIM, 'transfer'], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE)
        loop = vectors._fixture(bytes.fromhex('07 00 02 01 00 00 04 08 00'))
        boot, _ = compiler.compile_files([ROOT / 'scenarios/mist.asm'], 20, storage_version=1)
        self.process.stdin.write(bank(loop, 1, 0, 42).ljust(18 * 8192, b'\xff') + boot)
        self.requests = []
        self.response = b''

    def drive(self, data=b'', ticks=0, action=0):
        self.process.stdin.write(struct.pack('<HHB', ticks, len(data), action) + data)
        self.process.stdin.flush()
        size, = struct.unpack('<H', self.process.stdout.read(2))
        return self.process.stdout.read(size)

    def write(self, data):
        assert not self.response
        self.requests.append(data)
        self.response = self.drive(data)
        if data[5] == 0x22 and not self.response:
            self.response = self.drive(ticks=3500)

    def read(self, timeout):
        assert self.response and timeout > 0
        chunk, self.response = self.response[:7], self.response[7:]
        return chunk

    def close(self):
        self.process.stdin.close()
        self.process.stdout.close()
        assert self.process.wait(timeout=5) == 0


class Transfer(unittest.TestCase):
    def setUp(self):
        self.device = Device()
        self.addCleanup(self.device.close)
        self.drive = self.device.drive

    def request(self, command, payload, expected=0, *, delay=0):
        wire = self.drive(client.encode_frame(command, 73, payload), ticks=delay)
        if not wire and command == 0x22:
            wire = self.drive(ticks=3500)
        frame, = client.FrameParser().feed(wire)
        self.assertEqual(frame.sequence, 73)
        if expected:
            self.assertEqual((frame.type, frame.payload), (255, bytes([expected, command])))
        else:
            self.assertEqual(frame.type, command | 128)
        return frame.payload

    def begin(self, image=FILE):
        return self.request(32, NONCE + b'\x08' + manifest(image))[8:]

    def send(self, key, image=FILE, start=0, step=256):
        for offset in range(start, len(image), step):
            chunk = image[offset:offset + step]
            result = self.request(33, key + struct.pack('<H', offset) + chunk)
            self.assertEqual(result, key + struct.pack('<H', offset + len(chunk)))

    def test_wire_vectors(self):
        self.assertEqual(len(FRAMES), 8)
        for i in (0, 2):
            self.assertEqual(self.drive(FRAMES[i][:10]), b'')
            self.assertEqual(self.drive(FRAMES[i][10:]), FRAMES[i+1])
        self.drive(action=3)
        self.send(KEY, start=4, step=173)
        self.assertFalse(self.drive(FRAMES[4]))
        self.assertFalse(self.drive(ticks=128, action=3))
        self.assertEqual(self.drive(ticks=3000), FRAMES[5])
        self.drive(action=3)
        self.assertEqual(self.drive(FRAMES[6]), FRAMES[7])
        self.drive(action=4)
        self.request(32, NONCE + b'\x08' + manifest(), 3)

    def test_client(self):
        uploader = client.UploadClient(self.device)
        uploader.sequence = 249
        for name in ('minimum', '4096', 'sixteen'):
            image = vectors.valid_vectors()[name]
            key = uploader.stage_show(8, image)
            sent = self.device.requests[-19:]
            self.assertEqual([x[5] for x in sent], [1, 32] + [33]*16 + [34])
            self.assertTrue(all(len(x) == 280 for x in sent[2:-1]))
            self.assertEqual(b''.join(x[20:-4] for x in sent[2:-1]), image)
            self.request(34, key + manifest(image), 3)
            self.request(35, key)

    def test_coverage_and_identity(self):
        self.request(32, bytes(8) + b'\x01' + manifest(), 5)
        for show in (0, 9):
            self.request(32, NONCE + bytes([show]) + manifest(), 3)
        self.request(32, NONCE + b'\x08' + bytes(6), 2)
        key = self.begin()
        self.request(32, NONCE + b'\x08' + manifest(), 3)
        self.request(6, b'', 1)
        for size in (0, 257):
            self.request(33, key + bytes(2 + size), 2)
        for offset in (1, 65535):
            self.request(33, key + struct.pack('<H', offset) + b'x', 11)
        self.request(33, key[:8] + b'\x07\0\0x', 6)
        self.send(key, FILE[:-1])
        self.request(33, key + b'\0\0X', 11)
        self.request(33, key + b'\xff\x0fxx', 11)
        self.request(34, key + manifest(), 11)
        self.send(key, start=4095)
        self.request(34, key + bytes(6), 2)
        self.request(34, key + b'\0\x10' + bytes(4), 12)
        self.request(35, key)
        new = self.begin()
        self.assertNotEqual(new, key)
        self.request(33, key + bytes(3), 6)
        self.request(34, key + manifest(), 6)
        self.request(35, key, 6)
        self.request(34, new + manifest(), 11)

    def test_integrity(self):
        for data, error in [(FILE[:-1] + b'x', 12),
                            (vectors.invalid_vectors()['bad-crc'], 4),
                            (vectors._fixture(b'\xff'), 4)]:
            declared = FILE if error == 12 else data
            key = self.begin(declared)
            self.send(key, data)
            self.request(34, key + manifest(declared), error)
            self.request(35, key, 6)

    def test_interruption(self):
        key = self.begin()
        self.assertFalse(self.drive(FRAMES[2][:-1]))
        self.assertFalse(self.drive(FRAMES[2][-1:], ticks=20))
        self.assertFalse(self.drive(FRAMES[2][:-1] + b'!'))
        self.assertEqual(self.drive(FRAMES[2]), FRAMES[3])
        self.drive(action=1)
        new = self.begin()
        self.assertNotEqual(key, new)
        self.request(35, key, 6)
        self.send(new)
        self.assertFalse(self.drive(client.encode_frame(34, 1, new + manifest())))
        self.drive(ticks=140)
        self.drive(action=1)
        self.request(35, new, 6)
        self.begin()
        self.drive(ticks=1, action=2)
        self.begin()

    def test_deadlines(self):
        key = self.begin()
        self.request(33, key + bytes(3), 6, delay=1000)
        key = self.begin()
        for i in range(11):
            self.request(33, key + struct.pack('<HB', i, 0), delay=900)
        self.request(35, key, 6, delay=100)
        key = self.begin()
        self.send(key)
        self.request(34, key + manifest())
        self.drive(ticks=10000)
        self.request(35, key, 6)

    def test_expiry_during_validation(self):
        key = self.begin()
        for i in range(16):
            self.request(33, key + struct.pack('<H', 256*i) + FILE[256*i:256*i+256], delay=595)
        self.request(34, key + manifest(), 13)
        self.begin()

    def test_client_gates(self):
        uploader = client.UploadClient(self.device)
        for image in (FILE[:512], FILE[:-1], vectors._fixture(b'\xff')):
            with self.assertRaises(client.UploadError):
                uploader.stage_show(1, image)
        self.assertFalse(self.device.requests)
        for info in ((1, 7, 520, 512, 0), (2, 8, 520, 512, 0), (1, 8, 519, 512, 0),
                     (1, 8, 520, 4096, 0), (1, 8, 520, 512, 1)):
            def legacy(data):
                self.assertEqual(data[5], 1)
                self.device.response = client.encode_frame(129, data[6], struct.pack('<BBHHH', *info))
            self.device.write = legacy
            with self.assertRaises(client.UploadError):
                uploader.stage_show(1, FILE)

    def test_client_stale_or_late(self):
        original = self.device.write
        for command in (32, 33, 34):
            def corrupt(data):
                original(data)
                if data[5] == command:
                    frame, = client.FrameParser().feed(self.device.response)
                    wrong = frame.payload[:-1] + bytes([frame.payload[-1] ^ 1])
                    self.device.response = client.encode_frame(frame.type, frame.sequence, wrong)
            self.device.write = corrupt
            with self.assertRaises(client.UploadError):
                client.UploadClient(self.device).stage_show(8, FILE)
            self.assertEqual(self.device.requests[-1][5], command)
            self.drive(action=1)
        for delay in (1.1, 0.7):
            clock = [0.0]
            def slow(data):
                original(data)
                if data[5] == 33:
                    clock[0] += delay
            self.device.write = slow
            with patch.object(client.time, 'monotonic', lambda: clock[0]), self.assertRaises(TimeoutError):
                client.UploadClient(self.device).stage_show(8, FILE)
            self.assertEqual(self.device.requests[-1][5], 33)
            self.device.response = b''
            self.drive(action=1)


if __name__ == '__main__':
    unittest.main()
