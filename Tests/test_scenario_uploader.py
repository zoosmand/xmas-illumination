#!/usr/bin/env python3
"""Tests for the dependency-free XMUP scenario uploader."""

import binascii
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import stat
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import scenario_compiler as compiler  # noqa: E402
import scenario_uploader as uploader  # noqa: E402


def valid_image() -> bytes:
    scenario = compiler.compile_scenario("FILL 1 2 3\nSHOW\nEND\n", 16)
    return compiler.build_image([scenario], 16)


class FakeTransport:
    def __init__(self, eeprom: bytes, drop_initial_backup: bool = False,
                 mismatch_readback: bool = False,
                 fail_update: bool = False,
                 drop_confirm_ack: bool = False,
                 fail_stage: bool = False,
                 update_supported: bool = True) -> None:
        self.eeprom = bytearray(eeprom)
        self.drop_initial_backup = drop_initial_backup
        self.mismatch_readback = mismatch_readback
        self.fail_update = fail_update
        self.drop_confirm_ack = drop_confirm_ack
        self.fail_stage = fail_stage
        self.update_supported = update_supported
        self.selection_supported = False
        self.request_parser = uploader.FrameParser()
        self.output = bytearray()
        self.token_counter = 0
        self.token = b""
        self.staged = b""
        self.backup = b""
        self.state = uploader.STATE_IDLE
        self.status_polls = 0
        self.confirm_hook = None
        self.closed = False
        self.requests: list[int] = []

    def _queue(self, frame_type: int, sequence: int, payload: bytes = b"") -> None:
        self.output.extend(b"noise")
        self.output.extend(uploader.encode_frame(frame_type, sequence, payload))

    def write(self, data: bytes) -> None:
        frames = self.request_parser.feed(data)
        if len(frames) != 1:
            raise AssertionError("expected one request frame")
        frame = frames[0]
        self.requests.append(frame.type)
        if frame.type == uploader.GET_INFO:
            self._queue(uploader.INFO, frame.sequence,
                        struct.pack("<BBHHH", 1,
                                    int(self.update_supported) | (2 if self.selection_supported else 0),
                                    520, 512, 0))
        elif frame.type == uploader.NEXT_SCENARIO:
            assert frame.payload == b""
            self._queue(uploader.ACK, frame.sequence, bytes([frame.type]))
        elif frame.type == uploader.READ_IMAGE:
            image = bytes(self.eeprom)
            if self.mismatch_readback:
                image = bytes([image[0] ^ 1]) + image[1:]
            self._queue(uploader.IMAGE, frame.sequence, image)
        elif frame.type == uploader.STAGE_IMAGE:
            if len(frame.payload) != 520:
                raise AssertionError("bad stage length")
            if self.fail_stage:
                self.state = uploader.STATE_ERROR
                self._queue(uploader.ERROR, frame.sequence,
                            bytes([8, uploader.STAGE_IMAGE]))
                return
            self.token_counter += 1
            self.token = self.token_counter.to_bytes(8, "little")
            self.staged = frame.payload[8:]
            self.backup = bytes(self.eeprom)
            self.state = uploader.STATE_BACKUP_READY
            if not self.drop_initial_backup:
                self._queue(uploader.BACKUP_READY, frame.sequence,
                            self.token + self.backup)
            self.drop_initial_backup = False
        elif frame.type == uploader.GET_BACKUP:
            self._queue(uploader.BACKUP_READY, frame.sequence,
                        self.token + self.backup)
        elif frame.type == uploader.CONFIRM_BACKUP:
            if self.confirm_hook is not None:
                self.confirm_hook()
            expected = self.token + struct.pack(
                "<I", binascii.crc32(self.backup) & 0xFFFFFFFF
            )
            if frame.payload != expected:
                self._queue(uploader.ERROR, frame.sequence,
                            bytes([7, uploader.CONFIRM_BACKUP]))
            else:
                self.state = uploader.STATE_UPDATING
                self.status_polls = 0
                self.eeprom[:] = self.staged
                if not self.drop_confirm_ack:
                    self._queue(uploader.ACK, frame.sequence,
                                bytes([uploader.CONFIRM_BACKUP]))
        elif frame.type == uploader.GET_STATUS:
            self.status_polls += 1
            if self.state == uploader.STATE_UPDATING and self.status_polls >= 2:
                self.state = (uploader.STATE_ERROR if self.fail_update
                              else uploader.STATE_COMPLETE)
            payload = bytearray(16)
            payload[0] = self.state
            payload[8:16] = self.token or (b"\x00" * 8)
            self._queue(uploader.UPDATE_STATUS, frame.sequence, bytes(payload))
        elif frame.type == uploader.ABORT:
            self.state = uploader.STATE_IDLE
            self._queue(uploader.ACK, frame.sequence, bytes([uploader.ABORT]))
        else:
            self._queue(uploader.ERROR, frame.sequence, bytes([1, frame.type]))

    def read(self, timeout: float) -> bytes:
        del timeout
        if not self.output:
            return b""
        length = min(len(self.output), 7)
        chunk = bytes(self.output[:length])
        del self.output[:length]
        return chunk

    def close(self) -> None:
        self.closed = True


class ScenarioUploaderTests(unittest.TestCase):
    def test_known_vector(self) -> None:
        frame = uploader.encode_frame(uploader.STAGE_IMAGE, 0x7A, b"abc")
        self.assertEqual(
            frame.hex(" "),
            "58 4d 55 50 01 03 7a 03 00 61 62 63 cd 09 1c bf",
        )

    def test_parser_fragmentation_noise_and_crc_recovery(self) -> None:
        parser = uploader.FrameParser()
        good = uploader.encode_frame(uploader.GET_INFO, 9)
        bad = bytearray(good)
        bad[-1] ^= 1
        frames = []
        stream = b"junk" + bytes(bad) + b"XMXMU" + good
        for byte in stream:
            frames.extend(parser.feed(bytes([byte])))
        self.assertEqual(frames, [uploader.Frame(uploader.GET_INFO, 9, b"")])
        self.assertIn("frame CRC mismatch", parser.errors)

    def test_crc_failure_rescans_for_embedded_valid_frame(self) -> None:
        parser = uploader.FrameParser()
        inner = uploader.encode_frame(uploader.GET_STATUS, 7)
        body = struct.pack("<BBBH", 1, 0x55, 1, len(inner)) + inner
        false_frame = (uploader.MAGIC + body
                       + struct.pack("<I", 0xDEADBEEF))
        self.assertEqual(
            parser.feed(false_frame),
            [uploader.Frame(uploader.GET_STATUS, 7, b"")],
        )
        self.assertIn("frame CRC mismatch", parser.errors)

    def test_new_request_drops_stale_pending_event_before_sequence_wrap(self) -> None:
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake, timeout=0.01)
        client.sequence = 0xFF
        client.pending.append(
            uploader.Frame(uploader.BACKUP_READY, 0, bytes(520))
        )
        self.assertEqual(client.get_info()["version"], 1)
        self.assertEqual(client.pending, [])

    def test_info_and_device_error(self) -> None:
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake, timeout=0.01)
        self.assertEqual(client.get_info()["max_payload"], 520)
        with self.assertRaisesRegex(uploader.UploadError, "unsupported type"):
            client.request(0x55, {uploader.ACK})

    def test_upload_rejects_device_without_update_capability(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512), update_supported=False)
        client = uploader.UploadClient(fake, timeout=0.01)
        with tempfile.TemporaryDirectory() as directory:
            backup_path = Path(directory) / "backup.bin"
            with self.assertRaisesRegex(
                uploader.UploadError, "does not currently allow scenario updates"
            ):
                client.upload(image, backup_path)
            self.assertFalse(backup_path.exists())
        self.assertEqual(fake.requests, [uploader.GET_INFO])

    def test_upload_retransmits_backup_and_publishes_before_confirm(self) -> None:
        image = valid_image()
        old = bytes((index & 0xFF) for index in range(512))
        fake = FakeTransport(old, drop_initial_backup=True)
        client = uploader.UploadClient(fake, timeout=0.001)
        with tempfile.TemporaryDirectory() as directory:
            backup_path = Path(directory) / "backup.bin"

            def confirm_hook() -> None:
                self.assertTrue(backup_path.exists())
                self.assertEqual(backup_path.read_bytes(), old)

            fake.confirm_hook = confirm_hook
            client.upload(image, backup_path, stage_timeout=0.001,
                          poll_interval=0.0)
            self.assertEqual(backup_path.read_bytes(), old)
            self.assertEqual(stat.S_IMODE(backup_path.stat().st_mode), 0o600)
            self.assertEqual(bytes(fake.eeprom), image)
        self.assertIn(uploader.GET_BACKUP, fake.requests)
        self.assertIn(uploader.GET_STATUS, fake.requests)
        self.assertLess(fake.requests.index(uploader.GET_STATUS),
                        fake.requests.index(uploader.GET_BACKUP))
        self.assertLess(fake.requests.index(uploader.GET_BACKUP),
                        fake.requests.index(uploader.CONFIRM_BACKUP))

    def test_all_zero_random_nonce_is_retried(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake, timeout=0.01)
        with tempfile.TemporaryDirectory() as directory:
            with mock.patch.object(
                uploader.secrets, "token_bytes",
                side_effect=[b"\x00" * 8, b"\x11" * 8],
            ) as token_bytes:
                client.upload(image, Path(directory) / "backup.bin",
                              poll_interval=0.0)
            self.assertEqual(token_bytes.call_count, 2)

    def test_lost_confirmation_ack_uses_status_without_resending(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512), drop_confirm_ack=True)
        client = uploader.UploadClient(fake, timeout=0.001)
        with tempfile.TemporaryDirectory() as directory:
            client.upload(image, Path(directory) / "backup.bin",
                          poll_interval=0.0)
        self.assertEqual(fake.requests.count(uploader.CONFIRM_BACKUP), 1)
        self.assertEqual(bytes(fake.eeprom), image)

    def test_existing_backup_blocks_before_stage(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake)
        with tempfile.TemporaryDirectory() as directory:
            backup_path = Path(directory) / "backup.bin"
            backup_path.write_bytes(b"existing")
            with self.assertRaisesRegex(uploader.UploadError, "already exists"):
                client.upload(image, backup_path)
        self.assertNotIn(uploader.STAGE_IMAGE, fake.requests)

    def test_invalid_image_blocks_before_stage(self) -> None:
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake)
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(scenario_error_type()):
                client.upload(bytes(512), Path(directory) / "backup.bin")
        self.assertEqual(fake.requests, [])

    def test_stage_error_is_aborted_and_next_attempt_can_start(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512), fail_stage=True)
        client = uploader.UploadClient(fake, timeout=0.01)
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(uploader.UploadError, "storage failure"):
                client.upload(image, Path(directory) / "backup.bin")
        self.assertEqual(fake.state, uploader.STATE_IDLE)
        self.assertIn(uploader.GET_STATUS, fake.requests)
        self.assertIn(uploader.ABORT, fake.requests)
        fake.fail_stage = False
        with tempfile.TemporaryDirectory() as directory:
            client.upload(image, Path(directory) / "backup.bin",
                          poll_interval=0.0)
        self.assertEqual(bytes(fake.eeprom), image)

    def test_status_and_abort_methods(self) -> None:
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake, timeout=0.01)
        status = client.get_status()
        self.assertEqual(status["state"], uploader.STATE_IDLE)
        self.assertEqual(status["session_token"], "00" * 8)
        client.abort()
        self.assertEqual(fake.state, uploader.STATE_IDLE)

    def test_pixel_mismatch_blocks_before_stage(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512))
        client = uploader.UploadClient(fake)
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(uploader.UploadError, "expected 32"):
                client.upload(image, Path(directory) / "backup.bin",
                              expected_pixels=32)
        self.assertEqual(fake.requests, [])

    def test_terminal_device_error_preserves_backup(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512), fail_update=True)
        client = uploader.UploadClient(fake, timeout=0.01)
        with tempfile.TemporaryDirectory() as directory:
            backup_path = Path(directory) / "backup.bin"
            with self.assertRaisesRegex(uploader.UploadError, "update failed"):
                client.upload(image, backup_path, poll_interval=0.0)
            self.assertTrue(backup_path.exists())
            self.assertEqual(len(backup_path.read_bytes()), 512)
        self.assertIn(uploader.ABORT, fake.requests)
        self.assertEqual(fake.state, uploader.STATE_IDLE)

    def test_readback_mismatch_is_error_but_backup_is_preserved(self) -> None:
        image = valid_image()
        fake = FakeTransport(bytes(512), mismatch_readback=True)
        client = uploader.UploadClient(fake, timeout=0.01)
        with tempfile.TemporaryDirectory() as directory:
            backup_path = Path(directory) / "backup.bin"
            with self.assertRaisesRegex(uploader.UploadError, "does not match"):
                client.upload(image, backup_path, poll_interval=0.0)
            self.assertTrue(backup_path.exists())
            self.assertEqual(len(backup_path.read_bytes()), 512)

    def test_next_cli_requires_capability_and_sends_one_event(self) -> None:
        fake = FakeTransport(bytes(512), update_supported=False)
        with self.assertRaisesRegex(uploader.UploadError, "does not support"):
            uploader.UploadClient(fake).next_scenario()
        self.assertEqual(fake.requests, [uploader.GET_INFO])
        fake.selection_supported = True
        fake.requests.clear()
        with mock.patch.object(uploader, "PosixSerialTransport", return_value=fake):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(uploader.main(["--port", "fake", "next"]), 0)
        self.assertEqual(fake.requests, [uploader.GET_INFO, uploader.NEXT_SCENARIO])

    def test_next_never_retries_missing_or_wrong_ack(self) -> None:
        client = uploader.UploadClient(FakeTransport(bytes(512)))
        info = uploader.Frame(uploader.INFO, 1, struct.pack("<BBHHH", 1, 2, 520, 512, 0))
        for result in (TimeoutError(), uploader.Frame(uploader.ACK, 2, b"\\x06")):
            with mock.patch.object(client, "request", side_effect=[info, result]) as request:
                with self.assertRaises(uploader.UploadError):
                    client.next_scenario()
                self.assertEqual(request.call_count, 2)

    def test_status_and_abort_cli_commands(self) -> None:
        fake = FakeTransport(bytes(512))
        output = io.StringIO()
        with mock.patch.object(uploader, "PosixSerialTransport",
                               return_value=fake):
            with redirect_stdout(output):
                self.assertEqual(
                    uploader.main(["--port", "fake", "status"]), 0
                )
        self.assertIn('"state": 0', output.getvalue())

        fake = FakeTransport(bytes(512))
        output = io.StringIO()
        with mock.patch.object(uploader, "PosixSerialTransport",
                               return_value=fake):
            with redirect_stdout(output):
                self.assertEqual(
                    uploader.main(["--port", "fake", "abort"]), 0
                )
        self.assertIn("reset to idle", output.getvalue())
        self.assertIn(uploader.ABORT, fake.requests)

    def test_atomic_backup_reports_missing_hard_link_support(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "backup.bin"
            with mock.patch.object(uploader.os, "link",
                                   side_effect=OSError("unsupported")):
                with self.assertRaisesRegex(
                    uploader.UploadError, "must support hard links"
                ):
                    uploader._atomic_create(path, bytes(512))
            self.assertFalse(path.exists())

    def test_cli_requires_explicit_authorization(self) -> None:
        errors = io.StringIO()
        with redirect_stderr(errors):
            result = uploader.main(
                ["--port", "/dev/null", "upload", "image.bin",
                 "--backup", "backup.bin"]
            )
        self.assertEqual(result, 2)
        self.assertIn("--authorize-write", errors.getvalue())


def scenario_error_type() -> type[Exception]:
    return uploader.scenario_disassembler.DisassembleError


if __name__ == "__main__":
    unittest.main()
