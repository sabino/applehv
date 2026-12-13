#!/usr/bin/env python3
"""Build an SD recovery selector and guarded eMMC boot script from local inputs.

The generated selector boots the original Jumpdrive command by default. A one
byte AHVONCE.BIN trigger is consumed and read back before a native attempt.
This builder only writes regular files in a new output directory.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build_pinephone_uboot_bundle import legacy_script  # noqa: E402

MARKER_ADDRESS = 0x4F900000
SCRIPT_ADDRESS = 0x4F800000
MARKER_PATH = "/AHVONCE.BIN"
GUARDED_PATH = "/native/native.guarded.scr"
JUMPDRIVE_SHA256 = "43fdd0bf6a85ceecbf18ad1c2904e0168d87a47d3e0114adc06714a0e1ff30b6"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def command_from_legacy(blob):
    if len(blob) < 73 or struct.unpack_from(">I", blob)[0] != 0x27051956:
        raise ValueError("Not a U-Boot legacy script")
    header = bytearray(blob[:64])
    header_crc = struct.unpack_from(">I", header, 4)[0]
    struct.pack_into(">I", header, 4, 0)
    length = struct.unpack_from(">I", blob, 12)[0]
    if (zlib.crc32(header) != header_crc or length != len(blob) - 64 or
            zlib.crc32(blob[64:]) != struct.unpack_from(">I", blob, 24)[0] or
            blob[28:32] != bytes((5, 2, 6, 0))):
        raise ValueError("Invalid U-Boot script header or checksum")
    command_bytes, zero = struct.unpack_from(">II", blob, 64)
    if command_bytes != len(blob) - 72 or zero != 0:
        raise ValueError("Invalid U-Boot script payload length")
    command = blob[72:].decode("ascii")
    if not command.endswith("\n"):
        raise ValueError("U-Boot script has no terminal newline")
    return command


def guarded_command(native_command):
    lines = native_command.splitlines()
    if len(lines) < 2 or not lines[-1].startswith("booti "):
        raise ValueError("Native command must end with booti")
    lines[-1:-1] = [
        "echo AppleHV watchdog: 16 second recovery window",
        "mw.l 0x01c20cb4 0x1",
        "mw.l 0x01c20cb8 0xb1",
        "mw.l 0x01c20cb0 0x14af",
    ]
    return "\n".join(lines) + "\n"


def selector_command(jumpdrive_command, guarded_size, m68_guarded_size=None):
    if not 0 < guarded_size < 0x10000:
        raise ValueError("Guarded script size is invalid")
    if m68_guarded_size is not None and not 0 < m68_guarded_size < 0x10000:
        raise ValueError("M68AP guarded script size is invalid")
    before = [
        "echo AppleHV SD recovery selector",
        "setenv ahv_mode recovery",
        f"if fatload mmc 0:1 0x{MARKER_ADDRESS:x} {MARKER_PATH} 1; then",
        '  if test "${filesize}" = "1"; then',
        f"    if itest.b *0x{MARKER_ADDRESS:x} == 0x54; then setenv ahv_mode test; fi",
        f"    if itest.b *0x{MARKER_ADDRESS:x} == 0x4e; then setenv ahv_mode native; fi",
        "  fi",
        "fi",
        'if test "${ahv_mode}" = "test" || test "${ahv_mode}" = "native"; then',
        f"  mw.b 0x{MARKER_ADDRESS:x} 0x44 1",
        f"  if fatwrite mmc 0:1 0x{MARKER_ADDRESS:x} {MARKER_PATH} 1; then",
        f"    if fatload mmc 0:1 0x{MARKER_ADDRESS:x} {MARKER_PATH} 1; then",
        f"      if itest.b *0x{MARKER_ADDRESS:x} == 0x44; then",
        "        echo AppleHV one-shot trigger consumed",
        '        if test "${ahv_mode}" = "native"; then',
        f"          if fatload mmc 1:3 0x{SCRIPT_ADDRESS:x} {GUARDED_PATH}; then",
        f'            if test "${{filesize}}" = "{guarded_size:x}"; then',
        "              setenv devtype mmc",
        "              setenv devnum 1",
        "              setenv distro_bootpart 3",
        f"              source 0x{SCRIPT_ADDRESS:x}",
        "              mw.l 0x01c20cb8 0x0",
        "            fi",
        "          fi",
        "        fi",
        "      fi",
        "    fi",
        "  fi",
        "fi",
        "echo AppleHV starting Jumpdrive",
        "setenv devtype mmc",
        "setenv devnum 0",
        "setenv distro_bootpart 1",
    ]
    if m68_guarded_size is not None:
        # Keep the existing N45 command byte-identical when this opt-in is absent.
        marker = f'    if itest.b *0x{MARKER_ADDRESS:x} == 0x4e; then setenv ahv_mode native; fi'
        index = before.index(marker) + 1
        before.insert(index,
            f'    if itest.b *0x{MARKER_ADDRESS:x} == 0x4d; then setenv ahv_mode m68ap; fi')
        index = next(i for i, line in enumerate(before)
                     if line.startswith('if test "${ahv_mode}" = "test"'))
        before[index] = before[index].replace('; then', ' || test "${ahv_mode}" = "m68ap"; then')
        index = before.index('        if test "${ahv_mode}" = "native"; then')
        before[index:index] = [
            '        setenv ahv_script /native/native.guarded.scr',
            f'        setenv ahv_script_size {guarded_size:x}',
            '        if test "${ahv_mode}" = "m68ap"; then',
            '          setenv ahv_script /profiles/m68ap/native.guarded.scr',
            f'          setenv ahv_script_size {m68_guarded_size:x}',
            '        fi',
        ]
        index += 6
        before[index] = '        if test "${ahv_mode}" = "native" || test "${ahv_mode}" = "m68ap"; then'
        before[index+1] = f'          if fatload mmc 1:3 0x{SCRIPT_ADDRESS:x} ${{ahv_script}}; then'
        before[index+2] = '            if test "${filesize}" = "${ahv_script_size}"; then'
    return "\n".join(before) + "\n" + jumpdrive_command


def build(jumpdrive_script, native_command, output, m68_guarded_script=None):
    jumpdrive_script = Path(jumpdrive_script).read_bytes()
    if sha(jumpdrive_script) != JUMPDRIVE_SHA256:
        raise ValueError("Jumpdrive script differs from reviewed original")
    recovery = command_from_legacy(jumpdrive_script)
    native = Path(native_command).read_text(encoding="ascii")
    guarded = guarded_command(native)
    guarded_blob = legacy_script(guarded)
    m68_blob = None
    if m68_guarded_script is not None:
        m68_blob = Path(m68_guarded_script).read_bytes()
        command_from_legacy(m68_blob)
    selector = selector_command(recovery, len(guarded_blob),
                                len(m68_blob) if m68_blob is not None else None)
    selector_blob = legacy_script(selector)
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    (output / "boot.jumpdrive.scr").write_bytes(jumpdrive_script)
    (output / "boot.selector.cmd").write_text(selector, encoding="ascii")
    (output / "boot.selector.scr").write_bytes(selector_blob)
    (output / "native.guarded.cmd").write_text(guarded, encoding="ascii")
    (output / "native.guarded.scr").write_bytes(guarded_blob)
    (output / "AHVONCE.BIN").write_bytes(b"D")
    if m68_blob is not None:
        (output / "m68ap.guarded.scr").write_bytes(m68_blob)
    report = {"schema_version": 1,
              "jumpdrive_sha256": sha(jumpdrive_script),
              "selector_sha256": sha(selector_blob),
              "guarded_sha256": sha(guarded_blob),
              "marker_default": "D", "storage_written": False,
              "physical_executed": False,
              "m68ap_one_shot_enabled": m68_blob is not None}
    (output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jumpdrive-script", type=Path, required=True)
    parser.add_argument("--native-command", type=Path, required=True)
    parser.add_argument("--m68-guarded-script", type=Path,
                        help="optional separate M68AP script, selected once with M")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.jumpdrive_script, args.native_command,
                           args.out, args.m68_guarded_script), indent=2))
