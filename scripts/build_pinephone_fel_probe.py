#!/usr/bin/env python3
"""Build the PinePhone AArch32 FEL LED probe; never contacts a device."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/baremetal/pinephone-fel-probe"
LOAD_ADDRESS = 0x10000
MAX_SIZE = 0x1000


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out: Path) -> dict:
    tools = {name: shutil.which(name) for name in
             ("clang", "ld.lld", "llvm-objcopy", "llvm-objdump")}
    missing = [name for name, path in tools.items() if path is None]
    if missing:
        raise RuntimeError("Missing build tools: " + ", ".join(missing))
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)

    obj = out / "probe.o"
    elf = out / "fel-led.elf"
    image = out / "fel-led.bin"
    subprocess.run([
        tools["clang"], "--target=armv7a-none-eabi", "-mcpu=cortex-a53",
        "-marm", "-ffreestanding", "-c", str(SOURCE / "probe.S"),
        "-o", str(obj),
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

    elf_bytes = elf.read_bytes()
    if (elf_bytes[:6] != b"\x7fELF\x01\x01" or
            struct.unpack_from("<H", elf_bytes, 18)[0] != 40):
        raise ValueError("Expected a little-endian ELF32 ARM image")
    entry = struct.unpack_from("<I", elf_bytes, 24)[0]
    image_size = image.stat().st_size
    if (entry != LOAD_ADDRESS or image_size == 0 or image_size > MAX_SIZE or
            image_size % 4):
        raise ValueError("Invalid FEL entry or SRAM payload size")

    manifest = {
        "schema_version": 1,
        "kind": "pinephone-a64-fel-led-probe",
        "image_file": image.name,
        "image_sha256": sha256(image),
        "image_size": image_size,
        "load_address": LOAD_ADDRESS,
        "entry_address": entry,
        "max_size": MAX_SIZE,
        "source_sha256": {
            str(path.relative_to(ROOT)): sha256(path)
            for path in (SOURCE / "probe.S", SOURCE / "link.ld")
        },
        "physical_executed": False,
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
