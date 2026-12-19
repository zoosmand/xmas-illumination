#!/usr/bin/env python3
"""Dependency-free version-1 XMUP scenario uploader."""

from __future__ import annotations

import argparse
import binascii
from dataclasses import dataclass
import errno
import fcntl
import json
import os
from pathlib import Path
import secrets
import select
import struct
import sys
import tempfile
import termios
import time
from typing import Iterable, Protocol

import scenario_disassembler

MAGIC = b"XMUP"
VERSION = 1
MAX_PAYLOAD = 520
HEADER_SIZE = 9
CRC_SIZE = 4

GET_INFO = 0x01
READ_IMAGE = 0x02
STAGE_IMAGE = 0x03
CONFIRM_BACKUP = 0x04
GET_STATUS = 0x05
ABORT = 0x06
GET_BACKUP = 0x07
NEXT_SCENARIO = 0x08
CAP_NEXT_SCENARIO = 0x02
CAP_SHOW_STAGE = 0x08
CAP_SHOW_INSTALL = 0x10
SHOW_OPEN, SHOW_SAVE, SHOW_CONFIRM = range(0x24, 0x27)
SHOW_BEGIN, SHOW_DATA, SHOW_FINISH, SHOW_CANCEL = range(0x20, 0x24)
INFO = 0x81
IMAGE = 0x82
BACKUP_READY = 0x83
UPDATE_STATUS = 0x84
ACK = 0x85
ERROR = 0xFF

STATE_IDLE = 0
STATE_BACKING_UP = 2
STATE_BACKUP_READY = 3
STATE_UPDATING = 4
STATE_COMPLETE = 5
STATE_ERROR = 6

STORAGE_STATUS_NAMES = {
    0: "ok",
    1: "busy",
    2: "invalid argument",
    3: "out of range",
    4: "timeout",
    5: "I/O error",
    6: "write protected",
}

ERROR_NAMES = {
    1: "unsupported type",
    2: "invalid payload length",
    3: "request invalid in current state",
    4: "invalid scenario image",
    5: "invalid host attempt nonce",
    6: "session token mismatch",
    7: "backup CRC mismatch",
    8: "storage failure",
    9: "configuration failure",
    10: "scenario updates disabled",
    11: "incomplete or out-of-order show",
    12: "show file CRC mismatch",
    13: "show session expired or lost",
    14: "unsafe show target or installation failure",
    15: "show confirmation mismatch",
}


class UploadError(RuntimeError):
    """Protocol, transport, device, or safety failure."""


class Transport(Protocol):
    """Minimal byte-stream transport used by UploadClient."""

    def write(self, data: bytes) -> None: ...
    def read(self, timeout: float) -> bytes: ...
    def close(self) -> None: ...


@dataclass(frozen=True)
class Frame:
    """One validated XMUP frame."""

    type: int
    sequence: int
    payload: bytes


def encode_frame(frame_type: int, sequence: int, payload: bytes = b"") -> bytes:
    """Encode one version-1 frame."""
    if not 0 <= frame_type <= 0xFF or not 0 <= sequence <= 0xFF:
        raise ValueError("frame type and sequence must fit in one byte")
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload exceeds {MAX_PAYLOAD} bytes")
    body = struct.pack("<BBBH", VERSION, frame_type, sequence, len(payload)) + payload
    return MAGIC + body + struct.pack("<I", binascii.crc32(body) & 0xFFFFFFFF)


class FrameParser:
    """Incremental host parser that discards malformed frames and noise."""

    def __init__(self) -> None:
        self.buffer = bytearray()
        self.errors: list[str] = []

    def feed(self, data: bytes) -> list[Frame]:
        self.buffer.extend(data)
        frames: list[Frame] = []
        while True:
            magic_at = self.buffer.find(MAGIC)
            if magic_at < 0:
                self.buffer[:] = self.buffer[-3:]
                break
            if magic_at:
                del self.buffer[:magic_at]
            if len(self.buffer) < HEADER_SIZE:
                break
            version, frame_type, sequence, length = struct.unpack_from(
                "<BBBH", self.buffer, 4
            )
            if version != VERSION:
                self.errors.append(f"unsupported protocol version {version}")
                del self.buffer[0]
                continue
            if length > MAX_PAYLOAD:
                self.errors.append(f"oversized payload length {length}")
                del self.buffer[0]
                continue
            frame_length = HEADER_SIZE + length + CRC_SIZE
            if len(self.buffer) < frame_length:
                break
            body = bytes(self.buffer[4:HEADER_SIZE + length])
            received_crc = struct.unpack_from("<I", self.buffer,
                                              HEADER_SIZE + length)[0]
            expected_crc = binascii.crc32(body) & 0xFFFFFFFF
            if received_crc != expected_crc:
                self.errors.append("frame CRC mismatch")
                del self.buffer[0]
                continue
            payload = bytes(self.buffer[HEADER_SIZE:HEADER_SIZE + length])
            frames.append(Frame(frame_type, sequence, payload))
            del self.buffer[:frame_length]
        return frames


class PosixSerialTransport:
    """POSIX raw 8N1 serial transport implemented with the standard library."""

    def __init__(self, device: str, baud: int) -> None:
        speed = getattr(termios, f"B{baud}", None)
        if speed is None:
            raise UploadError(f"unsupported baud rate: {baud}")
        self.fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            exclusive = getattr(termios, "TIOCEXCL", None)
            if exclusive is not None:
                fcntl.ioctl(self.fd, exclusive)
            attrs = termios.tcgetattr(self.fd)
            attrs[0] = 0
            attrs[1] = 0
            attrs[2] = termios.CLOCAL | termios.CREAD | termios.CS8
            attrs[3] = 0
            attrs[4] = speed
            attrs[5] = speed
            attrs[6][termios.VMIN] = 0
            attrs[6][termios.VTIME] = 0
            termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
            termios.tcflush(self.fd, termios.TCIOFLUSH)
        except Exception:
            os.close(self.fd)
            self.fd = -1
            raise

    def write(self, data: bytes) -> None:
        view = memoryview(data)
        while view:
            _, writable, _ = select.select([], [self.fd], [], 1.0)
            if not writable:
                raise UploadError("serial write timeout")
            try:
                written = os.write(self.fd, view)
            except BlockingIOError:
                continue
            except OSError as error:
                if error.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                    continue
                raise
            if written <= 0:
                raise UploadError("serial write failed")
            view = view[written:]

    def read(self, timeout: float) -> bytes:
        readable, _, _ = select.select([self.fd], [], [], max(0.0, timeout))
        if not readable:
            return b""
        return os.read(self.fd, 1024)

    def close(self) -> None:
        if self.fd >= 0:
            release_exclusive = getattr(termios, "TIOCNXCL", None)
            if release_exclusive is not None:
                try:
                    fcntl.ioctl(self.fd, release_exclusive)
                except OSError:
                    pass
            os.close(self.fd)
            self.fd = -1


class UploadClient:
    """Synchronous version-1 client over an injected byte transport."""

    def __init__(self, transport: Transport, timeout: float = 5.0) -> None:
        self.transport = transport
        self.timeout = timeout
        self.sequence = 0
        self.parser = FrameParser()
        self.pending: list[Frame] = []

    def _next_sequence(self) -> int:
        self.sequence = (self.sequence + 1) & 0xFF
        return self.sequence

    def _send(self, frame_type: int, payload: bytes = b"") -> int:
        # Only one request is outstanding. Unmatched asynchronous events from a
        # previous request must not survive until the 8-bit sequence wraps.
        self.pending.clear()
        sequence = self._next_sequence()
        self.transport.write(encode_frame(frame_type, sequence, payload))
        return sequence

    def _wait(self, sequence: int, accepted: set[int], timeout: float) -> Frame:
        deadline = time.monotonic() + timeout
        while True:
            for index, frame in enumerate(self.pending):
                if frame.sequence == sequence:
                    self.pending.pop(index)
                    if frame.type == ERROR:
                        code = frame.payload[0] if frame.payload else 0
                        detail = ERROR_NAMES.get(code, f"unknown error {code}")
                        raise UploadError(f"device rejected request: {detail}")
                    if frame.type not in accepted:
                        raise UploadError(f"unexpected response type 0x{frame.type:02X}")
                    return frame
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                details = f"; last parser error: {self.parser.errors[-1]}" \
                    if self.parser.errors else ""
                raise TimeoutError(f"response timeout{details}")
            chunk = self.transport.read(remaining)
            if chunk:
                self.pending.extend(self.parser.feed(chunk))

    def _stage_response_or_resynchronize(self, sequence: int) -> Frame | None:
        """Drain until 25 ms quiet, preserving a late valid stage response."""
        deadline = time.monotonic() + 1.0
        while time.monotonic() < deadline:
            chunk = self.transport.read(0.025)
            if not chunk:
                self.parser = FrameParser()
                return None
            self.pending.extend(self.parser.feed(chunk))
            for index, frame in enumerate(self.pending):
                if frame.sequence == sequence:
                    self.pending.pop(index)
                    if frame.type == ERROR:
                        code = frame.payload[0] if frame.payload else 0
                        raise UploadError(
                            f"device rejected request: "
                            f"{ERROR_NAMES.get(code, f'unknown error {code}')}"
                        )
                    if frame.type != BACKUP_READY:
                        raise UploadError(
                            f"unexpected response type 0x{frame.type:02X}"
                        )
                    return frame
        raise UploadError("serial stream did not become quiet after timeout")

    def request(self, request_type: int, response_types: set[int],
                payload: bytes = b"", timeout: float | None = None) -> Frame:
        sequence = self._send(request_type, payload)
        return self._wait(sequence, response_types,
                          self.timeout if timeout is None else timeout)

    def get_info(self) -> dict[str, int]:
        return self._decode_info(self.request(GET_INFO, {INFO}))

    @staticmethod
    def _decode_info(frame: Frame) -> dict[str, int]:
        if len(frame.payload) != 8:
            raise UploadError("invalid INFO payload length")
        version, flags, maximum, image_size, reserved = struct.unpack(
            "<BBHHH", frame.payload
        )
        if reserved != 0:
            raise UploadError("nonzero INFO reserved field")
        return {"version": version, "flags": flags,
                "max_payload": maximum, "image_size": image_size}

    def stage_show(self, show: int, image: bytes) -> bytes:
        """Stage a v2 file in simulator RAM only. Return its nine-byte session key."""
        return self._transfer_show(show, image, None, None)

    def install_show(self, show: int, image: bytes, backup_path: Path | None = None,
                     *, provision: bool = False) -> None:
        """Replace a simulated show with a durable bank backup, or explicitly
        provision a blank pair. Never retry after an uncertain result.
        """
        if type(provision) is not bool or provision != (backup_path is None):
            raise UploadError("provide either a backup path or explicit provisioning")
        if backup_path is not None and (not backup_path.parent.is_dir()
                                        or os.path.lexists(backup_path)):
            raise UploadError("need a new backup in an existing directory")
        self._transfer_show(show, image, int(provision), backup_path)

    def provision_show8(self, first: Path, second: Path, reviewed_sha256: str) -> None:
        """One approved RET6 attempt only. Never retry after an uncertain result."""
        import show_plan
        expected = show_plan.expected_media(first, second, reviewed_sha256)
        self._transfer_show(8, expected[show_plan.BASE:show_plan.BASE + 4096],
                            1, None, controlled=True)

    def control_show8(self, action: str) -> bytes:
        """List, select, advance or leave the qualification show. Never retry an ACK."""
        commands = {"list": (0x30, b"\x08"), "select": (0x31, b"\x08\x00"),
                    "next": (NEXT_SCENARIO, b""), "boot": (0x31, bytes(2))}
        info = self.get_info()
        if (action not in commands or info["flags"] not in (0x22, 0x62)
                or info["version"] != VERSION or info["max_payload"] != MAX_PAYLOAD
                or info["image_size"] != 512):
            raise UploadError("expected RET6 show control")
        record = struct.pack("<BBHII", 0, 6, 1040, 1, 0x56c81f73)

        def status() -> bytes:
            """Read the exact phase 9 report, not legacy updater status."""
            report = self.request(0x32, {0xb2}).payload
            if len(report) != 43:
                raise UploadError("invalid show status")
            return report

        entry = 0
        if action == "select":
            self.control_show8("list")
        if action == "next":
            previous = status()
            if (previous[0] != 6 or previous[30:] != b"\x08" + record
                    or previous[3] >= 6):
                raise UploadError("expected show 8 playback")
            entry = (previous[3] + 1) % 6
        command, payload = commands[action]
        if self.request(command, {ACK}, payload).payload != bytes([command]):
            raise UploadError("uncertain show command")
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            report = status()
            if report[0] in (1, 2, 3):
                time.sleep(0.02)
                continue
            if action == "list":
                if (report[:3] == bytes([4, 8, 3]) and report[4:17] == b"\x05" + record
                        and report[17] == 1):
                    return report
            elif (report[0] == 6 and report[3] == entry
                  and (report[30] == 0 if action == "boot" else report[30:] == b"\x08" + record)):
                return report
            raise UploadError(f"unexpected show report: {report.hex()}")
        raise TimeoutError("show control timeout; inspect status before further commands")

    def _transfer_show(self, show: int, image: bytes, mode: int | None,
                       backup_path: Path | None, *, controlled: bool = False) -> bytes:
        """Share negotiation and ordered staging, not installation authority."""
        if not 1 <= show <= 8:
            raise UploadError("show ID must be 1..8")
        try:
            scenario_disassembler.parse_image(image, required_version=2)
        except scenario_disassembler.DisassembleError as exc:
            raise UploadError(str(exc)) from exc

        limit = time.monotonic() + min(self.timeout, 1.0)
        sequence = self._send(GET_INFO)
        info = self._decode_info(self._wait(sequence, {INFO}, limit - time.monotonic()))
        if time.monotonic() >= limit:
            raise TimeoutError("late show capability response")
        required = CAP_SHOW_STAGE | (CAP_SHOW_INSTALL if mode is not None else 0)
        compatible = (info["flags"] == 0x62 if controlled
                      else info["flags"] & required == required)
        if (info["version"] != VERSION or not compatible
                or info["max_payload"] != MAX_PAYLOAD or info["image_size"] != 512):
            raise UploadError("device does not advertise compatible show staging")

        nonce = secrets.token_bytes(8)
        if not any(nonce):
            raise UploadError("zero show nonce")
        manifest = struct.pack("<HI", len(image), binascii.crc32(image))
        deadline = time.monotonic() + 10.0

        def exchange(command: int, payload: bytes) -> bytes:
            """Include blocking transport writes in both deadlines; never retry."""
            start = time.monotonic()
            if start >= deadline:
                raise TimeoutError("show transfer expired")
            seconds = {SHOW_OPEN: 10, SHOW_FINISH: 5, SHOW_CONFIRM: 15}.get(command, 1)
            limit = min(start + seconds, start + self.timeout)
            if command != SHOW_CONFIRM:
                limit = min(limit, deadline)
            sequence = self._send(command, payload)
            frame = self._wait(sequence, {command | 0x80}, limit - time.monotonic())
            if time.monotonic() >= limit:
                raise TimeoutError("late show response")
            return frame.payload

        opening = nonce + bytes([show]) + manifest
        if mode is None:
            begin = exchange(SHOW_BEGIN, opening)
        else:
            begin = exchange(SHOW_OPEN, opening + bytes([mode]))
            deadline = time.monotonic() + 10.0
        key = begin[8:17]
        if (len(begin) != (17 if mode is None else 33)
                or begin[:8] != nonce or key[-1] != show
                or not any(key[:4]) or not any(key[4:8])):
            raise UploadError("invalid show session")
        token = begin[8:]
        if mode is not None:
            if (token[9] != mode or token[19:] != manifest
                    or (mode == 0 and token[10] > 1)
                    or (mode == 1 and token[10:19] != b"\xff" + bytes(8))):
                raise UploadError("invalid installation offer")
        for offset in range(0, len(image), 256):
            data = image[offset:offset + 256]
            reply = exchange(SHOW_DATA, key + struct.pack("<H", offset) + data)
            if reply != key + struct.pack("<H", offset + len(data)):
                raise UploadError("invalid show progress")
        if exchange(SHOW_FINISH, key + manifest) != key + manifest:
            raise UploadError("invalid staged show receipt")
        if backup_path is not None:
            backup = bytearray()
            for offset in range(0, 8192, 32):
                prefix = key + struct.pack("<H", offset)
                part = exchange(SHOW_SAVE, prefix)
                if len(part) != 43 or not part.startswith(prefix):
                    raise UploadError("invalid bank backup progress")
                backup.extend(part[11:])
            _verify_show_backup(bytes(backup), token)
            _atomic_create(backup_path, bytes(backup))
            if backup_path.read_bytes() != backup:
                raise UploadError("bank backup readback mismatch")
        if mode is not None and exchange(SHOW_CONFIRM, token) != token:
            raise UploadError("uncertain installation outcome")
        return key

    def read_image(self, timeout: float = 15.0) -> bytes:
        frame = self.request(READ_IMAGE, {IMAGE}, timeout=timeout)
        if len(frame.payload) != 512:
            raise UploadError("invalid IMAGE payload length")
        return frame.payload

    def _status(self) -> bytes:
        frame = self.request(GET_STATUS, {UPDATE_STATUS})
        if len(frame.payload) != 16:
            raise UploadError("invalid UPDATE_STATUS payload length")
        return frame.payload

    def get_status(self) -> dict[str, int | str]:
        payload = self._status()
        return {
            "state": payload[0],
            "updater_status": payload[1],
            "storage_status": payload[2],
            "image_status": payload[3],
            "address": struct.unpack_from("<H", payload, 4)[0],
            "session_token": payload[8:16].hex(),
        }

    def next_scenario(self) -> None:
        """Request one transition. Never retry a potentially accepted toggle."""
        if not self.get_info()["flags"] & CAP_NEXT_SCENARIO:
            raise UploadError("device does not support scenario selection")
        try:
            frame = self.request(NEXT_SCENARIO, {ACK})
        except TimeoutError as exc:
            raise UploadError("scenario ACK lost; check playback before retrying") from exc
        if frame.payload != bytes([NEXT_SCENARIO]):
            raise UploadError("invalid NEXT_SCENARIO acknowledgement")

    def abort(self) -> None:
        frame = self.request(ABORT, {ACK})
        if frame.payload != bytes([ABORT]):
            raise UploadError("invalid abort ACK")

    def _cleanup_prewrite_state(self) -> None:
        """Best-effort reset after a stage/backup failure before confirmation."""
        try:
            state = self._status()[0]
            if state in (STATE_BACKING_UP, STATE_BACKUP_READY, STATE_ERROR):
                self.abort()
        except (UploadError, TimeoutError):
            pass

    def upload(self, image: bytes, backup_path: Path,
               stage_timeout: float = 30.0,
               poll_interval: float = 0.05,
               expected_pixels: int | None = None) -> None:
        parsed = scenario_disassembler.parse_image(image, "upload image", required_version=1)
        if expected_pixels is not None and parsed.pixels != expected_pixels:
            raise UploadError(
                f"image requires {parsed.pixels} pixels, expected "
                f"{expected_pixels}"
            )
        if backup_path.exists():
            raise UploadError(f"backup already exists: {backup_path}")
        info = self.get_info()
        if (info["flags"] & 1) == 0:
            raise UploadError("device does not currently allow scenario updates")
        host_nonce = b"\x00" * 8
        while host_nonce == b"\x00" * 8:
            host_nonce = secrets.token_bytes(8)
        stage_sequence = self._send(STAGE_IMAGE, host_nonce + image)
        stage_deadline = time.monotonic() + stage_timeout
        try:
            backup_frame = self._wait(
                stage_sequence, {BACKUP_READY}, min(stage_timeout, 0.1)
            )
        except UploadError:
            self._cleanup_prewrite_state()
            raise
        except TimeoutError:
            try:
                backup_frame = self._stage_response_or_resynchronize(
                    stage_sequence
                )
                while backup_frame is None:
                    status = self._status()
                    state = status[0]
                    if state == STATE_BACKUP_READY:
                        backup_frame = self.request(
                            GET_BACKUP, {BACKUP_READY}
                        )
                        break
                    if state == STATE_ERROR:
                        storage_name = STORAGE_STATUS_NAMES.get(
                            status[2], f"status {status[2]}"
                        )
                        failure = (
                            f"stage failed: storage failure ({storage_name}); "
                            f"updater={status[1]} image={status[3]}"
                        )
                        self.abort()
                        raise UploadError(failure)
                    if state != STATE_BACKING_UP:
                        raise UploadError(f"unexpected stage state {state}")
                    if time.monotonic() >= stage_deadline:
                        self.abort()
                        raise UploadError("stage/backup timeout")
                    time.sleep(poll_interval)
            except (UploadError, TimeoutError):
                self._cleanup_prewrite_state()
                raise
        if len(backup_frame.payload) != 520:
            raise UploadError("invalid BACKUP_READY payload length")
        token = backup_frame.payload[:8]
        backup = backup_frame.payload[8:]
        if token == b"\x00" * 8:
            raise UploadError("device returned an all-zero session token")
        _atomic_create(backup_path, backup)
        backup_crc = binascii.crc32(backup) & 0xFFFFFFFF
        confirmation = token + struct.pack("<I", backup_crc)
        prefetched_status = None
        confirm_sequence = self._send(CONFIRM_BACKUP, confirmation)
        try:
            ack = self._wait(confirm_sequence, {ACK}, self.timeout)
            if ack.payload != bytes([CONFIRM_BACKUP]):
                raise UploadError("invalid confirmation ACK")
        except TimeoutError as confirm_timeout:
            prefetched_status = self._status()
            if prefetched_status[8:16] != token:
                raise UploadError("status session token changed")
            if prefetched_status[0] == STATE_BACKUP_READY:
                self.request(ABORT, {ACK})
                raise confirm_timeout
            if prefetched_status[0] not in (
                STATE_UPDATING, STATE_COMPLETE, STATE_ERROR
            ):
                raise UploadError(
                    f"ambiguous confirmation state {prefetched_status[0]}"
                ) from confirm_timeout
        except UploadError:
            self.request(ABORT, {ACK})
            raise

        deadline = time.monotonic() + stage_timeout
        while True:
            status = (prefetched_status if prefetched_status is not None
                      else self._status())
            prefetched_status = None
            state = status[0]
            if status[8:16] != token:
                raise UploadError("status session token changed")
            if state == STATE_COMPLETE:
                break
            if state == STATE_ERROR:
                failure = (
                    f"update failed: updater={status[1]} storage={status[2]} "
                    f"image={status[3]}"
                )
                try:
                    reset = self.request(ABORT, {ACK})
                    if reset.payload != bytes([ABORT]):
                        raise UploadError("invalid terminal reset ACK")
                except (UploadError, TimeoutError) as reset_error:
                    raise UploadError(
                        f"{failure}; terminal reset failed: {reset_error}"
                    ) from reset_error
                raise UploadError(failure)
            if state not in (STATE_BACKUP_READY, STATE_UPDATING):
                raise UploadError(f"unexpected update state {state}")
            if time.monotonic() >= deadline:
                raise UploadError("update completion timeout")
            time.sleep(poll_interval)

        abort_ack = self.request(ABORT, {ACK})
        if abort_ack.payload != bytes([ABORT]):
            raise UploadError("invalid terminal reset ACK")
        read_back = self.read_image()
        if read_back != image:
            raise UploadError("active scenario does not match uploaded image")


def _verify_show_backup(bank: bytes, token: bytes) -> None:
    """Reconstruct the only canonical committed bank for this offer."""
    image = bank[:4096]
    try:
        scenario_disassembler.parse_image(image, required_version=2)
    except scenario_disassembler.DisassembleError as exc:
        raise UploadError("invalid backup image") from exc
    generation, digest = struct.unpack_from("<II", token, 11)
    header = struct.pack("<4sBBBBII", b"XBNK", 1, token[8], token[10], 2,
                         generation, generation ^ 0xffffffff)
    header += image[8:10] + image[6:8] + struct.pack("<II", binascii.crc32(image), 0xffffffff)
    header += struct.pack("<I", binascii.crc32(header))
    metadata = (header.ljust(256, b"\xff") + b"DONE").ljust(4096, b"\xff")
    if bank[4096:] != metadata or binascii.crc32(bank) != digest:
        raise UploadError("bank backup identity or integrity mismatch")


def _atomic_create(path: Path, data: bytes) -> None:
    """Create a durable file atomically without replacing an existing backup."""
    path = path.resolve()
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        raise UploadError(f"backup already exists: {path}")
    fd, temporary_name = tempfile.mkstemp(prefix=f".{path.name}.",
                                           dir=path.parent)
    temporary = Path(temporary_name)
    try:
        with os.fdopen(fd, "wb") as output:
            output.write(data)
            output.flush()
            os.fsync(output.fileno())
        if path.exists():
            raise UploadError(f"backup already exists: {path}")
        try:
            os.link(temporary, path)
        except FileExistsError as error:
            raise UploadError(f"backup already exists: {path}") from error
        except OSError as error:
            raise UploadError(
                "cannot atomically publish backup; the destination file "
                "system must support hard links"
            ) from error
        temporary.unlink()
        directory_fd = os.open(path.parent, os.O_RDONLY)
        try:
            os.fsync(directory_fd)
        finally:
            os.close(directory_fd)
    except Exception:
        temporary.unlink(missing_ok=True)
        raise


def _atomic_write(path: Path, data: bytes) -> None:
    """Atomically replace a non-backup output file."""
    path = path.resolve()
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    temporary = Path(name)
    try:
        with os.fdopen(fd, "wb") as output:
            output.write(data)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, path)
    except Exception:
        temporary.unlink(missing_ok=True)
        raise


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="POSIX serial device")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--timeout", type=float, default=5.0)
    subparsers = parser.add_subparsers(dest="command", required=True)
    subparsers.add_parser("info")
    subparsers.add_parser("status")
    subparsers.add_parser("next", help="request one scenario transition")
    subparsers.add_parser("abort")
    read = subparsers.add_parser("read")
    read.add_argument("output", type=Path)
    upload = subparsers.add_parser("upload")
    upload.add_argument("image", type=Path)
    upload.add_argument("--backup", type=Path, required=True)
    upload.add_argument("--pixels", type=int, choices=range(1, 33),
                        help="require this physical pixel count")
    upload.add_argument("--authorize-write", action="store_true",
                        help="authorize scenario storage changes (EEPROM write or NOR slot erase/program)")
    return parser


def main(argv: Iterable[str] | None = None) -> int:
    args = _parser().parse_args(argv)
    if args.command == "upload" and not args.authorize_write:
        print("error: upload requires --authorize-write", file=sys.stderr)
        return 2
    try:
        image = None
        if args.command == "upload":
            image = args.image.read_bytes()
            parsed = scenario_disassembler.parse_image(image, str(args.image), required_version=1)
            if args.pixels is not None and parsed.pixels != args.pixels:
                raise UploadError(
                    f"image requires {parsed.pixels} pixels, expected "
                    f"{args.pixels}"
                )
            if args.backup.exists():
                raise UploadError(f"backup already exists: {args.backup}")
        transport = PosixSerialTransport(args.port, args.baud)
        try:
            client = UploadClient(transport, args.timeout)
            if args.command == "info":
                print(json.dumps(client.get_info(), sort_keys=True))
            elif args.command == "status":
                print(json.dumps(client.get_status(), sort_keys=True))
            elif args.command == "next":
                client.next_scenario()
                print("scenario transition accepted")
            elif args.command == "abort":
                client.abort()
                print("device command state reset to idle")
            elif args.command == "read":
                _atomic_write(args.output, client.read_image())
                print(f"wrote {args.output}")
            else:
                assert image is not None
                client.upload(image, args.backup,
                              expected_pixels=args.pixels)
                print(f"upload verified; backup: {args.backup}")
        finally:
            transport.close()
    except (OSError, UploadError, TimeoutError,
            scenario_disassembler.DisassembleError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
