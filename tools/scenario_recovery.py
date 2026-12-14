#!/usr/bin/env python3
"""Inspect or explicitly discard an interrupted final NOR commit on RET6."""

import argparse

from dataclasses import dataclass
import hashlib
import json
import re
from pathlib import Path
import secrets
import struct
import sys
import time
import zlib

import scenario_uploader as u

CAP_NOR_REPAIR = 0x04

BEGIN, READ, CONFIRM = 0x70, 0x71, 0x72
READY, PAGE = 0xF0, 0xF1


@dataclass(frozen=True)
class Backup:
    """One exported raw sector; identity is the session token and ASCII slot."""

    identity: bytes
    path: Path
    sha256: str
    retained: bytes


def export(client: u.UploadClient, target: bytes, path: Path) -> Backup:
    """Export only. Never confirm or overwrite a previous backup."""
    info = client.get_info()
    if (info['version'] != u.VERSION or not info['flags'] & CAP_NOR_REPAIR
            or info['max_payload'] != u.MAX_PAYLOAD or info['image_size'] != 512):
        raise u.UploadError('device does not currently support NOR recovery')
    if target not in (b'A', b'B') or client.get_status()['state'] != u.STATE_IDLE:
        raise u.UploadError('expected an explicit slot and idle updater')
    if path.exists() or path.is_symlink():
        raise u.UploadError(f'backup already exists: {path}')
    retained = client.read_image()
    nonce = secrets.token_bytes(8)
    if not any(nonce):
        raise u.UploadError('invalid recovery nonce')
    identity = client.request(BEGIN, {READY}, nonce + target, timeout=20).payload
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
    return Backup(identity, path, hashlib.sha256(data).hexdigest(), retained)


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


def verify(client: u.UploadClient, backup: Backup) -> None:
    """Wait for this transaction only, then clear COMPLETE and compare the retained image."""
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        status = client.get_status()
        if status['session_token'] != backup.identity[:8].hex():
            raise u.UploadError('recovery session changed')
        if status['state'] == u.STATE_COMPLETE:
            client.abort()
            if client.read_image() != backup.retained:
                raise u.UploadError('retained image mismatch')
            return
        if status['state'] != u.STATE_UPDATING:
            raise u.UploadError(f'unexpected recovery status: {status}')
        time.sleep(0.05)
    raise u.UploadError('recovery completion timeout')


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument('--port', required=True)
    commands = parser.add_subparsers(dest='command', required=True)
    inspect = commands.add_parser('inspect', allow_abbrev=False)
    recover = commands.add_parser('recover', allow_abbrev=False)
    for command in (inspect, recover):
        command.add_argument('--slot', choices=('A', 'B'), required=True,
                             help='inactive sector to export, never the active slot')
        command.add_argument('--backup', required=True, type=Path,
                             help='new file for the exact 4096-byte sector')
    recover.add_argument('--expected-sha256', required=True,
                         help='independently verified inactive sector digest')
    recover.add_argument('--authorize-erase', required=True, action='store_true',
                         help='authorize erasing only the named inactive sector')
    args = parser.parse_args(argv)
    if args.command == 'recover' and not re.fullmatch('[0-9a-fA-F]{64}', args.expected_sha256):
        parser.error('expected a 64-digit SHA-256 digest')
    target = args.slot.encode('ascii')
    try:
        transport = u.PosixSerialTransport(args.port, 115200)
        try:
            client = u.UploadClient(transport)
            backup = export(client, target, args.backup)
            print(json.dumps({'slot': args.slot, 'backup': str(backup.path),
                              'sha256': backup.sha256,
                              'active_sha256': hashlib.sha256(backup.retained).hexdigest()}),
                  flush=True)
            if args.command == 'inspect':
                client.abort()
                return 0
            if backup.sha256 != args.expected_sha256.lower():
                client.abort()
                raise u.UploadError('sector digest mismatch; no confirmation sent')
            try:
                confirm(client, backup, erase_slot=target,
                        expected_sha256=args.expected_sha256.lower())
                verify(client, backup)
            except (OSError, u.UploadError, TimeoutError) as error:
                raise u.UploadError(f'{error}; inspect status and media, do not retry') from error
            print('recovery complete; retained image verified')
            return 0
        finally:
            transport.close()
    except (OSError, u.UploadError, TimeoutError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
