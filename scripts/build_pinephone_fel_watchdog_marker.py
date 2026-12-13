#!/usr/bin/env python3
"""Build the AArch64 FEL reset64 blue LED marker; never contacts a device."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/baremetal/pinephone-fel-watchdog-loop"
LOAD_ADDRESS = 0x43000000
MAX_SIZE = 0x1000
MARKER_LITERALS = (0x01C20874, 0x000FFF00, 0x00011100)
MARKER_INSTRUCTIONS = (0x52A00382, 0x320C0021)  # PD18..20 clear; blue set
LOOP_BYTES = struct.pack("<II", 0xD503205F, 0x17FFFFFF)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate_marker(elf_bytes: bytes, image_bytes: bytes) -> None:
    """Reject a wrong ISA/entry or an image missing the GPIO marker or loop."""
    if len(elf_bytes) < 0x40 or elf_bytes[:6] != b"\x7fELF\x02\x01":
        raise ValueError("Expected little-endian ELF64")
    if struct.unpack_from("<H", elf_bytes, 18)[0] != 183:
        raise ValueError("Expected AArch64 machine type")
    if struct.unpack_from("<Q", elf_bytes, 24)[0] != LOAD_ADDRESS:
        raise ValueError("Unexpected entry address")
    if len(image_bytes) < 8 or len(image_bytes) > MAX_SIZE or len(image_bytes) % 4:
        raise ValueError("Invalid marker image size")
    if image_bytes.count(LOOP_BYTES) != 1:
        raise ValueError("Expected one WFE/back-branch pair")
    for value in MARKER_LITERALS:
        if struct.pack("<I", value) not in image_bytes:
            raise ValueError(f"Missing GPIO marker literal 0x{value:08x}")
    for value in MARKER_INSTRUCTIONS:
        if struct.pack("<I", value) not in image_bytes:
            raise ValueError(f"Missing GPIO marker instruction 0x{value:08x}")


def build(out: Path) -> dict:
    tools = {name: shutil.which(name) for name in
             ("clang", "ld.lld", "llvm-objcopy", "llvm-objdump")}
    missing = [name for name, path in tools.items() if path is None]
    if missing:
        raise RuntimeError("Missing build tools: " + ", ".join(missing))
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)

    obj = out / "marker.o"
    elf = out / "fel-watchdog-marker.elf"
    image = out / "fel-watchdog-marker.bin"
    subprocess.run([
        tools["clang"], "--target=aarch64-none-elf", "-mcpu=cortex-a53",
        "-ffreestanding", "-c", str(SOURCE / "marker.S"), "-o", str(obj),
    ], check=True, capture_output=True, text=True)
    subprocess.run([
        tools["ld.lld"], "-T", str(SOURCE / "link.ld"),
        "-o", str(elf), str(obj),
    ], check=True, capture_output=True, text=True)
    subprocess.run([
        tools["llvm-objcopy"], "-O", "binary", str(elf), str(image),
    ], check=True, capture_output=True, text=True)
    disassembly = subprocess.run([
        tools["llvm-objdump"], "-d", str(elf),
    ], check=True, capture_output=True, text=True).stdout
    (out / "disassembly.txt").write_text(disassembly)
    validate_marker(elf.read_bytes(), image.read_bytes())

    manifest = {
        "schema_version": 1,
        "kind": "pinephone-a64-fel-watchdog-blue-marker",
        "image_file": image.name,
        "image_sha256": sha256(image),
        "image_size": image.stat().st_size,
        "load_address": LOAD_ADDRESS,
        "entry_address": LOAD_ADDRESS,
        "max_size": MAX_SIZE,
        "requires_initialized_dram": True,
        "watchdog_armed_by_image": False,
        "physical_executed": False,
        "source_sha256": {
            str(path.relative_to(ROOT)): sha256(path)
            for path in (SOURCE / "marker.S", SOURCE / "link.ld", Path(__file__))
        },
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True,
                        help="new output directory; existing paths are refused")
    args = parser.parse_args()
    try:
        manifest = build(args.out)
    except (FileExistsError, RuntimeError, ValueError,
            subprocess.CalledProcessError) as error:
        parser.error(str(error))
    print(json.dumps(manifest, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
