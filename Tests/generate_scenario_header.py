#!/usr/bin/env python3
"""Generate a C byte array from one scenario source for host VM tests."""

from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import scenario_compiler  # noqa: E402


def main() -> int:
    if len(sys.argv) != 4:
        raise SystemExit("usage: generate_scenario_header.py SOURCE SYMBOL OUTPUT")
    source_path = Path(sys.argv[1])
    symbol = sys.argv[2]
    output_path = Path(sys.argv[3])
    bytecode = scenario_compiler.compile_scenario(
        source_path.read_text(encoding="utf-8"), 16, str(source_path)
    )
    rows = []
    for offset in range(0, len(bytecode), 12):
        rows.append("    " + ", ".join(
            f"0x{value:02X}U" for value in bytecode[offset:offset + 12]
        ) + ",")
    text = (
        "/* Generated for host tests; do not edit. */\n"
        "#include <stdint.h>\n"
        f"static const uint8_t {symbol}[] = {{\n"
        + "\n".join(rows)
        + "\n};\n"
    )
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(text, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
