#!/usr/bin/env python3
"""Build an isolated idle-sleep gate and 20-second timer heartbeat.

The caller supplies exact private-image hashes, patch sites and original
entry addresses. This tool never reads a block device or stages a phone.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-power/diagnostic.S"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def arm_branch(site, target, link):
    displacement = target - (site + 8)
    if displacement % 4 or not -(1 << 25) <= displacement < (1 << 25):
        raise ValueError("ARM branch target is unaligned or out of range")
    return ((0xeb000000 if link else 0xea000000) |
            ((displacement >> 2) & 0xffffff)).to_bytes(4, "little")


def thumb_branch(site, target):
    """Encode an unconditional Thumb-2 B.W without changing the caller's LR."""
    displacement = target - (site + 4)
    if displacement % 2 or not -(1 << 24) <= displacement < (1 << 24):
        raise ValueError("Thumb branch target is unaligned or out of range")
    bits = displacement & 0x1ffffff
    sign = (bits >> 24) & 1
    i1 = (bits >> 23) & 1
    i2 = (bits >> 22) & 1
    j1 = (1 ^ i1 ^ sign) & 1
    j2 = (1 ^ i2 ^ sign) & 1
    first = 0xf000 | (sign << 10) | ((bits >> 12) & 0x3ff)
    second = 0x9000 | (j1 << 13) | (j2 << 11) | ((bits >> 1) & 0x7ff)
    return first.to_bytes(2, "little") + second.to_bytes(2, "little")


def branch_target(site, instruction):
    value = int.from_bytes(instruction, "little")
    if value >> 24 != 0xeb:
        raise ValueError("clock call site is not an unconditional ARM BL")
    displacement = (value & 0xffffff) << 2
    if displacement & (1 << 25):
        displacement -= 1 << 26
    return site + 8 + displacement


def require(condition, message):
    if not condition:
        raise ValueError(message)


def build(args):
    output = args.out.resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = {"schema_version": 1, "passed": False,
              "physical_executed": False, "device_written": False,
              "commands": []}
    try:
        kernel_source = args.source_kernel.read_bytes()
        timer_source = args.source_timer.read_bytes()
        original_hashes = {"kernel": sha(kernel_source),
                           "timer": sha(timer_source),
                           "source": sha(SOURCE.read_bytes())}
        report["input_sha256"] = original_hashes
        require(original_hashes["kernel"] == args.kernel_sha256,
                "kernel hash mismatch")
        require(original_hashes["timer"] == args.timer_sha256,
                "timer hash mismatch")
        require(args.serial_putc_va & 1, "serial_putc must be a Thumb address")

        kernel_offset = args.sleep_entry_va - args.kernel_virtual_base
        idle_offset = args.idle_timer_entry_va - args.kernel_virtual_base
        timer_offset = args.clock_call_va - args.timer_virtual_base
        slot_va = args.timer_virtual_base + args.slot_offset
        require(0 <= kernel_offset <= len(kernel_source) - 4,
                "sleep entry outside kernel")
        require(0 <= idle_offset <= len(kernel_source) - 4 and
                abs(idle_offset - kernel_offset) >= 4,
                "idle timer entry outside kernel or overlaps sleep entry")
        require(0 <= timer_offset <= len(timer_source) - 4,
                "clock call outside timer")
        require(0 <= args.slot_offset and
                args.slot_offset + args.max_hook_bytes <= len(timer_source),
                "hook slot outside timer")
        # The bootstrap reuses this initially empty page for the kernel's
        # coarse MMU table. It is not available to a runtime module.
        require(args.slot_offset >= 0x5000 or
                args.slot_offset + args.max_hook_bytes <= 0x4000,
                "hook slot overlaps bootstrap MMU page table")
        require(not any(timer_source[args.slot_offset:
                                     args.slot_offset + args.max_hook_bytes]),
                "hook slot is not empty")
        sleep_old = bytes.fromhex(args.sleep_entry_bytes)
        idle_old = bytes.fromhex(args.idle_timer_entry_bytes)
        clock_old = bytes.fromhex(args.clock_call_bytes)
        require(len(sleep_old) == len(idle_old) == len(clock_old) == 4,
                "patch-site instructions must be four bytes")
        require(kernel_source[kernel_offset:kernel_offset + 4] == sleep_old,
                "sleep entry bytes mismatch")
        require(kernel_source[idle_offset:idle_offset + 4] == idle_old,
                "idle timer entry bytes mismatch")
        require(timer_source[timer_offset:timer_offset + 4] == clock_old,
                "clock call bytes mismatch")
        require(branch_target(args.clock_call_va, clock_old) ==
                args.original_clock_handler_va,
                "original clock handler address mismatch")

        compiler = {name: shutil.which(name) for name in
                    ("clang", "ld.lld", "llvm-nm", "llvm-objcopy")}
        require(all(compiler.values()), "ARM LLVM toolchain is required")

        def run(*command):
            command = [str(part) for part in command]
            report["commands"].append(command)
            return subprocess.run(command, cwd=output, capture_output=True,
                                  text=True, check=True).stdout

        obj = output / "diagnostic.o"
        elf = output / "diagnostic.elf"
        binary = output / "diagnostic.bin"
        linker = output / "diagnostic.ld"
        linker.write_text(
            "SECTIONS {\n"
            f"  . = 0x{slot_va:x};\n"
            "  .text : { *(.text*) *(.rodata*) *(.data*) }\n"
            "  . = ALIGN(4);\n"
            "  ahv_module_end = .;\n"
            "  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }\n"
            "}\n"
            f"ASSERT(ahv_module_end <= 0x{slot_va + args.max_hook_bytes:x}, "
            '"power diagnostic exceeds empty timer slot")\n')
        run("clang", "--target=armv8a-none-eabi", "-mcpu=cortex-a53",
            "-marm", "-ffreestanding", "-fno-pic", "-c", SOURCE, "-o", obj)
        run("ld.lld", "-T", linker,
            f"--defsym=ahv_serial_putc=0x{args.serial_putc_va:x}",
            f"--defsym=ahv_console_ready=0x{args.console_ready_va:x}",
            f"--defsym=ahv_original_clock_handler=0x{args.original_clock_handler_va:x}",
            f"--defsym=ahv_original_sleep_instruction=0x{int.from_bytes(sleep_old, 'little'):x}",
            f"--defsym=ahv_original_sleep_continuation=0x{args.sleep_entry_va + 4:x}",
            "-o", elf, obj)
        require(not run("llvm-nm", "-u", elf).strip(), "unresolved symbol")
        symbols = {}
        for line in run("llvm-nm", "-n", elf).splitlines():
            parts = line.split()
            if len(parts) == 3:
                symbols[parts[2]] = int(parts[0], 16)
        require(symbols["ahv_sleep_entry"] == slot_va,
                "sleep entry is not at slot start")
        idle_hook_va = symbols["ahv_idle_timer_entry"] & ~1
        require(slot_va <= idle_hook_va < symbols["ahv_module_end"],
                "idle timer hook outside diagnostic slot")
        require(symbols["ahv_module_end"] <= slot_va + args.max_hook_bytes,
                "hook exceeds slot")
        run("llvm-objcopy", "-O", "binary", elf, binary)
        hook = binary.read_bytes()
        require(0 < len(hook) <= args.max_hook_bytes,
                "unexpected hook binary length")

        sleep_new = arm_branch(args.sleep_entry_va,
                               symbols["ahv_sleep_entry"], False)
        idle_new = thumb_branch(args.idle_timer_entry_va, idle_hook_va)
        clock_new = arm_branch(args.clock_call_va,
                               symbols["ahv_clock_heartbeat"], True)
        kernel = bytearray(kernel_source)
        timer = bytearray(timer_source)
        kernel[kernel_offset:kernel_offset + 4] = sleep_new
        kernel[idle_offset:idle_offset + 4] = idle_new
        timer[timer_offset:timer_offset + 4] = clock_new
        timer[args.slot_offset:args.slot_offset + len(hook)] = hook
        require(args.source_kernel.read_bytes() == kernel_source and
                args.source_timer.read_bytes() == timer_source and
                sha(SOURCE.read_bytes()) == original_hashes["source"],
                "an input changed during assembly")
        (output / "kernel.bin").write_bytes(kernel)
        (output / "timer.bin").write_bytes(timer)
        report.update({
            "passed": True, "hook_bytes": len(hook),
            "sleep_entry_va": hex(args.sleep_entry_va),
            "sleep_entry_old": sleep_old.hex(),
            "sleep_entry_new": sleep_new.hex(),
            "idle_timer_entry_va": hex(args.idle_timer_entry_va),
            "idle_timer_entry_old": idle_old.hex(),
            "idle_timer_entry_new": idle_new.hex(),
            "idle_timer_hook_va": hex(idle_hook_va),
            "clock_call_va": hex(args.clock_call_va),
            "clock_call_old": clock_old.hex(),
            "clock_call_new": clock_new.hex(),
            "slot_va": hex(slot_va),
            "serial_putc_va": hex(args.serial_putc_va),
            "kernel_sha256": sha(kernel), "timer_sha256": sha(timer),
        })
    except (OSError, KeyError, ValueError, subprocess.CalledProcessError) as error:
        report["error"] = str(error)
        report["tool_stderr"] = getattr(error, "stderr", None)
    (output / "build-report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def number(value):
    return int(value, 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source-kernel", "source-timer", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    for name in ("kernel-sha256", "timer-sha256", "sleep-entry-bytes",
                 "idle-timer-entry-bytes", "clock-call-bytes"):
        parser.add_argument("--" + name, required=True)
    for name in ("sleep-entry-va", "idle-timer-entry-va", "clock-call-va",
                 "serial-putc-va", "console-ready-va",
                 "original-clock-handler-va", "kernel-virtual-base",
                 "timer-virtual-base", "slot-offset", "max-hook-bytes"):
        parser.add_argument("--" + name, type=number, required=True)
    result = build(parser.parse_args())
    print(json.dumps({key: value for key, value in result.items()
                      if key != "commands"}, indent=2))
    if not result["passed"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
