#!/usr/bin/env python3
"""Build an inert AArch64 FEL reset64 target; never contacts a device."""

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
EXPECTED_WORDS = (0xD503205F, 0x17FFFFFF)  # wfe; b -4


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate_payload(elf_bytes: bytes, image_bytes: bytes) -> None:
    """Reject wrong ISA, wrong entry, padding, or an escaping branch."""
    if len(elf_bytes) < 0x40 or elf_bytes[:6] != b"\x7fELF\x02\x01":
        raise ValueError("Expected little-endian ELF64")
    if struct.unpack_from("<H", elf_bytes, 18)[0] != 183:
        raise ValueError("Expected AArch64 machine type")
    if struct.unpack_from("<Q", elf_bytes, 24)[0] != LOAD_ADDRESS:
        raise ValueError("Unexpected entry address")
    if len(image_bytes) != 8 or len(image_bytes) > MAX_SIZE:
        raise ValueError("Expected exact eight-byte loop")
    if struct.unpack("<II", image_bytes) != EXPECTED_WORDS:
        raise ValueError("Payload is not WFE followed by a branch back to WFE")


def build(out: Path) -> dict:
    tools = {name: shutil.which(name) for name in
             ("clang", "ld.lld", "llvm-objcopy", "llvm-objdump")}
    missing = [name for name, path in tools.items() if path is None]
    if missing:
        raise RuntimeError("Missing build tools: " + ", ".join(missing))
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)

    obj = out / "loop.o"
    elf = out / "fel-watchdog-loop.elf"
    image = out / "fel-watchdog-loop.bin"
    subprocess.run([
        tools["clang"], "--target=aarch64-none-elf", "-mcpu=cortex-a53",
        "-ffreestanding", "-c", str(SOURCE / "loop.S"), "-o", str(obj),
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
    validate_payload(elf.read_bytes(), image.read_bytes())

    manifest = {
        "schema_version": 1,
        "kind": "pinephone-a64-fel-watchdog-loop",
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
            for path in (SOURCE / "loop.S", SOURCE / "link.ld", Path(__file__))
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
