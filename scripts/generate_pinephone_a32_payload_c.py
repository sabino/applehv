#!/usr/bin/env python3
"""Embed an original A32 diagnostic blob in an isolated NuttX build.

The binary comes from build_pinephone_a32_display_handoff.py.  This tool
never edits the input or overwrites an existing generated C file.
"""

import argparse
import hashlib
from pathlib import Path


def render(blob: bytes, sha256: str) -> str:
    if not blob or len(blob) > 0x10000:
        raise ValueError("payload must have 1..65536 bytes")
    rows = ["  " + ", ".join(f"0x{b:02x}" for b in blob[i:i + 16]) + ","
            for i in range(0, len(blob), 16)]
    return (
        "/* SPDX-License-Identifier: MIT\n"
        " * Generated from the original A32 display handoff payload.\n"
        f" * SHA256 {sha256}\n"
        " */\n#include <stdint.h>\n"
        "const uint8_t ahv_a32_payload[] = {\n"
        + "\n".join(rows)
        + "\n};\n"
        f"const uint32_t ahv_a32_payload_bytes = {len(blob)}u;\n"
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--sha256", required=True,
                        help="expected immutable payload SHA-256")
    args = parser.parse_args()
    blob = args.input.read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    if digest != args.sha256.lower():
        parser.error(f"input SHA-256 mismatch: {digest}")
    try:
        source = render(blob, digest)
    except ValueError as error:
        parser.error(str(error))
    with args.output.open("x", encoding="ascii") as out:
        out.write(source)
    print(f"generated {args.output}: {len(blob)} bytes, SHA-256 {digest}")


if __name__ == "__main__":
    main()
