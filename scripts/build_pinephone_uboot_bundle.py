#!/usr/bin/env python3
"""Build a checked private FAT boot-file bundle; never access a block device."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "scripts"))

from applehv.memory_layout import MemoryRange  # noqa: E402
from applehv.pinephone_boot_layout import (UBOOT_DTB_ADDRESS,
                                           validate_boot_layout)  # noqa: E402
from run_pinephone_fel_kernel_upload import artifact, regular_file  # noqa: E402

IMAGE_MAGIC = 0x27051956
DRAM_BASE = 0x40000000
INITIALIZER_ADDRESS = 0x40080000
BOOTI_TEXT_OFFSET = INITIALIZER_ADDRESS - DRAM_BASE
DTB_ADDRESS = UBOOT_DTB_ADDRESS
MAX_DTB_BYTES = 0x10000
MAX_MANIFEST_BYTES = 256 * 1024


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def legacy_script(command):
    """Encode a deterministic U-Boot legacy standalone script image."""
    script = command.encode("ascii")
    # mkimage script data starts with the script length and a zero terminator.
    data = struct.pack(">II", len(script), 0) + script
    header = bytearray(struct.pack(">7I4B32s", IMAGE_MAGIC, 0, 0,
                                   len(data), 0, 0, zlib.crc32(data),
                                   5, 2, 6, 0, b"AppleHV native boot"))
    struct.pack_into(">I", header, 4, zlib.crc32(header))
    return bytes(header) + data


def render_command(artifacts, dtb_bytes):
    lines = ["echo AppleHV XNU boot attempt",
             'if test -z "${devtype}" || test -z "${devnum}" || '
             'test -z "${distro_bootpart}"; then echo Missing boot device; exit 1; fi']
    for item in artifacts:
        name = item["name"]
        address = item["load_address"]
        size = item["data_bytes"]
        lines.append(
            f'if fatload ${{devtype}} ${{devnum}}:${{distro_bootpart}} '
            f'0x{address:x} /native/{name}.bin; then '
            f'if test "${{filesize}}" != "{size:x}"; then '
            f'echo Wrong size {name}; exit 1; fi; '
            f'else echo Cannot load {name}; exit 1; fi')
    lines.append(
        f'if fatload ${{devtype}} ${{devnum}}:${{distro_bootpart}} '
        f'0x{DTB_ADDRESS:x} /native/board.dtb; then '
        f'if test "${{filesize}}" != "{dtb_bytes:x}"; then '
        'echo Wrong size board DTB; exit 1; fi; '
        'else echo Cannot load board DTB; exit 1; fi')
    lines += ["echo Entering XNU", "setenv bootargs",
              f"booti 0x{artifacts[0]['load_address']:x} - 0x{DTB_ADDRESS:x}"]
    return "\n".join(lines) + "\n"


def inspect(manifest_path, dtb_path, expected_dtb_sha256):
    manifest_path = regular_file(manifest_path)
    if manifest_path.stat().st_size > MAX_MANIFEST_BYTES:
        raise ValueError("Manifest exceeds 256 KiB")
    manifest = json.loads(manifest_path.read_text())
    if (manifest.get("schema_version") != 1 or
            not isinstance(manifest.get("loads"), list)):
        raise ValueError("Expected multiblob manifest schema 1")
    initializer = artifact(manifest.get("initializer"), manifest_path.parent,
                           initializer=True)
    loads = [artifact(item, manifest_path.parent)
             for item in manifest["loads"]]
    names = [item["name"] for item in loads]
    if (len(names) != len(set(names)) or
            not {"kernel", "device-tree", "bootargs"} <= set(names)):
        raise ValueError("Missing or duplicate required XNU artifact")
    args = next(item for item in loads if item["name"] == "bootargs")
    tree = next(item for item in loads if item["name"] == "device-tree")
    bootargs = args["path"].read_bytes()
    layout = validate_boot_layout(
        bootargs, initializer["reserved_bytes"],
        (MemoryRange(item["name"], item["load_address"],
                     item["reserved_bytes"]) for item in loads))
    if struct.unpack_from("<I", bootargs, 0x34)[0] != tree["data_bytes"]:
        raise ValueError("Device-tree byte count differs from boot arguments")
    dtb_path = regular_file(dtb_path)
    dtb = dtb_path.read_bytes()
    if (not 40 <= len(dtb) <= MAX_DTB_BYTES or
            struct.unpack_from(">I", dtb)[0] != 0xD00DFEED or
            struct.unpack_from(">I", dtb, 4)[0] != len(dtb)):
        raise ValueError("Board DTB header or total size is invalid")
    if digest(dtb_path) != expected_dtb_sha256:
        raise ValueError("Board DTB SHA-256 differs from expected")
    return [initializer, *loads], layout, dtb_path


def build(manifest, dtb, expected_dtb_sha256, out):
    artifacts, layout, dtb = inspect(manifest, dtb, expected_dtb_sha256)
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    native = out / "native"
    native.mkdir()
    copied = []
    for item in artifacts:
        target = native / (item["name"] + ".bin")
        shutil.copyfile(item["path"], target)
        if digest(target) != item["sha256"]:
            raise ValueError(f"{item['name']} changed while copying")
        record = {key: item[key] for key in
                       ("name", "sha256", "load_address", "data_bytes",
                        "reserved_bytes")}
        if item["name"] == "initializer":
            # The FEL image is linked at 0x40080000, but advertises a
            # 0x480000 Linux Image offset. booti requires an offset from the
            # actual 0x40000000 DRAM base. This header-only change preserves
            # every instruction and the fixed entry address.
            with target.open("r+b") as stream:
                stream.seek(8)
                stream.write(struct.pack("<Q", BOOTI_TEXT_OFFSET))
            record["source_sha256"] = item["sha256"]
            record["sha256"] = digest(target)
            record["booti_text_offset"] = BOOTI_TEXT_OFFSET
        copied.append(record)
    board = native / "board.dtb"
    shutil.copyfile(dtb, board)
    if digest(board) != expected_dtb_sha256:
        raise ValueError("Board DTB changed while copying")
    command = render_command(artifacts, board.stat().st_size)
    (out / "boot.cmd").write_text(command, encoding="ascii")
    (out / "boot.scr").write_bytes(legacy_script(command))
    report = {"schema_version": 1, "bundle_prepared": True,
              "physical_executed": False, "storage_written": False,
              "boot_success_proven": False, "layout": layout,
              "artifacts": copied, "board_dtb_sha256": digest(board),
              "boot_script_sha256": digest(out / "boot.scr")}
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--board-dtb", type=Path, required=True)
    parser.add_argument("--board-dtb-sha256", required=True)
    parser.add_argument("--out", type=Path, required=True)
    arguments = parser.parse_args()
    print(json.dumps(build(arguments.manifest, arguments.board_dtb,
                           arguments.board_dtb_sha256, arguments.out), indent=2))
