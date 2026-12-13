#!/usr/bin/env python3
"""Update only the guarded display-module size for the pinned PinePhone script."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build_pinephone_uboot_bundle import legacy_script

SOURCE_SHA = "c18419078bbf82e06959f311f4d10bdde60c13031d4160b7e0047b25b0a51821"
OLD_CHECK = 'if test "${filesize}" != "1a80"; then echo Wrong size display;'
NEW_CHECK = 'if test "${filesize}" != "206c"; then echo Wrong size display;'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def build(source, out):
    blob = source.read_bytes()
    if len(blob) != 2470 or sha(blob) != SOURCE_SHA:
        raise ValueError("source is not the pinned guarded script")
    header = bytearray(blob[:64])
    header_crc = struct.unpack_from(">I", header, 4)[0]
    struct.pack_into(">I", header, 4, 0)
    if (zlib.crc32(header) != header_crc or
            zlib.crc32(blob[64:]) != struct.unpack_from(">I", blob, 24)[0]):
        raise ValueError("source U-Boot CRC mismatch")
    length, reserved = struct.unpack_from(">II", blob, 64)
    if reserved != 0 or length != len(blob) - 72:
        raise ValueError("source script length mismatch")
    command = blob[72:].decode("ascii")
    if command.count(OLD_CHECK) != 1 or NEW_CHECK in command:
        raise ValueError("expected display guard is absent or duplicated")
    changed = command.replace(OLD_CHECK, NEW_CHECK, 1)
    if len(changed) != len(command):
        raise ValueError("script changed size")
    image = legacy_script(changed)
    if len(image) != len(blob) or image[72:] != changed.encode("ascii"):
        raise ValueError("legacy script encoding differs")
    out = out.resolve()
    if not out.is_relative_to((ROOT / "work").resolve()) or out.exists():
        raise ValueError("output must be a fresh directory under work/")
    out.mkdir(parents=True)
    (out / "native.guarded.scr").write_bytes(image)
    (out / "native.guarded.cmd").write_text(changed)
    report = {
        "source_sha256": SOURCE_SHA,
        "output_sha256": sha(image),
        "source_bytes": len(blob),
        "output_bytes": len(image),
        "changed_size_hex": ["1a80", "206c"],
        "changed_display_size_bytes": [6784, 8300],
        "command_body_changed_only_at_guard": True,
    }
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.source, args.out), indent=2))


if __name__ == "__main__":
    main()
