#!/usr/bin/env python3
"""Build an original AArch32 display sentinel; never accesses hardware."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/baremetal/pinephone-a32-display-handoff"
RENDERER = ROOT / "platform/common/framebuffer-console"
LOAD_ADDRESS = 0x43000000
MAX_SIZE = 0x10000
DESCRIPTOR_ADDRESS = 0x43200000
SOURCES = (SOURCE / "start.S", SOURCE / "main.c", SOURCE / "handoff.c",
           SOURCE / "handoff.h", SOURCE / "link.ld",
           RENDERER / "framebuffer_console.c",
           RENDERER / "framebuffer_console.h", Path(__file__))


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate_image(elf_bytes: bytes, image_bytes: bytes, *, timer_probe=False) -> None:
    if len(elf_bytes) < 0x34 or elf_bytes[:6] != b"\x7fELF\x01\x01":
        raise ValueError("Expected little-endian ELF32")
    if struct.unpack_from("<H", elf_bytes, 18)[0] != 40:
        raise ValueError("Expected AArch32 ARM machine type")
    if struct.unpack_from("<I", elf_bytes, 24)[0] != LOAD_ADDRESS:
        raise ValueError("Unexpected AArch32 entry address")
    if not image_bytes or len(image_bytes) > MAX_SIZE or len(image_bytes) % 4:
        raise ValueError("Invalid AArch32 image size")
    if (b"AARCH32 NONSECURE TIMER" if timer_probe else b"AARCH32 DISPLAY HANDOFF") not in image_bytes:
        raise ValueError("Missing display sentinel text")


def build(out: Path, *, timer_probe=False) -> dict:
    selected = ROOT / "platform/baremetal/pinephone-a32-ns-timer" if timer_probe else SOURCE
    tools = {name: shutil.which(name) for name in
             ("clang", "ld.lld", "llvm-objcopy", "llvm-nm", "llvm-objdump")}
    missing = [name for name, path in tools.items() if path is None]
    if missing:
        raise RuntimeError("Missing build tools: " + ", ".join(missing))
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    objects = []
    for source in (selected / "start.S", selected / "main.c",
                   SOURCE / "handoff.c", RENDERER / "framebuffer_console.c"):
        obj = out / (source.stem + ("-renderer" if source.parent == RENDERER else "") + ".o")
        subprocess.run([
            tools["clang"], "--target=armv8a-none-eabi", "-mcpu=cortex-a53",
            "-marm", "-mfloat-abi=soft", "-ffreestanding", "-fno-builtin",
            "-fno-stack-protector", "-O2", "-Wall", "-Wextra", "-Werror",
            "-I", str(SOURCE), "-I", str(RENDERER), "-c", str(source),
            "-o", str(obj),
        ], check=True, capture_output=True, text=True)
        objects.append(obj)
    name = "a32-ns-timer" if timer_probe else "a32-display-handoff"
    elf = out / (name + ".elf")
    image = out / (name + ".bin")
    subprocess.run([tools["ld.lld"], "-T", str(selected / "link.ld"),
                    "-o", str(elf), *(str(obj) for obj in objects)],
                   check=True, capture_output=True, text=True)
    undefined = subprocess.run([tools["llvm-nm"], "-u", str(elf)],
                               check=True, capture_output=True, text=True).stdout
    if undefined.strip():
        raise ValueError("AArch32 sentinel has undefined symbols: " + undefined)
    subprocess.run([tools["llvm-objcopy"], "-O", "binary", str(elf),
                    str(image)], check=True, capture_output=True, text=True)
    (out / "disassembly.txt").write_text(subprocess.run(
        [tools["llvm-objdump"], "-d", str(elf)], check=True,
        capture_output=True, text=True).stdout)
    validate_image(elf.read_bytes(), image.read_bytes(), timer_probe=timer_probe)
    selected_sources = tuple(
        selected / path.name if path.parent == SOURCE and
        path.name in ("start.S", "main.c", "link.ld") else path
        for path in SOURCES)
    manifest = {
        "schema_version": 1,
        "kind": "pinephone-a32-ns-timer" if timer_probe else "pinephone-a32-display-handoff-sentinel",
        "image_file": image.name,
        "image_sha256": sha256(image),
        "image_size": image.stat().st_size,
        "load_address": LOAD_ADDRESS,
        "entry_address": LOAD_ADDRESS,
        "max_size": MAX_SIZE,
        "descriptor_address": DESCRIPTOR_ADDRESS,
        "requires_aarch32_svc_masked": True,
        "requires_mmu_and_data_cache_off": True,
        "requires_initialized_display": True,
        "requires_external_watchdog": True,
        "physical_executed": False,
        "source_sha256": {str(path.relative_to(ROOT)): sha256(path)
                          for path in selected_sources},
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True,
                        help="new output directory; existing paths are refused")
    parser.add_argument("--timer-probe", action="store_true")
    args = parser.parse_args()
    try:
        manifest = build(args.out, timer_probe=args.timer_probe)
    except (FileExistsError, RuntimeError, ValueError,
            subprocess.CalledProcessError) as error:
        parser.error(str(error))
    print(json.dumps(manifest, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
