#!/usr/bin/env python3
"""Validate and disassemble a v1 scenario image or v2 library show."""

from __future__ import annotations

import argparse
import binascii
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
from typing import Iterable, Sequence

import scenario_compiler as compiler


class DisassembleError(ValueError):
    """Deterministic image or bytecode validation error."""


@dataclass(frozen=True)
class Scenario:
    """Validated scenario bytes and canonical source."""

    index: int
    offset: int
    bytecode: bytes
    source: str


@dataclass(frozen=True)
class Image:
    """Validated image and its actual storage format."""

    storage_version: int
    capacity: int

    pixels: int
    image_length: int
    stored_crc32: int
    scenarios: tuple[Scenario, ...]
    sha256: str


OPCODES = {spec.opcode: (mnemonic, spec)
           for mnemonic, spec in compiler.INSTRUCTIONS.items()}


def _image_error(source: str, message: str) -> DisassembleError:
    return DisassembleError(f"{source}: {message}")


def _scenario_error(source: str, index: int, relative_offset: int,
                    message: str) -> DisassembleError:
    return DisassembleError(
        f"{source}: scenario {index} byte 0x{relative_offset:04X}: {message}"
    )


def _decode_scenario(bytecode: bytes, pixels: int, index: int,
                     source: str) -> str:
    lines: list[str] = []
    position = 0
    loop_depth = 0

    while position < len(bytecode):
        instruction_offset = position
        opcode = bytecode[position]
        position += 1
        decoded = OPCODES.get(opcode)
        if decoded is None:
            raise _scenario_error(source, index, instruction_offset,
                                  f"unknown opcode 0x{opcode:02X}")
        mnemonic, spec = decoded
        argument_size = sum(2 if kind == "u16" else 1
                            for kind in spec.arguments)
        if position + argument_size > len(bytecode):
            raise _scenario_error(source, index, instruction_offset,
                                  f"truncated {mnemonic} instruction")

        arguments: list[int] = []
        for kind in spec.arguments:
            if kind == "u16":
                value = struct.unpack_from("<H", bytecode, position)[0]
                position += 2
            else:
                value = bytecode[position]
                position += 1
            if kind == "index" and value >= pixels:
                raise _scenario_error(
                    source, index, instruction_offset,
                    f"pixel index {value} is outside 0..{pixels - 1}",
                )
            if kind == "direction" and value not in (0, 1):
                raise _scenario_error(source, index, instruction_offset,
                                      "SHIFT direction must be 0 or 1")
            arguments.append(value)

        if mnemonic == "END_LOOP":
            if loop_depth == 0:
                raise _scenario_error(source, index, instruction_offset,
                                      "END_LOOP has no matching LOOP")
            loop_depth -= 1
        elif mnemonic == "END":
            if loop_depth != 0:
                raise _scenario_error(source, index, instruction_offset,
                                      "END occurs inside a LOOP")
            if position != len(bytecode):
                raise _scenario_error(source, index, instruction_offset,
                                      "END is not the final byte")

        text = mnemonic
        if arguments:
            text += " " + " ".join(str(value) for value in arguments)
        lines.append("    " * loop_depth + text)

        if mnemonic == "LOOP":
            loop_depth += 1
            if loop_depth > compiler.MAX_LOOP_DEPTH:
                raise _scenario_error(
                    source, index, instruction_offset,
                    f"loop nesting exceeds {compiler.MAX_LOOP_DEPTH}",
                )
        if mnemonic == "END":
            break

    if not lines or lines[-1] != "END":
        raise _scenario_error(source, index, len(bytecode),
                              "scenario is missing final END")
    return "\n".join(lines) + "\n"


def parse_image(data: bytes, source: str = "<memory>", *,
                required_version: int | None = None) -> Image:
    """Require both exact file size and matching version; never retry another format."""
    capacity = len(data)
    if capacity == compiler.CAPACITY:
        version = compiler.STORAGE_VERSION
    elif capacity == compiler.V2_CAPACITY:
        version = compiler.V2_STORAGE_VERSION
    else:
        raise _image_error(source, f"file size is {capacity} bytes; expected "
                           f"{compiler.CAPACITY} or {compiler.V2_CAPACITY}")
    if data[0:4] != compiler.MAGIC:
        raise _image_error(source, "invalid magic; expected XMAS")
    if data[4] != version:
        raise _image_error(source, f"unsupported storage version {data[4]} for {capacity} bytes")
    if required_version is not None and version != required_version:
        raise _image_error(source, f"storage v{version} not supported here; requires v{required_version}")
    if data[5] != compiler.INSTRUCTION_VERSION:
        raise _image_error(source, f"unsupported instruction version {data[5]}")

    scenario_count = data[6]
    pixels = data[7]
    image_length = struct.unpack_from("<H", data, 8)[0]
    entry_size = data[10]
    marker = data[11]
    stored_crc = struct.unpack_from("<I", data, 12)[0]

    if not 1 <= scenario_count <= compiler.MAX_SCENARIOS:
        raise _image_error(source, f"scenario count {scenario_count} is outside 1..16")
    if not 1 <= pixels <= compiler.MAX_PIXELS:
        raise _image_error(source, f"pixel count {pixels} is outside 1..32")
    if entry_size != compiler.ENTRY_SIZE:
        raise _image_error(source, f"directory entry size {entry_size} is not 4")
    if version == compiler.V2_STORAGE_VERSION:
        if pixels != compiler.V2_PIXELS:
            raise _image_error(source, f"v2 requires exactly {compiler.V2_PIXELS} pixels")
        if marker != 0:
            raise _image_error(source, "v2 reserved byte must be zero")
    elif marker != compiler.VALID_MARKER:
        raise _image_error(source, f"invalid completion marker 0x{marker:02X}")

    directory_end = compiler.HEADER_SIZE + scenario_count * compiler.ENTRY_SIZE
    if image_length < directory_end + scenario_count:
        raise _image_error(source, "image length is below the minimum packed size")
    if image_length > capacity:
        raise _image_error(source, f"image length {image_length} exceeds {capacity}")
    if version == compiler.V2_STORAGE_VERSION and any(b != 0xFF for b in data[image_length:]):
        raise _image_error(source, "v2 padding must be erased (0xFF)")

    calculated_crc = binascii.crc32(data[0:12] + data[16:image_length]) & 0xFFFFFFFF
    if calculated_crc != stored_crc:
        raise _image_error(
            source,
            f"CRC mismatch: stored 0x{stored_crc:08X}, "
            f"calculated 0x{calculated_crc:08X}",
        )

    scenarios: list[Scenario] = []
    expected_offset = directory_end
    for index in range(scenario_count):
        entry = compiler.HEADER_SIZE + index * compiler.ENTRY_SIZE
        offset, length = struct.unpack_from("<HH", data, entry)
        if length == 0:
            raise _image_error(source, f"scenario {index} has zero length")
        if offset != expected_offset:
            raise _image_error(
                source,
                f"scenario {index} offset {offset} does not match packed "
                f"offset {expected_offset}",
            )
        end = offset + length
        if end > image_length:
            raise _image_error(source, f"scenario {index} extends beyond image length")
        if index == scenario_count - 1 and end != image_length:
            raise _image_error(source, "final scenario does not end at image length")
        bytecode = data[offset:end]
        scenario_source = _decode_scenario(bytecode, pixels, index, source)
        scenarios.append(Scenario(index, offset, bytecode, scenario_source))
        expected_offset = end

    return Image(
        storage_version=version,
        capacity=capacity,
        pixels=pixels,
        image_length=image_length,
        stored_crc32=stored_crc,
        scenarios=tuple(scenarios),
        sha256=hashlib.sha256(data).hexdigest(),
    )


def _manifest(image: Image, input_name: str) -> dict[str, object]:
    return {
        "format": "xmas-scenario-image",
        "storageVersion": image.storage_version,
        "instructionVersion": compiler.INSTRUCTION_VERSION,
        "pixelCount": image.pixels,
        "scenarioCount": len(image.scenarios),
        "imageLength": image.image_length,
        "capacity": image.capacity,
        "crc32": f"0x{image.stored_crc32:08X}",
        "sha256": image.sha256,
        "input": input_name,
        "scenarios": [
            {
                "index": scenario.index,
                "file": f"scenario-{scenario.index:02d}.asm",
                "offset": scenario.offset,
                "length": len(scenario.bytecode),
                "sha256": hashlib.sha256(scenario.bytecode).hexdigest(),
            }
            for scenario in image.scenarios
        ],
    }


def write_directory(image: Image, output: Path, input_name: str) -> None:
    """Publish canonical sources and a manifest into a new directory."""
    if output.exists():
        raise DisassembleError(f"output path already exists: {output}")
    parent = output.parent
    temporary = Path(tempfile.mkdtemp(prefix=output.name + ".", dir=parent))
    try:
        for scenario in image.scenarios:
            (temporary / f"scenario-{scenario.index:02d}.asm").write_text(
                scenario.source, encoding="utf-8", newline="\n"
            )
        manifest = json.dumps(
            _manifest(image, input_name), indent=2, sort_keys=True
        ) + "\n"
        (temporary / "manifest.json").write_text(
            manifest, encoding="utf-8", newline="\n"
        )
        temporary.replace(output)
    except (OSError, ValueError):
        shutil.rmtree(temporary, ignore_errors=True)
        raise


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="512-byte v1 or 4096-byte v2 image")
    output = parser.add_mutually_exclusive_group(required=True)
    output.add_argument("-o", "--output", type=Path,
                        help="new directory for sources and manifest")
    output.add_argument("--scenario", type=int,
                        help="print one zero-based scenario to stdout")
    args = parser.parse_args(list(argv) if argv is not None else None)

    try:
        data = args.image.read_bytes()
        image = parse_image(data, str(args.image))
        if args.scenario is not None:
            if not 0 <= args.scenario < len(image.scenarios):
                raise DisassembleError(
                    f"scenario index {args.scenario} is outside "
                    f"0..{len(image.scenarios) - 1}"
                )
            sys.stdout.write(image.scenarios[args.scenario].source)
        else:
            write_directory(image, args.output, args.image.name)
            print(
                f"disassembled {len(image.scenarios)} scenario(s), "
                f"{image.image_length}/{image.capacity} bytes used, "
                f"pixel count {image.pixels}"
            )
    except (DisassembleError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
