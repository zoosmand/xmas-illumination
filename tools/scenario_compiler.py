#!/usr/bin/env python3
"""Compile instruction-set v1 sources into a v1 image or a v2 library show."""

from __future__ import annotations

import argparse
import binascii
import hashlib
from dataclasses import dataclass
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
from typing import Iterable, Sequence

CAPACITY = 512  # Legacy v1 image, including the RET6 boot pair.
V2_CAPACITY = 4096
V2_PIXELS = 20
HEADER_SIZE = 16
ENTRY_SIZE = 4
MAX_SCENARIOS = 16
MAX_PIXELS = 32
MAX_LOOP_DEPTH = 4
MAGIC = b"XMAS"
STORAGE_VERSION = 1
V2_STORAGE_VERSION = 2
INSTRUCTION_VERSION = 1
VALID_MARKER = 0xA5
INTEGER_PATTERN = re.compile(r"(?:0[xX][0-9A-Fa-f]+|[0-9]+)\Z", re.ASCII)


class CompileError(ValueError):
    """Deterministic source or image construction error."""


@dataclass(frozen=True)
class InstructionSpec:
    opcode: int
    arguments: tuple[str, ...]


INSTRUCTIONS = {
    "END": InstructionSpec(0x00, ()),
    "CLEAR": InstructionSpec(0x01, ()),
    "FILL": InstructionSpec(0x02, ("u8", "u8", "u8")),
    "SET_PIXEL": InstructionSpec(0x03, ("index", "u8", "u8", "u8")),
    "SHOW": InstructionSpec(0x04, ()),
    "WAIT": InstructionSpec(0x05, ("u16",)),
    "SHIFT": InstructionSpec(0x06, ("direction",)),
    "LOOP": InstructionSpec(0x07, ("u8",)),
    "END_LOOP": InstructionSpec(0x08, ()),
    "BRIGHTNESS": InstructionSpec(0x09, ("u8",)),
}


def _error(source: str, line_number: int, message: str) -> CompileError:
    return CompileError(f"{source}:{line_number}: {message}")


def _parse_integer(token: str, source: str, line_number: int) -> int:
    if INTEGER_PATTERN.fullmatch(token) is None:
        raise _error(source, line_number, f"invalid integer {token!r}")
    return int(token[2:], 16) if token[:2].lower() == "0x" else int(token, 10)


def _encode_argument(kind: str, token: str, pixels: int,
                     source: str, line_number: int) -> bytes:
    value = _parse_integer(token, source, line_number)
    if kind == "u16":
        if value > 0xFFFF:
            raise _error(source, line_number, f"value {value} exceeds 65535")
        return struct.pack("<H", value)
    if value > 0xFF:
        raise _error(source, line_number, f"value {value} exceeds 255")
    if kind == "index" and value >= pixels:
        raise _error(source, line_number,
                     f"pixel index {value} is outside 0..{pixels - 1}")
    if kind == "direction" and value not in (0, 1):
        raise _error(source, line_number, "SHIFT direction must be 0 or 1")
    return bytes((value,))


def compile_scenario(text: str, pixels: int, source: str = "<memory>") -> bytes:
    """Compile one scenario, requiring one final END at loop depth zero."""
    if not 1 <= pixels <= MAX_PIXELS:
        raise CompileError(f"target pixel count must be 1..{MAX_PIXELS}")

    output = bytearray()
    loop_depth = 0
    saw_end = False

    for line_number, raw_line in enumerate(text.splitlines(), 1):
        comment_positions = [position for marker in ("#", ";")
                             if (position := raw_line.find(marker)) >= 0]
        if comment_positions:
            raw_line = raw_line[:min(comment_positions)]
        tokens = raw_line.split()
        if not tokens:
            continue
        if saw_end:
            raise _error(source, line_number, "instruction appears after END")

        mnemonic = tokens[0].upper()
        spec = INSTRUCTIONS.get(mnemonic)
        if spec is None:
            raise _error(source, line_number, f"unknown instruction {tokens[0]!r}")
        arguments = tokens[1:]
        if len(arguments) != len(spec.arguments):
            raise _error(
                source, line_number,
                f"{mnemonic} expects {len(spec.arguments)} argument(s), "
                f"got {len(arguments)}",
            )

        if mnemonic == "END_LOOP":
            if loop_depth == 0:
                raise _error(source, line_number, "END_LOOP has no matching LOOP")
            loop_depth -= 1
        elif mnemonic == "END":
            if loop_depth != 0:
                raise _error(source, line_number, "END occurs inside a LOOP")
            saw_end = True

        output.append(spec.opcode)
        for kind, token in zip(spec.arguments, arguments):
            output.extend(_encode_argument(kind, token, pixels, source, line_number))

        if mnemonic == "LOOP":
            loop_depth += 1
            if loop_depth > MAX_LOOP_DEPTH:
                raise _error(source, line_number,
                             f"loop nesting exceeds {MAX_LOOP_DEPTH}")

    if not saw_end:
        eof_line = text.count("\n") + 1
        raise _error(source, eof_line, "missing final END at end of file")
    return bytes(output)


def build_image(scenarios: Sequence[bytes], pixels: int, *,
                storage_version: int = STORAGE_VERSION) -> bytes:
    """Pack already compiled programs. Never upgrade an oversized v1 implicitly."""
    if storage_version == STORAGE_VERSION:
        capacity, marker = CAPACITY, VALID_MARKER
    elif storage_version == V2_STORAGE_VERSION:
        if pixels != V2_PIXELS:
            raise CompileError(f"v2 requires exactly {V2_PIXELS} pixels")
        capacity, marker = V2_CAPACITY, 0  # Reserved; commit is external.
    else:
        raise CompileError(f"unsupported storage version {storage_version}")
    if not 1 <= len(scenarios) <= MAX_SCENARIOS:
        raise CompileError(f"scenario count must be 1..{MAX_SCENARIOS}")
    if not 1 <= pixels <= MAX_PIXELS:
        raise CompileError(f"target pixel count must be 1..{MAX_PIXELS}")

    directory_end = HEADER_SIZE + len(scenarios) * ENTRY_SIZE
    # Check before packing any u16, including for very large source files.
    image_length = directory_end + sum(map(len, scenarios))
    if image_length > capacity:
        raise CompileError(
            f"image requires {image_length} bytes, exceeds {capacity} by "
            f"{image_length - capacity}"
        )
    offset = directory_end
    directory = bytearray()
    for index, scenario in enumerate(scenarios):
        if not scenario:
            raise CompileError(f"scenario {index} is empty")
        directory.extend(struct.pack("<HH", offset, len(scenario)))
        offset += len(scenario)

    header_without_crc = bytearray(MAGIC)
    header_without_crc.extend((storage_version, INSTRUCTION_VERSION,
                               len(scenarios), pixels))
    header_without_crc.extend(struct.pack("<H", image_length))
    header_without_crc.extend((ENTRY_SIZE, marker))
    body = bytes(directory) + b"".join(scenarios)
    crc = binascii.crc32(bytes(header_without_crc) + body) & 0xFFFFFFFF
    image = bytes(header_without_crc) + struct.pack("<I", crc) + body
    return image.ljust(capacity, b"\xff")


def compile_files(paths: Sequence[Path], pixels: int, *,
                  storage_version: int = STORAGE_VERSION) -> tuple[bytes, list[int]]:
    scenarios = [compile_scenario(path.read_text(encoding="utf-8-sig"), pixels,
                                  str(path)) for path in paths]
    image = build_image(scenarios, pixels, storage_version=storage_version)
    return image, [len(scenario) for scenario in scenarios]


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scenarios", nargs="+", type=Path,
                        help="scenario source files in directory order")
    parser.add_argument("--pixels", required=True, type=int,
                        help="target physical pixel count (20 for RET6, 16 for v0.0.1)")
    versions = {"v1": STORAGE_VERSION, "v2": V2_STORAGE_VERSION}
    parser.add_argument("--format", choices=versions, default="v1",
                        help="v1: 512 bytes (default); v2: offline 4096-byte, 20-pixel show")
    parser.add_argument("-o", "--output", required=True, type=Path,
                        help="output image")
    args = parser.parse_args(list(argv) if argv is not None else None)

    temporary_name: str | None = None
    try:
        image, sizes = compile_files(args.scenarios, args.pixels,
                                     storage_version=versions[args.format])
        with tempfile.NamedTemporaryFile(
            mode="wb", dir=args.output.parent, prefix=args.output.name + ".",
            delete=False,
        ) as temporary:
            temporary.write(image)
            temporary_name = temporary.name
        current_umask = os.umask(0)
        os.umask(current_umask)
        os.chmod(temporary_name, 0o666 & ~current_umask)
        Path(temporary_name).replace(args.output)
    except (CompileError, OSError) as exc:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        print(f"error: {exc}", file=sys.stderr)
        return 1

    used = int.from_bytes(image[8:10], "little")
    for index, (path, size) in enumerate(zip(args.scenarios, sizes)):
        print(f"scenario {index}: {path}: {size} bytes")
    print(f"image: {used}/{len(image)} bytes used, {len(image) - used} bytes free")
    print(f"sha256: {hashlib.sha256(image).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
