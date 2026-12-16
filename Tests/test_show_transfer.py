"""Exercise the C library and XMUP parser over a deterministic virtual UART."""

from pathlib import Path
import tempfile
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

    def __init__(self, pair=None, from_boot=False):
        mode = 'transfer-boot' if from_boot else 'transfer'
        self.process = subprocess.Popen([SIM, mode], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE)
        loop = vectors._fixture(bytes.fromhex('07 00 02 01 00 00 04 08 00'))
        boot, _ = compiler.compile_files([ROOT / 'scenarios/mist.asm'], 20, storage_version=1)
        self.media = bank(loop, 1, 0, 42).ljust(14 * 8192, b'\xff')
        self.media += (pair or b'\xff' * 16384) + bytes(16384)
        self.process.stdin.write(self.media + boot)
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
        if data[5] in (0x22, 0x24, 0x26) and not self.response:
            self.response = self.drive(ticks=15000, action=9)

    def snapshot(self):
        self.drive(action=5)
        return self.process.stdout.read(len(self.media))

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


class Installation(unittest.TestCase):
    mixed = vectors.valid_vectors()['mixed']
    blank = b'\xff' * 8192
    old = bank(mixed, 8, 0, 42)
    peer = bank(FILE, 8, 1, 41)

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / 'old.bank'

    def connect(self, pair=None):
        device = Device(pair)
        self.addCleanup(device.close)
        return device, client.UploadClient(device)

    def test_independent_provision_frames(self):
        frames = [bytes.fromhex(line) for line in (ROOT / 'docs/show-install.md')
                  .read_text().splitlines() if line.startswith('584d')]
        device, uploader = self.connect()
        device.write(frames[0])
        self.assertEqual(device.response, frames[1])
        device.response = b''
        for start in range(0, 4096, 256):
            uploader.request(33, {161}, KEY + struct.pack('<H', start) + FILE[start:start+256])
        uploader.request(34, {162}, KEY + manifest())
        with self.assertRaises(client.UploadError):
            uploader.request(37, {165}, KEY + bytes(2))
        device.write(frames[2])
        self.assertEqual(device.response, frames[3])
        self.assertEqual(device.snapshot(), device.media[:14*8192] + bank(FILE, 8, 0, 1)
                         + device.media[15*8192:])

    def test_backup_vector_and_precommit_failure(self):
        frames = [bytes.fromhex(line) for line in (ROOT / 'docs/show-install.md')
                  .read_text().splitlines() if line.startswith('584d')]
        device, uploader = self.connect(self.old + self.peer)
        original = device.write

        def inject(data):
            if data[5] == 38:
                self.assertFalse(device.drive(data))
                # After the image and header, dirty the last reserved byte
                # before its uncommitted verification pass reaches it.
                self.assertFalse(device.drive(ticks=1050))
                device.response = device.drive(ticks=1000, action=6)
            elif data[5] == 37 and data[18:20] == bytes(2):
                response = device.drive(frames[4])
                self.assertEqual(response, frames[5])
                device.response = client.encode_frame(165, data[6], response[9:-4])
            else:
                original(data)
        device.write = inject
        with self.assertRaises(client.UploadError):
            uploader.install_show(8, FILE, self.path)
        result = device.snapshot()
        self.assertEqual(result[:15*8192], device.media[:15*8192])
        target = result[15*8192:16*8192]
        self.assertEqual(target[:4128], bank(FILE, 8, 1, 43)[:4128])
        self.assertEqual(target[4352:4356], bytes([255]) * 4)

    def test_replace_both_directions_rollover_and_blank_peer(self):
        for winner in (0, 1):
            for erase in (False, True):
                pair = [self.blank, self.blank]
                pair[winner] = bank(self.mixed, 8, winner, 0xffffffff)
                if erase:
                    pair[1-winner] = bank(FILE, 8, 1-winner, 0xfffffffe)
                device, uploader = self.connect(b''.join(pair))
                uploader.install_show(8, FILE, self.path)
                self.assertEqual(self.path.read_bytes(), pair[winner])
                self.path.unlink()
                pair[1-winner] = bank(FILE, 8, 1-winner, 0)
                self.assertEqual(device.snapshot(), device.media[:14*8192] + b''.join(pair)
                                 + device.media[16*8192:])
                self.assertEqual(sum(f[5] == 37 for f in device.requests), 256)
                self.assertEqual(sum(f[5] == 38 for f in device.requests), 1)

    def test_install_while_boot_plays(self):
        device = Device(from_boot=True)
        self.addCleanup(device.close)
        backup = device.media[:8192]
        client.UploadClient(device).install_show(1, FILE, self.path)
        self.assertEqual(self.path.read_bytes(), backup)
        self.assertEqual(device.snapshot(), backup + bank(FILE, 1, 1, 43) + device.media[16384:])

    def test_refuse_unsafe_pairs(self):
        for pair in (self.blank * 2, self.old + bank(FILE, 8, 1, 42),
                     self.old + bank(FILE, 8, 1, 42 + 2**31),
                     self.old + self.peer[:4352] + self.blank[4352:],
                     self.blank + self.blank[:-1] + b'\x00',
                     self.old + bank(FILE, 7, 1, 41)):
            device, uploader = self.connect(pair)
            with self.assertRaises(client.UploadError):
                uploader.install_show(8, FILE, self.path)
            if pair != self.blank * 2:
                with self.assertRaises(client.UploadError):
                    uploader.install_show(8, FILE, provision=True)
            self.assertEqual(device.snapshot(), device.media)
            self.assertFalse(self.path.exists())

    def test_permission_and_capabilities(self):
        device, uploader = self.connect()
        for kwargs in ({}, dict(provision=1), dict(provision=True, backup_path=self.path)):
            with self.assertRaises(client.UploadError):
                uploader.install_show(8, FILE, **kwargs)
        self.assertFalse(device.requests)
        with self.assertRaises(client.UploadError):
            uploader.install_show(1, FILE, self.path)
        for flags in (0, 8, 16):
            def limited(data):
                self.assertEqual(data[5], 1)
                info = struct.pack('<BBHHH', 1, flags, 520, 512, 0)
                device.response = client.encode_frame(129, data[6], info)
            device.write = limited
            with self.assertRaises(client.UploadError):
                uploader.install_show(8, FILE, provision=True)

    def test_backup_barrier(self):
        for fault in ('existing', 'sync', 'readback', 'wire'):
            device, uploader = self.connect(self.old + self.peer)
            original = device.write

            def intercept(data):
                original(data)
                if fault == 'wire' and data[5] == 37:
                    frame, = client.FrameParser().feed(device.response)
                    corrupt = frame.payload[:-1] + bytes([frame.payload[-1] ^ 1])
                    device.response = client.encode_frame(frame.type, frame.sequence, corrupt)
            device.write = intercept
            if fault == 'existing':
                self.path.write_bytes(b'preserve')
            with self.assertRaises((client.UploadError, OSError)):
                if fault == 'sync':
                    with patch.object(client.os, 'fsync', side_effect=OSError):
                        uploader.install_show(8, FILE, self.path)
                elif fault == 'readback':
                    with patch.object(Path, 'read_bytes', return_value=b'wrong'):
                        uploader.install_show(8, FILE, self.path)
                else:
                    uploader.install_show(8, FILE, self.path)
            self.assertNotIn(38, [f[5] for f in device.requests])
            self.assertEqual(device.snapshot(), device.media)
            if fault == 'existing':
                self.assertEqual(self.path.read_bytes(), b'preserve')
            self.path.unlink(missing_ok=True)

    def test_coverage_session_and_confirmation(self):
        device, uploader = self.connect(self.old + self.peer)
        original = device.write

        def intercept(data):
            if data[5] == 37 and data[18:20] == bytes(2):
                offer = KEY + b'\0\0' + struct.pack('<II', 42, zlib.crc32(self.old)) + manifest()
                for command, payload, error in ((38, offer, 11), (37, KEY + b'\x20\0', 11),
                                                (38, bytes(25), 6)):
                    wire = device.drive(client.encode_frame(command, 7, payload))
                    frame, = client.FrameParser().feed(wire)
                    self.assertEqual(frame.payload, bytes([error, command]))
            if data[5] == 38:
                token = data[9:-4]
                for index in (0, 4, 8, 9, 10, 11, 15, 21):
                    stale = bytearray(token)
                    stale[index] ^= 1
                    wire = device.drive(client.encode_frame(38, 7, bytes(stale)))
                    frame, = client.FrameParser().feed(wire)
                    self.assertEqual(frame.payload, bytes([6 if index < 9 else 15, 38]))
                device.drive(ticks=10000)
            original(data)
        device.write = intercept
        with self.assertRaises(client.UploadError):
            uploader.install_show(8, FILE, self.path)
        self.assertEqual(device.snapshot(), device.media)

    def test_reaudit_and_black_failure(self):
        for action in (2, 6, 7, 10):
            device, uploader = self.connect(self.old + self.peer)
            original = device.write
            observed = []

            def intercept(data):
                if data[5] == 38:
                    device.drive(action=action)
                    observed.append(device.snapshot())
                original(data)
            device.write = intercept
            with self.assertRaises(client.UploadError):
                uploader.install_show(8, FILE, self.path)
            device.drive(ticks=200, action=8)
            self.assertEqual(device.snapshot(), observed[0])
            self.path.unlink()

    def test_disconnect_and_lost_final_response(self):
        for ticks in (10, 700, 1000, 1400, 15000):
            device, uploader = self.connect(self.old + self.peer)
            original = device.write

            def interrupt(data):
                if data[5] != 38:
                    return original(data)
                self.assertFalse(device.drive(data))
                reply = device.drive(ticks=ticks, action=9)
                self.assertEqual(bool(reply), ticks == 15000)
                device.drive(action=1)
                raise TimeoutError('connection lost')
            device.write = interrupt
            with self.assertRaises(TimeoutError):
                uploader.install_show(8, FILE, self.path)
            self.path.unlink()
            result = device.snapshot()
            self.assertEqual(result[:15*8192], device.media[:15*8192])
            self.assertEqual(result[16*8192:], device.media[16*8192:])
            device.drive(ticks=3000)
            self.assertEqual(device.snapshot(), result)
            if ticks == 15000:
                self.assertEqual(result[15*8192:16*8192], bank(FILE, 8, 1, 43))
            elif ticks == 10:
                self.assertEqual(result, device.media)
            else:
                self.assertNotEqual(result, device.media)
                device.write = original
                with self.assertRaises(client.UploadError):
                    uploader.install_show(8, FILE, self.path)


if __name__ == '__main__':
    unittest.main()
