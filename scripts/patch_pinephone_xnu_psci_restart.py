#!/usr/bin/env python3
"""Patch one pinned 4A102 restart continuation to PSCI SYSTEM_RESET."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-a53-timer/psci_restart.S"
BASE = 0xC06D0000
SLOT = 0x7900
SLOT_END = 0x7C00
PATCH = 0x8798
ORIGINAL = bytes.fromhex("2b490968")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def thumb_branch(site, target):
    delta = (target & ~1) - (site + 4)
    if delta % 2 or not -(1 << 24) <= delta < (1 << 24):
        raise ValueError("PSCI restart branch out of range")
    bits = delta & 0x1FFFFFF
    sign = bits >> 24 & 1
    i1, i2 = bits >> 23 & 1, bits >> 22 & 1
    j1, j2 = 1 ^ i1 ^ sign, 1 ^ i2 ^ sign
    return struct.pack("<HH", 0xF000 | sign << 10 |
                       (bits >> 12 & 0x3FF),
                       0x9000 | j1 << 13 | j2 << 11 |
                       (bits >> 1 & 0x7FF))


def build(timer_path, out):
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / "work").resolve()):
        raise ValueError("output must be a new directory under work/")
    timer = bytearray(Path(timer_path).read_bytes())
    if len(timer) != 0x10000 or timer[PATCH:PATCH + 4] != ORIGINAL:
        raise ValueError("pinned 4A102 restart entry mismatch")
    if any(timer[SLOT:SLOT_END]):
        raise ValueError("PSCI restart slot is occupied")
    if struct.unpack_from("<I", timer, 0x8930)[0] != 0:
        raise ValueError("pinned watchdog VA word changed")
    out.mkdir(parents=True)
    link = out / "psci_restart.ld"
    link.write_text(
        "SECTIONS { . = 0xc06d7900; .text : { *(.text*) *(.rodata*) } "
        ". = ALIGN(4); ahv_end = .; /DISCARD/ : { *(.ARM.exidx*) "
        "*(.ARM.extab*) *(.comment*) } }\n"
        'ASSERT(ahv_end <= 0xc06d7c00, "PSCI restart overflow")\n')
    obj, elf, payload_path = (out / name for name in
                              ("psci_restart.o", "psci_restart.elf",
                               "psci_restart.bin"))
    subprocess.run(["clang", "--target=armv8a-none-eabi", "-mcpu=cortex-a53",
                    "-mthumb", "-c", str(SOURCE), "-o", str(obj)], check=True)
    subprocess.run(["ld.lld", "-T", str(link), "--entry=ahv_psci_restart",
                    str(obj), "-o", str(elf)],
                   check=True)
    if subprocess.check_output(["llvm-nm", "-u", str(elf)]).strip():
        raise ValueError("unresolved PSCI restart relocation")
    symbols = subprocess.check_output(["llvm-nm", "-an", str(elf)], text=True)
    if "c06d7900 T ahv_psci_restart" not in symbols:
        raise ValueError("PSCI restart address changed")
    subprocess.run(["llvm-objcopy", "-O", "binary", str(elf),
                    str(payload_path)], check=True)
    payload = payload_path.read_bytes()
    if not payload or len(payload) > SLOT_END - SLOT:
        raise ValueError("PSCI restart payload outside reserved slot")
    before = sha(timer)
    timer[SLOT:SLOT + len(payload)] = payload
    timer[PATCH:PATCH + 4] = thumb_branch(BASE + PATCH, BASE + SLOT | 1)
    target = out / "timer.bin"
    target.write_bytes(timer)
    report = {"source_sha256": sha(SOURCE.read_bytes()),
              "input_sha256": before, "output_sha256": sha(timer),
              "patch_va": hex(BASE + PATCH), "payload_va": hex(BASE + SLOT | 1),
              "payload_bytes": len(payload)}
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--timer", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.timer, args.out), indent=2))
