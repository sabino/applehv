#!/usr/bin/env python3
"""Keep the pinned recovery selector's script size while loading the boot logo.

The logo itself stays in the private work area and on the owner's boot volume.
This builder changes no device and refuses a changed source script or asset.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zlib

from build_pinephone_uboot_bundle import legacy_script


ROOT = Path(__file__).resolve().parents[1]
SCRIPT_SHA = "e17b29e6154620e01222ea035df82941e30a468ff26d7e28b0545d1e5667e7e5"
LOGO_SHA = "3f4c7dffe1f3e713c9648aaee55c9d4b00d2fdc38dbc803a92e48eb3b887fb31"
SCRIPT_BYTES = 2470
BODY_BYTES = SCRIPT_BYTES - 72
LOGO_BYTES = 0x96000
LOGO_LOAD = (
    'fatload mmc 1:3 0x57f00000 /native/applelogo-xrgb8888.bin 0x96000 '
    '&& test "${filesize}" = "96000" || exit 1\n'
)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def command_from_script(blob):
    if len(blob) != SCRIPT_BYTES:
        raise ValueError("guarded script has wrong selector size")
    header = bytearray(blob[:64])
    stored_crc = struct.unpack_from(">I", header, 4)[0]
    struct.pack_into(">I", header, 4, 0)
    if (zlib.crc32(header) != stored_crc or
            zlib.crc32(blob[64:]) != struct.unpack_from(">I", blob, 24)[0]):
        raise ValueError("guarded script CRC mismatch")
    body_len, reserved = struct.unpack_from(">II", blob, 64)
    if body_len != BODY_BYTES or reserved:
        raise ValueError("guarded script body length mismatch")
    return blob[72:].decode("ascii")


def transform_command(command, display_bytes=0x206c):
    if (not command.startswith("echo AppleHV XNU\n# ANX\n") or
            command.count("setenv bootargs\n") != 1 or
            command.count("booti 0x40080000 - 0x4fa00000\n") != 1 or
            "applelogo-xrgb8888.bin" in command):
        raise ValueError("source script layout is not the pinned layout")
    result = command.replace("echo AppleHV XNU\n# ANX\n", "", 1)
    result = "setenv stdout serial\nsetenv stderr serial\n" + result
    # Keep diagnostics on UART while recovering space in the 2,470-byte
    # selector image. Every original size and load check stays intact.
    result, count = re.subn(
        r"echo (Wrong size|Cannot load) ([-a-zA-Z ]+); exit 1",
        lambda match: "echo %s:%s; exit 1" % (
            "size" if match.group(1) == "Wrong size" else "load",
            match.group(2).replace(" ", "-")), result)
    if count != 20:
        raise ValueError("expected 20 guarded-load diagnostics")
    if display_bytes != 0x206c:
        if not 0 < display_bytes <= 0xffff:
            raise ValueError("display size is outside the guarded load")
        old = 'if test "${filesize}" != "206c"; then echo size:display;'
        new = f'if test "${{filesize}}" != "{display_bytes:04x}"; then echo size:display;'
        if result.count(old) != 1:
            raise ValueError("pinned display-size guard is absent")
        result = result.replace(old, new, 1)
    result = result.replace("setenv bootargs\n", LOGO_LOAD + "setenv bootargs\n", 1)
    if len(result.encode("ascii")) > BODY_BYTES:
        raise ValueError("logo load exceeds selector's fixed script size")
    padding = BODY_BYTES - len(result.encode("ascii"))
    result = result.replace("booti 0x40080000", " " * padding + "booti 0x40080000", 1)
    return result


def build(source, logo, out, display_bytes=0x206c):
    source = Path(source)
    logo = Path(logo)
    out = Path(out).resolve()
    if not out.is_relative_to((ROOT / "work").resolve()) or out.exists():
        raise ValueError("output must be a new directory under work/")
    source_blob = source.read_bytes()
    logo_blob = logo.read_bytes()
    if sha(source_blob) != SCRIPT_SHA:
        raise ValueError("source script hash is not the pinned physical bundle")
    if len(logo_blob) != LOGO_BYTES or sha(logo_blob) != LOGO_SHA:
        raise ValueError("private logo size or hash differs")
    command = transform_command(command_from_script(source_blob), display_bytes)
    result = legacy_script(command)
    if len(result) != SCRIPT_BYTES or command_from_script(result) != command:
        raise ValueError("new script failed selector/CRC roundtrip")
    out.mkdir(parents=True)
    (out / "native.guarded.cmd").write_text(command)
    (out / "native.guarded.scr").write_bytes(result)
    report = {
        "source_sha256": SCRIPT_SHA,
        "output_sha256": sha(result),
        "logo_sha256": LOGO_SHA,
        "logo_bytes": LOGO_BYTES,
        "script_bytes": SCRIPT_BYTES,
        "display_bytes": display_bytes,
        "serial_only_after_script_entry": True,
        "load_and_size_guards_preserved": True,
        "device_written": False,
    }
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--logo", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--display-bytes", type=lambda value: int(value, 0),
                        default=0x206c)
    args = parser.parse_args()
    print(json.dumps(build(args.source, args.logo, args.out,
                           args.display_bytes), indent=2))
