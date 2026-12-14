#!/usr/bin/env python3
"""Exercise the production recovery client only against disposable simulator files."""

from contextlib import redirect_stderr, redirect_stdout
import io

import hashlib
import struct
import time
import unittest
from unittest import mock
import zlib

import test_nor_upload_pty as sim
import scenario_recovery as repair

u = sim.u


def torn(data, generation, marker=b'DO\xff\xff'):
    record = sim.slot(data, generation)
    return record[:768] + marker + record[772:]


class RepairTests(unittest.TestCase):
    def setUp(self):
        self.case = sim.NorUploadTests()
        self.case.setUp()
        self.addCleanup(self.case.doCleanups)
        self.device = self.case.device
        self.media = self.case.media
        self.path = self.case.root / 'raw.bin'
        self.keep = sim.slot(self.case.old, 2)
        self.peer = torn(self.case.new, 3)
        self.original = self.keep + self.peer
        self.media.write_bytes(self.original)

    def approve(self, client, backup, target=b'B'):
        raw = self.original[:4096] if target == b'A' else self.original[4096:]
        self.assertEqual(backup.path.read_bytes(), raw)
        repair.confirm(client, backup, erase_slot=target,
                       expected_sha256=hashlib.sha256(raw).hexdigest())

    def terminal(self, client, backup, expected):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            status = client.get_status()
            self.assertEqual(status['session_token'], backup.identity[:8].hex())
            if status['state'] != u.STATE_UPDATING:
                self.assertEqual(status['state'], expected)
                return
            time.sleep(0.005)
        self.fail('missing terminal status')

    def cli(self, client, *args):
        output = io.StringIO()
        with mock.patch.object(u, 'PosixSerialTransport', return_value=client.transport), \
                redirect_stdout(output), redirect_stderr(output):
            result = repair.main(['--port', 'fake', *args])
        return result, output.getvalue()

    def test_cli_inspect_then_fresh_authorized_recovery(self):
        digest = hashlib.sha256(self.peer).hexdigest()
        with self.device() as client:
            code, output = self.cli(client, 'inspect', '--slot', 'B', '--backup', str(self.path))
            self.assertEqual(code, 0, output)
            self.assertIn(digest, output)
            self.assertEqual(self.path.read_bytes(), self.peer)
            self.assertEqual(self.media.read_bytes(), self.original)
        second = self.case.root / 'confirmed'
        with self.device() as client:
            code, output = self.cli(client, 'recover', '--slot', 'B', '--backup', str(second),
                                    '--expected-sha256', digest, '--authorize-erase')
            self.assertEqual(code, 0, output)
            self.assertIn('retained image verified', output)
        self.assertEqual(second.read_bytes(), self.peer)
        self.assertEqual(self.media.read_bytes(), self.keep + sim.EMPTY)

    def test_cli_refuses_wrong_digest_and_missing_or_abbreviated_authorization(self):
        args = ['recover', '--slot', 'B', '--backup', str(self.path), '--expected-sha256', '0'*64]
        for extra in [[], ['--authorize']]:
            with mock.patch.object(u, 'PosixSerialTransport') as port, redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    repair.main(['--port', 'fake', *args, *extra])
                port.assert_not_called()
        with self.device() as client:
            code, output = self.cli(client, *args, '--authorize-erase')
            self.assertEqual(code, 1)
            self.assertIn('no confirmation sent', output)
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_missing_capability_sends_no_repair_command(self):
        client = mock.Mock(spec=u.UploadClient)
        client.get_info.return_value = dict(version=1, max_payload=520, image_size=512, flags=3)
        with self.assertRaisesRegex(u.UploadError, 'does not currently support'):
            repair.export(client, b'B', self.path)
        self.assertEqual(client.mock_calls, [mock.call.get_info()])

    def test_both_directions_wrap_reboot_and_normal_replacement(self):
        for target, gen, marker in [(b'B', 2, b'DO\xff\xff'), (b'A', 0xffffffff, b'\xff'*4),
                                    (b'B', 10, b'DON\xc5')]:
            with self.subTest(target=target, gen=gen):
                active = sim.slot(self.case.old, gen)
                other = torn(self.case.new, (gen+1) & 0xffffffff, marker)
                def pair(peer):
                    return active + peer if target == b'B' else peer + active
                self.original = pair(other)
                self.media.write_bytes(self.original)
                with self.device(first=True) as client:
                    backup = repair.export(client, target, self.path.with_suffix(f'.{gen}'))
                    self.assertEqual(self.media.read_bytes(), self.original)
                    self.approve(client, backup, target)
                    self.terminal(client, backup, u.STATE_COMPLETE)
                    self.assertEqual(self.media.read_bytes(), pair(sim.EMPTY))
                    client.abort()
                    self.assertEqual(client.read_image(), self.case.old)
                    client.upload(self.case.new, self.case.root / f'logical-{gen}')
                    self.assertEqual(self.media.read_bytes(), pair(sim.slot(self.case.new, (gen+1) & 0xffffffff)))
                with self.device() as client:
                    self.assertEqual(client.read_image(), self.case.new)

    def test_refuse_noncanonical_or_wrong_target(self):
        for peer in [sim.EMPTY, sim.slot(self.case.new, 3), sim.slot(self.case.new, 1),
                     sim.slot(self.case.new, 2), torn(self.case.new, 4), torn(sim.image(4, 16), 3),
                     torn(self.case.new, 3, b'\x00'*4), self.peer[:-1]+b'\0', self.peer[:256]+sim.EMPTY[256:]]:
            self.media.write_bytes(self.keep + peer)
            with self.device(first=True) as client, self.assertRaises(u.UploadError):
                repair.export(client, b'B', self.path)
            self.assertEqual(self.media.read_bytes(), self.keep + peer)
        for keep, target in [(sim.EMPTY, b'B'), (self.keep[:-1]+b'\0', b'B'), (self.keep, b'A')]:
            self.media.write_bytes(keep + self.peer)
            with self.device(first=True) as client, self.assertRaises(u.UploadError):
                repair.export(client, target, self.path)
            self.assertEqual(self.media.read_bytes(), keep + self.peer)
        self.assertFalse(self.path.exists())

    def test_export_retains_both_image_pages_and_exact_marker(self):
        # Even bytes past the inner image length belong to the outer image CRC.
        data = self.case.new[:256] + bytes(range(256))
        self.peer = torn(data, 3, b'\xc4\xcf\xce\xc5')
        self.original = self.keep + self.peer
        self.media.write_bytes(self.original)
        with self.device() as client:
            backup = repair.export(client, b'B', self.path)
            self.approve(client, backup)
            self.terminal(client, backup, u.STATE_COMPLETE)
        self.assertEqual(self.media.read_bytes(), self.keep + sim.EMPTY)

    def test_repair_rejects_resealed_active_after_boot(self):
        changed = sim.slot(sim.image(42), 2) + self.peer
        with self.device('reload-media') as client:
            self.assertEqual(client.read_image(), self.case.old)
            self.media.write_bytes(changed)
            with self.assertRaisesRegex(u.UploadError, 'storage failure'):
                repair.export(client, b'B', self.path)
        self.assertFalse(self.path.exists())
        self.assertEqual(self.media.read_bytes(), changed)

    def test_repair_rejects_invalid_generation_zero_at_wrap(self):
        # Invalid records also return generation zero; generation alone cannot admit one.
        peer = bytearray(torn(self.case.new, 0))
        peer[256] ^= 1
        pair = sim.slot(self.case.old, 0xffffffff) + peer
        self.media.write_bytes(pair)
        with self.device() as client:
            self.assertEqual(client.read_image(), self.case.old)
            with self.assertRaisesRegex(u.UploadError, 'storage failure'):
                repair.export(client, b'B', self.path)
        self.assertFalse(self.path.exists())
        self.assertEqual(self.media.read_bytes(), pair)

    def test_repair_inhibited_after_failed_recheck(self):
        # Only the recheck read is disturbed. The underlying pair is still eligible.
        with self.device('changed') as client:
            backup = repair.export(client, b'B', self.path)
            self.approve(client, backup)
            self.terminal(client, backup, u.STATE_ERROR)
            client.abort()
            self.assertEqual(client.read_image(), self.case.old)
            with self.assertRaisesRegex(u.UploadError, 'invalid in current state'):
                client.request(repair.BEGIN, {repair.READY}, b'newnonceB')
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_reboot_invalidates_confirmation_and_normal_upload_still_refuses(self):
        with self.device(seed=1 << 32) as client:
            with self.assertRaisesRegex(u.UploadError, 'storage failure'):
                client.upload(self.case.new, self.case.root / 'normal')
            client.abort()
            old = repair.export(client, b'B', self.path)
        with self.device(seed=2 << 32) as client:
            new = repair.export(client, b'B', self.case.root / 'fresh')
            self.assertNotEqual(old.identity, new.identity)
            with self.assertRaisesRegex(u.UploadError, 'session token mismatch'):
                client.request(repair.CONFIRM, {u.ACK}, old.identity+struct.pack('<I', zlib.crc32(self.peer)))
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_incomplete_export_cross_protocol_and_abort(self):
        with self.device() as client:
            for bad in [bytes(8)+b'B', b'nonce123', b'nonce123C']:
                with self.assertRaises(u.UploadError):
                    client.request(repair.BEGIN, {repair.READY}, bad)
            identity = client.request(repair.BEGIN, {repair.READY}, b'nonce123B').payload
            crc = struct.pack('<I', zlib.crc32(self.peer))
            for kind, payload in [(repair.READ, identity+b'\x01'), (repair.CONFIRM, identity+crc),
                                  (u.GET_BACKUP, b''), (u.NEXT_SCENARIO, b''),
                                  (u.CONFIRM_BACKUP, identity[:8]+struct.pack('<I', zlib.crc32(bytes(512))))]:
                with self.assertRaises(u.UploadError):
                    client.request(kind, {u.ACK, repair.PAGE, u.BACKUP_READY}, payload)
            client.abort()
            with self.assertRaises(u.UploadError):
                client.request(repair.CONFIRM, {u.ACK}, identity+crc)
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_no_confirmation_on_backup_failure_or_mismatch(self):
        self.path.write_bytes(b'keep')
        with self.device() as client, self.assertRaises(u.UploadError):
            repair.export(client, b'B', self.path)
        self.assertEqual(self.path.read_bytes(), b'keep')
        with self.device() as client:
            backup = repair.export(client, b'B', self.case.root / 'backup')
            for target, digest in [(b'A', backup.sha256), (b'B', '0'*64)]:
                with self.assertRaises(u.UploadError):
                    repair.confirm(client, backup, erase_slot=target, expected_sha256=digest)
            backup.path.write_bytes(sim.EMPTY)
            with self.assertRaises(u.UploadError):
                repair.confirm(client, backup, erase_slot=b'B', expected_sha256=backup.sha256)
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_bad_token_slot_crc_and_expiry(self):
        with self.device() as client:
            backup = repair.export(client, b'B', self.path)
            crc = struct.pack('<I', zlib.crc32(self.peer))
            for payload in [bytes(8)+b'B'+crc, backup.identity[:8]+b'A'+crc, backup.identity+bytes(4)]:
                with self.assertRaises(u.UploadError):
                    client.request(repair.CONFIRM, {u.ACK}, payload)
        with self.device('expire') as client, self.assertRaises(u.UploadError):
            repair.export(client, b'B', self.case.root / 'expired')
        self.assertEqual(self.media.read_bytes(), self.original)

    def test_recheck_black_failure_and_uncertain_erase(self):
        for fault in ['changed', 'changed-peer', 'protected', 'black-timeout', 'black-error',
                      'erase-residue', 'verify-active-change', 'lost-write', 'busy']:
            with self.subTest(fault=fault), self.device(fault) as client:
                backup = repair.export(client, b'B', self.case.root / fault)
                self.approve(client, backup)
                self.terminal(client, backup, u.STATE_ERROR)
                expected = self.peer
                if fault in ('lost-write', 'busy', 'verify-active-change'):
                    expected = sim.EMPTY
                if fault == 'erase-residue':
                    expected = sim.EMPTY[:-1]+b'\0'
                self.assertEqual(self.media.read_bytes(), self.keep + expected)
                if fault == 'busy':
                    with self.assertRaises(u.UploadError):
                        client.abort()
                elif fault in ('lost-write', 'erase-residue', 'verify-active-change'):
                    client.abort()
                    self.assertEqual(client.read_image(), self.case.old)
                    self.assertFalse(client.get_info()['flags'] & 1)
            self.media.write_bytes(self.original)

    def test_confirmed_disconnect_and_reboot(self):
        with self.device() as client:
            backup = repair.export(client, b'B', self.path)
            self.approve(client, backup)
            client.transport.close()
            deadline = time.monotonic() + 4
            while self.media.read_bytes() != self.keep + sim.EMPTY:
                self.assertLess(time.monotonic(), deadline)
                time.sleep(0.01)
        with self.device() as client:
            self.assertEqual(client.read_image(), self.case.old)

    def test_lost_ack_never_replay(self):
        with self.device('drop-ack') as client:
            backup = repair.export(client, b'B', self.path)
            with self.assertRaises(TimeoutError):
                self.approve(client, backup)
            self.terminal(client, backup, u.STATE_COMPLETE)
            with self.assertRaises(u.UploadError):
                client.request(repair.CONFIRM, {u.ACK}, backup.identity+struct.pack('<I', zlib.crc32(self.peer)))
        self.assertEqual(self.media.read_bytes(), self.keep + sim.EMPTY)
        with self.device() as client:
            self.assertEqual(client.read_image(), self.case.old)


if __name__ == '__main__':
    unittest.main()
