#!/usr/bin/env python3
"""Build an original QEMU secure-reset wrapper without private guest inputs."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MONITOR = ROOT / "platform/baremetal/pinephone-a64-a32-display-handoff/monitor.S"
LOAD_ADDRESS = 0x40080000
A32_ADDRESS = 0x40200000


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(command):
    subprocess.run([str(item) for item in command], check=True,
                   capture_output=True, text=True)


def build(out, a32_image=None):
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    objects = []
    for source in (HERE / "start.S", MONITOR):
        obj = out / (source.stem + ".o")
        run(["clang", "--target=aarch64-none-elf", "-mcpu=cortex-a53",
             "-c", source, "-o", obj])
        objects.append(obj)
    elf = out / "secure-entry.elf"
    binary = out / "secure-entry.bin"
    run(["ld.lld", "-T", HERE / "link.ld", "-o", elf, *objects])
    undefined = subprocess.check_output(["llvm-nm", "-u", str(elf)], text=True)
    if undefined.strip():
        raise ValueError(f"wrapper has unresolved symbols: {undefined}")
    symbols = subprocess.check_output(["llvm-nm", "-n", str(elf)], text=True)
    entry = re.search(r"^([0-9a-fA-F]+)\s+T\s+_secure_entry$", symbols, re.M)
    if not entry or int(entry.group(1), 16) != LOAD_ADDRESS:
        raise ValueError("secure entry did not link at 0x40080000")
    run(["llvm-objcopy", "-O", "binary", elf, binary])
    if not (0 < binary.stat().st_size < A32_ADDRESS - LOAD_ADDRESS):
        raise ValueError("wrapper overlaps AArch32 entry")

    # QEMU secure reset begins at PA0. 16 bytes: ldr x0, +8; br x0;
    # .quad 0x40080000. This is a temporary synthetic reset vector.
    reset = out / "reset.bin"
    reset.write_bytes(struct.pack("<IIQ", 0x58000040, 0xD61F0000,
                                  LOAD_ADDRESS))
    manifest = {
        "schema_version": 1,
        "physical_executed": False,
        "qemu_only": True,
        "load_address": LOAD_ADDRESS,
        "aarch32_entry_address": A32_ADDRESS,
        "wrapper_bytes": binary.stat().st_size,
        "wrapper_sha256": sha(binary),
        "reset_sha256": sha(reset),
        "source_sha256": {str(path.relative_to(ROOT)): sha(path) for path in
                          (HERE / "start.S", HERE / "link.ld", Path(__file__),
                           MONITOR)},
    }
    if a32_image is not None:
        source = Path(a32_image).resolve(strict=True)
        old = source.read_bytes()
        offset = A32_ADDRESS - LOAD_ADDRESS
        if len(old) <= offset or len(old) - offset > 4096:
            raise ValueError("prior Image lacks a bounded A32 tail")
        a32 = out / "a32-entry.bin"
        a32.write_bytes(old[offset:])
        manifest["a32_extraction"] = {
            "source": str(source), "source_sha256": sha(source),
            "offset": offset, "bytes": a32.stat().st_size,
            "load_address": A32_ADDRESS, "sha256": sha(a32),
        }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--a32-image", type=Path,
                        help="reviewed prior Image containing A32 entry at offset 0x180000")
    args = parser.parse_args()
    print(json.dumps(build(args.out, args.a32_image), indent=2))
