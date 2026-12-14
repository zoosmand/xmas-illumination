"""Experimental simulator client, deliberately not a serial CLI."""

from dataclasses import dataclass
import hashlib
from pathlib import Path
import secrets
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import scenario_uploader as u  # noqa: E402

BEGIN, READ, CONFIRM = 0x70, 0x71, 0x72
READY, PAGE = 0xF0, 0xF1


@dataclass(frozen=True)
class Backup:
    """One exported raw sector; identity is the session token and ASCII slot."""

    identity: bytes
    path: Path
    sha256: str


def export(client: u.UploadClient, target: bytes, path: Path) -> Backup:
    """Export only. Never confirm or overwrite a previous backup."""
    if target not in (b'A', b'B') or client.get_status()['state'] != u.STATE_IDLE:
        raise u.UploadError('expected an explicit slot and idle simulator')
    identity = client.request(BEGIN, {READY}, secrets.token_bytes(8) + target).payload
    if len(identity) != 9 or identity[8:] != target or identity[:8] == bytes(8):
        raise u.UploadError('unexpected recovery session')
    data = bytearray()
    for index in range(16):
        key = identity + bytes([index])
        page = client.request(READ, {PAGE}, key).payload
        if len(page) != 266 or not page.startswith(key):
            raise u.UploadError('unexpected sector page')
        data.extend(page[10:])
    u._atomic_create(path, bytes(data))
    if path.read_bytes() != data:
        raise u.UploadError('durable backup mismatch')
    return Backup(identity, path, hashlib.sha256(data).hexdigest())


def confirm(client: u.UploadClient, backup: Backup, *, erase_slot: bytes,
            expected_sha256: str) -> None:
    """Confirm once after independent review. An uncertain ACK must not be retried."""
    data = backup.path.read_bytes()
    if (erase_slot not in (b'A', b'B') or backup.identity[8:] != erase_slot
            or len(data) != 4096 or hashlib.sha256(data).hexdigest() != backup.sha256
            or backup.sha256 != expected_sha256):
        raise u.UploadError('slot or backup mismatch')
    status = client.get_status()
    if (status['state'] != u.STATE_BACKUP_READY
            or status['session_token'] != backup.identity[:8].hex()):
        raise u.UploadError('recovery session no longer ready')
    payload = backup.identity + struct.pack('<I', zlib.crc32(data))
    ack = client.request(CONFIRM, {u.ACK}, payload)
    if ack.payload != bytes([CONFIRM]):
        raise u.UploadError('uncertain recovery confirmation; do not retry')
