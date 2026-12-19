"""Exercise the controlled client against RET6 code and fake SPI/USART."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from check_show_bank import bank, compiler, ROOT
import scenario_uploader as xmup
import show_plan

BINARY = sys.argv.pop(1) if __name__ == '__main__' else 'build/Tests/test_ret6_provision'


class Board:
    """One reset; carry complete frames without translating XMUP."""

    def __init__(self, mode, initial):
        self.mode = mode
        self.proc = subprocess.Popen([BINARY, mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        boot, _ = compiler.compile_files([ROOT / 'scenarios/christmas-lights.asm'], 20)
        self.proc.stdin.write(initial + bytes(16384) + boot)

    def write(self, data):
        if data[5] == xmup.SHOW_CONFIRM and self.mode == 'stale':
            data = xmup.encode_frame(data[5], data[6], data[9:-5] + bytes([data[-5] ^ 1]))
        self.proc.stdin.write(struct.pack('<H', len(data)) + data)
        self.proc.stdin.flush()

    def read(self, timeout):
        return self.proc.stdout.read(self.proc.stdout.read(1)[0])

    def finish(self):
        self.proc.stdin.close()
        result = self.proc.stdout.read()
        self.proc.stdout.close()
        assert self.proc.wait() == 0
        return result


class Provision(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.a, cls.b = (Path(cls.directory.name) / n for n in ('a', 'b'))
        media = b'\xff' * 0x800000
        cls.digest = hashlib.sha256(media).hexdigest()
        legacy = patch.object(show_plan, 'LEGACY_SHA256', hashlib.sha256(media[-12288:]).hexdigest())
        legacy.start()
        cls.addClassCleanup(legacy.stop)
        cls.a.write_bytes(media)
        cls.b.write_bytes(media)
        cls.initial = bytes([0x55]) * 0x1c000 + media[:16384]
        cls.record = bank(show_plan.bank()[:4096], 8, 0, 1)

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def test_backup_gate(self):
        with patch.object(show_plan, 'LEGACY_SHA256', '0' * 64), self.assertRaises(ValueError):
            show_plan.expected_media(self.a, self.b, self.digest)
        for path, digest in ((self.a, self.digest), (self.b, '0' * 64)):
            with self.assertRaises(ValueError):
                xmup.UploadClient(None).provision_show8(self.a, path, digest)

    @patch('time.sleep', lambda _: None)
    def test_playback(self):
        board = Board('ok', self.initial)
        client = xmup.UploadClient(board, timeout=16)
        self.assertEqual(client.get_info()['flags'], 0x62)
        with self.assertRaises(xmup.UploadError):
            client.install_show(8, self.record[:4096], provision=True)
        nonce = bytes(range(1, 9))
        manifest = bytes.fromhex('0010731fc856')
        for command, payload in ((0x20, b''), (0x25, b''), (0x26, bytes(25)),
                                 (0x24, nonce + b'\x07' + manifest + b'\x01'),
                                 (0x24, nonce + b'\x08' + manifest + b'\x00'),
                                 (0x24, nonce + b'\x08' + bytes(6) + b'\x01')):
            with self.assertRaises(xmup.UploadError):
                client.request(command, {command | 128}, payload)
        client.provision_show8(self.a, self.b, self.digest)
        self.assertEqual(client.get_info()['flags'], 0x22)
        status = client.request(0x32, {0xb2}).payload
        self.assertEqual(status[:4], bytes([4, 8, 3, 0]))
        self.assertEqual(status[30], 0)
        self.assertEqual(client.control_show8('list'), status)
        with self.assertRaises(xmup.UploadError):
            client.control_show8('next')
        for action, show, entry in [('select', 8, 0)] + [
                ('next', 8, i % 6) for i in range(1, 7)] + [('boot', 0, 0)]:
            status = client.control_show8(action)
            self.assertEqual((status[0], status[30], status[3]), (6, show, entry))
            if show:
                self.assertEqual(status[31:43], bytes.fromhex('0006100401000000731fc856'))
        self.assertEqual(board.finish(), self.initial[:-16384] + self.record + self.initial[-8192:])

    def test_lost_receipt(self):
        board = Board('ok', self.initial)
        client = xmup.UploadClient(board, timeout=16)
        read = board.read

        def drop_confirmation(timeout):
            frame = read(timeout)
            if frame[5] == 0xa6:
                raise TimeoutError('simulated lost confirmation')
            return frame

        board.read = drop_confirmation
        with self.assertRaises(TimeoutError):
            client.provision_show8(self.a, self.b, self.digest)
        self.assertEqual(client.get_info()['flags'], 0x22)
        self.assertEqual(board.finish(), self.initial[:-16384] + self.record + self.initial[-8192:])

    def test_rejection(self):
        for mode in ('dirty', 'changed', 'protected', 'no-wel', 'expired', 'stale',
                     'busy', 'corrupt', 'torn', 'dma', 'ignored', 'peer'):
            with self.subTest(mode=mode):
                before = self.initial if mode != 'dirty' else self.initial[:-1] + b'\0'
                board = Board(mode, before)
                client = xmup.UploadClient(board, timeout=16)
                with self.assertRaises(xmup.UploadError):
                    client.provision_show8(self.a, self.b, self.digest)
                self.assertEqual(client.get_info()['flags'], 0x22)
                expected = bytearray(before)
                if mode in ('changed', 'peer'):
                    expected[-1] = 0
                if mode in ('busy', 'dma'):
                    expected[0x1c000:0x1c020] = self.record[:32]
                if mode in ('corrupt', 'torn', 'peer'):
                    expected[0x1c000:0x1d020] = self.record[:4128]
                    if mode == 'corrupt':
                        expected[0x1c000] ^= 1
                    elif mode == 'torn':
                        expected[0x1d100:0x1d103] = b'DON'
                self.assertEqual(board.finish(), expected)


if __name__ == '__main__':
    unittest.main()
