#!/usr/bin/env python3
"""Link the 4A102 WDOG0 PPI30 pet into a private, pinned timer image."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
BASE = 0xC06D0000
HOOK_OFFSET = 0x7000
PANIC_HOOK_OFFSET = 0x7800
PATCH_OFFSET = 0x04A0
PANIC_PATCH_OFFSET = 0x19790
REBOOT_STATUS = 0xC06D8FC8
INPUT_START = 0xC06D9400
INPUT_LIMIT = 0xC06E0000
ORIGINAL_SIGNAL = 0xC06D82B8
SOURCE = ROOT / "platform/native/pinephone-xnu-input/watchdog_irq.S"
PANIC_SOURCE = ROOT / "platform/native/pinephone-xnu-input/panic_watchdog.S"


def sha(blob):
    return hashlib.sha256(blob).hexdigest()


def branch_link(site, target):
    delta = target - (site + 8)
    if delta % 4 or not -(1 << 25) <= delta < (1 << 25):
        raise ValueError("watchdog IRQ hook is outside ARM BL range")
    return 0xEB000000 | ((delta >> 2) & 0x00FFFFFF)


def thumb_branch(site, target):
    delta = (target & ~1) - (site + 4)
    if delta % 2 or not -(1 << 24) <= delta < (1 << 24):
        raise ValueError("panic watchdog hook is outside Thumb branch range")
    value = delta & 0x1FFFFFF
    sign, i1, i2 = (value >> 24) & 1, (value >> 23) & 1, (value >> 22) & 1
    j1, j2 = (~(i1 ^ sign)) & 1, (~(i2 ^ sign)) & 1
    return struct.pack("<HH", 0xF000 | (sign << 10) |
                       ((value >> 12) & 0x3FF),
                       0x9000 | (j1 << 13) | (j2 << 11) |
                       ((value >> 1) & 0x7FF))


def symbols(elf):
    result = {}
    for line in subprocess.check_output(["llvm-nm", "-an", str(elf)],
                                        text=True).splitlines():
        parts = line.split()
        if len(parts) == 3:
            result[parts[2]] = int(parts[0], 16)
    return result


def build(timer_path, kernel_path, input_elf, out):
    out = out.resolve()
    if out.exists() or not out.is_relative_to((ROOT / "work").resolve()):
        raise ValueError("output must be a new directory under work/")
    timer = bytearray(timer_path.read_bytes())
    kernel = bytearray(kernel_path.read_bytes())
    if len(timer) != 0x10000:
        raise ValueError("timer length differs from pinned 64 KiB module")
    # The exact PPI30 handler and original branch were observed on the
    # physical/QEMU bundle. Never patch a shifted callback or occupied slot.
    if timer[0x438:0x440] != bytes.fromhex("f0412de90050a0e1"):
        raise ValueError("PPI30 handler prefix changed")
    if struct.unpack_from("<I", timer, PATCH_OFFSET)[0] != 0xEB001F84:
        raise ValueError("original CPU-signal call changed")
    if any(timer[HOOK_OFFSET:0x8000]):
        raise ValueError("watchdog IRQ hook slot is occupied")
    if len(kernel) != 6726500 or kernel[PANIC_PATCH_OFFSET:
                                            PANIC_PATCH_OFFSET + 4] != \
            bytes.fromhex("0fb4f0b5"):
        raise ValueError("pinned 4A102 panic entry changed")
    s = symbols(input_elf)
    addresses = {
        "AHV_WDOG_PAGE_WORD_VA": s["ahv_recovery_wdog_irq_page"],
        "AHV_WDOG_PETS_WORD_VA": s["ahv_recovery_wdog_irq_pets"],
        "AHV_REBOOT_STATUS_VA": REBOOT_STATUS,
    }
    if not all(INPUT_START <= value < INPUT_LIMIT for key, value in
               addresses.items() if key != "AHV_REBOOT_STATUS_VA"):
        raise ValueError("watchdog state is outside native input module")
    out.mkdir(parents=True)
    linker = out / "watchdog_irq.ld"
    linker.write_text("SECTIONS { . = 0xc06d7000; .text : { *(.text*) "
                      "*(.rodata*) } . = ALIGN(4); ahv_end = .; "
                      "/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) "
                      "*(.comment*) } }\n"
                      "ASSERT(ahv_end <= 0xc06d7800, "
                      '"watchdog IRQ hook overflows slot")\n')
    obj = out / "watchdog_irq.o"
    elf = out / "watchdog_irq.elf"
    payload_path = out / "watchdog_irq.bin"
    subprocess.run(["clang", "--target=armv8a-none-eabi", "-mcpu=cortex-a53",
                    "-marm", *[f"-D{key}=0x{value:x}" for key, value in
                               addresses.items()], "-c", str(SOURCE),
                    "-o", str(obj)], check=True)
    subprocess.run(["ld.lld", "-T", str(linker), str(obj), "-o", str(elf)],
                   check=True)
    if subprocess.check_output(["llvm-nm", "-u", str(elf)]).strip():
        raise ValueError("unresolved watchdog IRQ relocation")
    subprocess.run(["llvm-objcopy", "-O", "binary", str(elf),
                    str(payload_path)], check=True)
    payload = payload_path.read_bytes()
    if len(payload) > 0x1000:
        raise ValueError("watchdog IRQ hook too large")
    timer[HOOK_OFFSET:HOOK_OFFSET + len(payload)] = payload
    struct.pack_into("<I", timer, PATCH_OFFSET,
                     branch_link(BASE + PATCH_OFFSET, BASE + HOOK_OFFSET))
    panic_linker = out / "panic_watchdog.ld"
    panic_linker.write_text(
        "SECTIONS { . = 0xc06d7800; .text : { *(.text*) *(.rodata*) } "
        ". = ALIGN(4); ahv_end = .; /DISCARD/ : { *(.ARM.exidx*) "
        "*(.ARM.extab*) *(.comment*) } }\n"
        'ASSERT(ahv_end <= 0xc06d8000, "panic watchdog hook overflows slot")\n')
    panic_obj = out / "panic_watchdog.o"
    panic_elf = out / "panic_watchdog.elf"
    panic_path = out / "panic_watchdog.bin"
    subprocess.run(["clang", "--target=armv8a-none-eabi", "-mcpu=cortex-a53",
                    "-mthumb", f"-DAHV_WDOG_PAGE_WORD_VA=0x{addresses['AHV_WDOG_PAGE_WORD_VA']:x}",
                    "-c", str(PANIC_SOURCE), "-o", str(panic_obj)], check=True)
    subprocess.run(["ld.lld", "-T", str(panic_linker), str(panic_obj),
                    "-o", str(panic_elf)], check=True)
    if subprocess.check_output(["llvm-nm", "-u", str(panic_elf)]).strip():
        raise ValueError("unresolved panic watchdog relocation")
    subprocess.run(["llvm-objcopy", "-O", "binary", str(panic_elf),
                    str(panic_path)], check=True)
    panic_payload = panic_path.read_bytes()
    if len(panic_payload) > 0x800:
        raise ValueError("panic watchdog hook too large")
    timer[PANIC_HOOK_OFFSET:PANIC_HOOK_OFFSET + len(panic_payload)] = panic_payload
    kernel[PANIC_PATCH_OFFSET:PANIC_PATCH_OFFSET + 4] = thumb_branch(
        0xC0000000 + PANIC_PATCH_OFFSET, BASE + PANIC_HOOK_OFFSET | 1)
    (out / "timer.bin").write_bytes(timer)
    (out / "kernel.bin").write_bytes(kernel)
    report = {
        "source_sha256": sha(SOURCE.read_bytes()),
        "panic_source_sha256": sha(PANIC_SOURCE.read_bytes()),
        "input_timer_sha256": sha(timer_path.read_bytes()),
        "input_kernel_sha256": sha(kernel_path.read_bytes()),
        "input_elf_sha256": sha(input_elf.read_bytes()),
        "output_timer_sha256": sha(timer),
        "output_kernel_sha256": sha(kernel),
        "hook_address": hex(BASE + HOOK_OFFSET),
        "panic_hook_address": hex(BASE + PANIC_HOOK_OFFSET | 1),
        "patch_address": hex(BASE + PATCH_OFFSET),
        "panic_patch_address": hex(0xC0000000 + PANIC_PATCH_OFFSET),
        "original_signal_address": hex(ORIGINAL_SIGNAL),
        "symbols": {key: hex(value) for key, value in addresses.items()},
        "hook_bytes": len(payload),
        "panic_hook_bytes": len(panic_payload),
    }
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--timer", type=Path, required=True)
    parser.add_argument("--kernel", type=Path, required=True)
    parser.add_argument("--input-elf", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.timer, args.kernel, args.input_elf,
                           args.out), indent=2))
