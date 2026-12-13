#!/usr/bin/env python3
"""Patch the pinned resident EL2 AArch32 HVC vector without moving NuttX."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/baremetal/pinephone-a64-a32-display-handoff/psci_reset_vector.S"
INPUT_SHA256 = "595bc95fd528b365e64dfc090416c268520add2682bb3fed92b2a41fd8a5a2bc"
QEMU_WRAPPER_SHA256 = "4793ccc3fa71a5ef095b72a6e3ba7bfe4315454d29e1f844d9076d5f623960a4"
NOP = struct.pack("<I", 0xD503201F)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def build(initializer_path, out, *, qemu_wrapper=False):
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / "work").resolve()):
        raise ValueError("output must be a new directory under work/")
    image = bytearray(Path(initializer_path).read_bytes())
    expected = QEMU_WRAPPER_SHA256 if qemu_wrapper else INPUT_SHA256
    vector_offset = 0x1600 if qemu_wrapper else 0x3600
    handler_offset = vector_offset + 0x10
    slot_end = vector_offset + 0x80
    vector_pa = 0x40080000 + vector_offset
    handler_pa = 0x40080000 + handler_offset
    if sha(image) != expected or len(image) < slot_end:
        raise ValueError("initializer does not match pinned phone image")
    if image[vector_offset:vector_offset + 4] != bytes.fromhex("e3000014"):
        raise ValueError("AArch32 lower-EL vector changed")
    if image[handler_offset:slot_end] != NOP * ((slot_end - handler_offset) // 4):
        raise ValueError("EL2 vector padding is occupied")
    out.mkdir(parents=True)
    link = out / "psci_reset_vector.ld"
    link.write_text(
        f"SECTIONS {{ . = 0x{handler_pa:x}; .text : {{ *(.text*) *(.rodata*) }} "
        ". = ALIGN(4); ahv_end = .; /DISCARD/ : { *(.comment*) } }\n"
        f'ASSERT(ahv_end <= 0x{0x40080000 + slot_end:x}, "EL2 reset vector overflow")\n')
    obj, elf, payload_path = (out / name for name in
                              ("psci_reset_vector.o", "psci_reset_vector.elf",
                               "psci_reset_vector.bin"))
    subprocess.run(["clang", "--target=aarch64-none-elf", "-mcpu=cortex-a53",
                    "-c", str(SOURCE), "-o", str(obj)], check=True)
    subprocess.run(["ld.lld", "-T", str(link),
                    "--entry=ahv_el2_a32_reset", str(obj), "-o", str(elf)],
                   check=True)
    if subprocess.check_output(["llvm-nm", "-u", str(elf)]).strip():
        raise ValueError("unresolved EL2 reset relocation")
    symbols = subprocess.check_output(["llvm-nm", "-an", str(elf)], text=True)
    if f"{handler_pa:016x} T ahv_el2_a32_reset" not in symbols:
        raise ValueError("EL2 reset address changed")
    subprocess.run(["llvm-objcopy", "-O", "binary", str(elf),
                    str(payload_path)], check=True)
    payload = payload_path.read_bytes()
    if len(payload) > slot_end - handler_offset:
        raise ValueError("EL2 payload exceeds vector padding")
    image[handler_offset:handler_offset + len(payload)] = payload
    image[vector_offset:vector_offset + 4] = struct.pack("<I", 0x14000004)
    (out / "initializer.bin").write_bytes(image)
    report = {"source_sha256": sha(SOURCE.read_bytes()),
              "input_sha256": expected, "output_sha256": sha(image),
              "vector_pa": hex(vector_pa), "handler_pa": hex(handler_pa),
              "qemu_wrapper": qemu_wrapper,
              "payload_bytes": len(payload)}
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--initializer", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--qemu-wrapper", action="store_true")
    args = parser.parse_args()
    print(json.dumps(build(args.initializer, args.out,
                           qemu_wrapper=args.qemu_wrapper), indent=2))
