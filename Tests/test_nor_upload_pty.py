#!/usr/bin/env python3
"""Exercise the real XMUP client against a file-backed two-sector C simulator."""

from contextlib import contextmanager
import os
from pathlib import Path
import pty
import secrets
import select
import signal
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import scenario_compiler as compiler  # noqa: E402
import scenario_uploader as u  # noqa: E402

SIM = Path(os.environ.get('NOR_SIMULATOR', ROOT / 'build/Tests/nor_upload_sim')).resolve()
EMPTY = b'\xff' * 4096


def image(red, pixels=20):
    return compiler.build_image([compiler.compile_scenario(f'FILL {red} 0 0\nSHOW\nEND\n', pixels)], pixels)


def slot(data, generation):
    header = struct.pack('<4sBBHIII', b'XNOR', 1, 0, 512, generation,
                         generation ^ 0xffffffff, zlib.crc32(data))
    header += struct.pack('<I', zlib.crc32(header))
    return (header.ljust(256, b'\xff') + data + b'DONE').ljust(4096, b'\xff')


class NorUploadTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.media = self.root / 'sectors.bin'
        self.old = image(5)
        self.new = image(19)
        self.original = slot(self.old, 7) + EMPTY
        self.media.write_bytes(self.original)

    @contextmanager
    def device(self, fault='none', first=False, cut=None, seed=None):
        if seed is None:
            seed = (secrets.randbits(32) or 1) << 32
        master, slave = pty.openpty()
        port = os.ttyname(slave)
        serial = u.PosixSerialTransport(port, 115200)
        os.close(slave)
        process = subprocess.Popen([str(SIM), str(master), str(self.media), fault,
                                    str(seed), str(int(first))],
                                   pass_fds=(master,), stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, bufsize=0)
        os.close(master)
        try:
            self.assertTrue(select.select([process.stdout], [], [], 3)[0])
            self.assertEqual(process.stdout.readline(), b'ready\n')
            self.events = process.stdout
            yield u.UploadClient(serial, timeout=1.5)
        finally:
            serial.close()
            if cut is None and process.poll() is None:
                process.terminate()
            try:
                _, errors = process.communicate(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.communicate()
                raise
            self.assertEqual(process.returncode, cut or -signal.SIGTERM, errors.decode())

    def event(self):
        self.assertTrue(select.select([self.events], [], [], 2)[0], 'missing simulator event')
        return self.events.readline().strip()

    def stage(self, client):
        frame = client.request(u.STAGE_IMAGE, {u.BACKUP_READY}, b'nonce123' + self.new)
        self.assertEqual(frame.payload[8:], self.old)
        self.assertNotEqual(frame.payload[:8], bytes(8))
        return frame.payload

    def confirmation(self, backup):
        u._atomic_create(self.root / backup[:8].hex(), backup[8:])
        return backup[:8] + struct.pack('<I', zlib.crc32(backup[8:]))

    def test_provision_replace_both_directions_and_reboot(self):
        self.media.write_bytes(EMPTY * 2)
        with self.device() as client:
            with self.assertRaises(u.UploadError):
                client.upload(self.old, self.root / 'denied')
        with self.device(first=True) as client:
            client.upload(self.old, self.root / 'first')
            self.assertEqual((self.root / 'first').read_bytes(), EMPTY[:512])
            self.assertEqual(self.media.read_bytes(), slot(self.old, 0) + EMPTY)
            client.upload(self.new, self.root / 'previous')
            self.assertEqual((self.root / 'previous').read_bytes(), self.old)
            self.assertEqual(self.media.read_bytes(), slot(self.old, 0) + slot(self.new, 1))
            client.upload(self.old, self.root / 'last')
            self.assertEqual((self.root / 'last').read_bytes(), self.new)
            self.assertEqual(self.media.read_bytes(), slot(self.old, 2) + slot(self.new, 1))
        with self.device() as client:
            self.assertEqual(client.read_image(), self.old)

    def test_session_binding_and_maintenance_exclusion(self):
        with self.device() as client:
            first = self.confirmation(self.stage(client))
            client.abort()
            backup = self.stage(client)
            current = self.confirmation(backup)
            self.assertNotEqual(first[:8], current[:8])
            for invalid in [first, current[:8] + bytes(4)]:
                with self.assertRaises(u.UploadError):
                    client.request(u.CONFIRM_BACKUP, {u.ACK}, invalid)
            self.assertEqual(self.media.read_bytes(), self.original)
            client.request(u.CONFIRM_BACKUP, {u.ACK}, current)
            for op, data in [(u.CONFIRM_BACKUP, current), (u.NEXT_SCENARIO, b''),
                             (u.ABORT, b''), (u.READ_IMAGE, b''),
                             (u.STAGE_IMAGE, b'nonce456' + self.new)]:
                with self.assertRaises(u.UploadError):
                    client.request(op, {u.ACK, u.IMAGE, u.BACKUP_READY}, data)
            self.assertEqual(client.get_status()['state'], u.STATE_UPDATING)

    def test_audit_rechecks_media_after_boot(self):
        active = slot(self.old, 7)
        cases = {
            'resealed active payload': slot(self.new, 7) + EMPTY,
            'newer peer': active + slot(self.new, 8),
            'equal generation': active + slot(self.new, 7),
            'half-range generation': active + slot(self.new, 0x80000007),
        }
        for offset in (24, 255, 772, 4095):
            peer = bytearray(slot(self.new, 6))
            peer[offset] = 0
            cases[f'nonblank peer padding {offset}'] = active + peer
        for label, changed in cases.items():
            self.media.write_bytes(self.original)
            with self.subTest(case=label), self.device('reload-media') as client:
                self.assertEqual(client.read_image(), self.old)
                self.media.write_bytes(changed)
                with self.assertRaisesRegex(u.UploadError, 'storage failure'):
                    self.stage(client)
                self.assertEqual(client.get_status()['state'], u.STATE_ERROR)
                client.abort()
                self.assertEqual(client.get_status()['state'], u.STATE_IDLE)
                self.assertEqual(self.media.read_bytes(), changed)

    def test_next_rejected_during_backup_and_before_confirmation(self):
        with self.device('trace-start') as client:
            # Exclude startup black as an independent reason for rejecting NEXT.
            self.assertEqual(self.event(), b'playback 5')
            # Leave STAGE outstanding while checking the pre-confirmation gate.
            client.transport.write(u.encode_frame(u.STAGE_IMAGE, 200, b'nonce123' + self.new))
            self.assertEqual(client.get_status()['state'], u.STATE_BACKING_UP)
            with self.assertRaisesRegex(u.UploadError, 'invalid in current state'):
                client.request(u.NEXT_SCENARIO, {u.ACK})
            self.assertEqual(client.get_status()['state'], u.STATE_BACKING_UP)
            deadline = time.monotonic() + 2
            while client.get_status()['state'] == u.STATE_BACKING_UP:
                self.assertLess(time.monotonic(), deadline)
                time.sleep(0.01)
            self.assertEqual(client.get_status()['state'], u.STATE_BACKUP_READY)
            with self.assertRaisesRegex(u.UploadError, 'invalid in current state'):
                client.request(u.NEXT_SCENARIO, {u.ACK})
            self.assertEqual(client.request(u.GET_BACKUP, {u.BACKUP_READY}).payload[8:], self.old)
            client.abort()
            client.next_scenario()
            self.assertEqual(self.media.read_bytes(), self.original)

    def test_refuse_unsafe_media(self):
        for pair in [slot(self.old, 3) * 2, slot(self.old, 3) + slot(self.new, 0x80000003),
                     self.original[:-1] + b'\x00', EMPTY[:-1] + b'\x00' + EMPTY,
                     slot(image(5, 16), 0) + EMPTY, slot(self.old, 3) + slot(self.new, 4)[:769] + EMPTY[769:]]:
            self.media.write_bytes(pair)
            with self.device(first=True) as client:
                with self.assertRaises(u.UploadError):
                    client.upload(self.new, self.root / 'unsafe')
            self.assertFalse((self.root / 'unsafe').exists())
            self.assertEqual(self.media.read_bytes(), pair)

    def test_invalid_stage_and_disconnect_before_confirmation(self):
        with self.device() as client:
            for data in [bytes(8) + self.new, b'nonce123' + image(5, 16),
                         b'nonce123' + bytes(512), self.new]:
                with self.assertRaises(u.UploadError):
                    client.request(u.STAGE_IMAGE, {u.BACKUP_READY}, data)
            self.stage(client)
            client.transport.close()
            time.sleep(0.1)
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_failed_backup_publication_never_authorizes_a_write(self):
        blocked = self.root / 'not-a-directory'
        blocked.write_bytes(b'preserve')
        with self.device() as client:
            with self.assertRaises((OSError, u.UploadError)):
                client.upload(self.new, blocked / 'backup')
            self.assertEqual(client.get_status()['state'], u.STATE_BACKUP_READY)
            client.abort()
            self.assertEqual(client.get_status()['state'], u.STATE_IDLE)
        self.assertEqual(blocked.read_bytes(), b'preserve')
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_epoch_exhaustion_cannot_reseed_or_wrap(self):
        with self.device(seed=0x12345678FFFFFFFE) as client:
            backup = self.stage(client)
            self.assertEqual(backup[:8], struct.pack('<Q', 0x12345678FFFFFFFF))
            client.abort()
            self.assertEqual(client.get_info()['flags'], 2)
            with self.assertRaises(u.UploadError):
                self.stage(client)
            self.assertEqual(client.get_status()['state'], u.STATE_IDLE)
            self.assertEqual(self.media.read_bytes(), self.original)

    def test_expired_confirmation_and_previous_boot_token(self):
        with self.device('expire') as client:
            expired = self.confirmation(self.stage(client))
            with self.assertRaises(u.UploadError):
                client.request(u.CONFIRM_BACKUP, {u.ACK}, expired)
            self.assertEqual(client.get_status()['state'], u.STATE_IDLE)
        with self.device() as client:
            self.stage(client)
            with self.assertRaises(u.UploadError):
                client.request(u.CONFIRM_BACKUP, {u.ACK}, expired)
            client.abort()
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_uncertain_commit_rescans_without_replaying(self):
        with self.device('lost-commit') as client:
            with self.assertRaises(u.UploadError):
                client.upload(self.new, self.root / 'uncertain')
            self.assertEqual(client.get_info()['flags'] & 1, 0)
            self.assertEqual(client.read_image(), self.new)
        self.assertEqual(self.media.read_bytes(), slot(self.old, 7) + slot(self.new, 8))

    def test_disconnect_after_confirmation(self):
        with self.device() as client:
            client.request(u.CONFIRM_BACKUP, {u.ACK}, self.confirmation(self.stage(client)))
            client.transport.close()
            deadline = time.monotonic() + 4
            while self.media.read_bytes() != slot(self.old, 7) + slot(self.new, 8):
                self.assertLess(time.monotonic(), deadline)
                time.sleep(0.02)
        with self.device() as client:
            self.assertEqual(client.read_image(), self.new)

    def test_maintenance_entry_cancels_and_resumes_playback(self):
        for fault in ['black-timeout', 'black-error', 'black-unavailable']:
            with self.subTest(fault=fault), self.device(fault) as client:
                backup = self.stage(client)
                client.request(u.CONFIRM_BACKUP, {u.ACK}, self.confirmation(backup))
                event, elapsed = self.event().split()
                self.assertEqual(event, b'cancel')
                if fault == 'black-timeout':
                    self.assertEqual(int(elapsed), 5000)
                else:
                    self.assertLessEqual(int(elapsed), 5)
                deadline = time.monotonic() + 2
                while client.get_status()['state'] == u.STATE_UPDATING:
                    self.assertLess(time.monotonic(), deadline)
                    time.sleep(0.01)
                status = client.get_status()
                self.assertEqual(status['state'], u.STATE_ERROR)
                self.assertEqual(status['session_token'], backup[:8].hex())
                client.abort()
                self.assertEqual(client.get_status()['state'], u.STATE_IDLE)
                self.assertEqual(self.event(), b'playback 5')
                self.assertEqual(client.read_image(), self.old)
                self.assertEqual(self.media.read_bytes(), self.original)

    def test_changed_header_after_confirmation(self):
        with self.device('changed') as client:
            with self.assertRaises(u.UploadError):
                client.upload(self.new, self.root / 'changed')
            self.assertEqual(self.media.read_bytes(), self.original)

    def test_faults_never_commit(self):
        for fault in ['bad-stage', 'lost-write', 'busy']:
            self.media.write_bytes(self.original)
            with self.subTest(fault=fault), self.device(fault) as client:
                with self.assertRaises(u.UploadError):
                    client.upload(self.new, self.root / fault)
                self.assertEqual(client.get_info()['flags'] & 1, 0)
                if fault == 'busy':
                    with self.assertRaises(u.UploadError):
                        client.abort()
            sectors = self.media.read_bytes()
            self.assertEqual(sectors[:4096], self.original[:4096])
            self.assertEqual(sectors[4864:4868], b'\xff' * 4)
            with self.device() as client:
                self.assertEqual(client.read_image(), self.old)

    def test_reset_around_commit(self):
        for fault, code in [('before-commit', 70), ('torn-commit', 71), ('after-commit', 72)]:
            self.media.write_bytes(self.original)
            with self.subTest(fault=fault), self.device(fault, cut=code) as client:
                client.request(u.CONFIRM_BACKUP, {u.ACK}, self.confirmation(self.stage(client)))
            self.assertEqual(self.media.read_bytes()[:4096], self.original[:4096])
            with self.device() as client:
                self.assertEqual(client.read_image(), self.new if code == 72 else self.old)

    def test_lost_responses_and_wraparound(self):
        for fault in ['drop-backup', 'drop-ack']:
            self.media.write_bytes(slot(self.old, 0xffffffff) + EMPTY)
            with self.device(fault) as client:
                client.upload(self.new, self.root / fault)
            self.assertEqual(self.media.read_bytes(), slot(self.old, 0xffffffff) + slot(self.new, 0))


if __name__ == '__main__':
    unittest.main()
