#!/usr/bin/env python3
"""Link the SWP core to local XNU bindings and patch a private boot work copy.

All firmware-derived inputs, addresses and expected call bytes are supplied
by the caller. This tool never stages a device or modifies its input files.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / "platform/native/pinephone-xnu-compat"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def number(value):
    return int(value, 0)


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
        inputs = {"kernel": args.source_kernel.resolve(),
                  "timer": args.source_timer.resolve(),
                  "entry": args.entry.resolve(),
                  "binding": args.binding.resolve(),
                  "linker_script": args.linker_script.resolve()}
        inputs.update({name: CORE / (name + ".c") for name in
                       ("undef_probe", "swp_emulate")})
        require(all(path.is_file() for path in inputs.values()),
                "every input must be a regular file")
        before = {name: sha(path) for name, path in inputs.items()}
        require(before["kernel"] == args.kernel_sha256, "kernel hash mismatch")
        require(before["timer"] == args.timer_sha256, "timer hash mismatch")
        report["input_sha256"] = before
        compiler = {name: shutil.which(name) for name in
                    ("clang", "ld.lld", "llvm-nm", "llvm-objcopy")}
        if not all(compiler.values()):
            raise RuntimeError("Clang, LLD, llvm-nm and llvm-objcopy are required")

        def run(*arguments):
            arguments = [str(arg) for arg in arguments]
            report["commands"].append(arguments)
            return subprocess.run(arguments, cwd=output, capture_output=True,
                                  check=True, text=True).stdout

        flags = ["--target=armv8a-none-eabi", "-mcpu=cortex-a53", "-marm",
                 "-mfloat-abi=soft", "-mfpu=none", "-ffixed-r9",
                 "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
                 "-fno-pic", "-fno-unwind-tables", "-O2", "-Wall",
                 "-Wextra", "-Werror", "-I", CORE]
        objects = []
        for name in ("entry", "binding", "undef_probe", "swp_emulate"):
            obj = output / (name + ".o")
            run(compiler["clang"], *flags, "-c", inputs[name], "-o", obj)
            objects.append(obj)
        elf = output / "hook.elf"
        run(compiler["ld.lld"], "-T", inputs["linker_script"], "-o", elf,
            *objects)
        undefined = run(compiler["llvm-nm"], "-u", elf)
        require(not undefined.strip(), "unresolved hook symbols: " + undefined)
        symbols = {}
        for line in run(compiler["llvm-nm"], "-n", elf).splitlines():
            parts = line.split()
            if len(parts) == 3:
                symbols[parts[2]] = int(parts[0], 16)
        slot_va = args.timer_virtual_base + args.timer_hole_offset
        require(symbols["ahv_undef_entry"] == slot_va,
                "entry symbol is outside the timer slot")
        require(slot_va < symbols["hook_end"] <= slot_va + args.max_hook_bytes,
                "hook exceeds timer slot")
        binary = output / "hook.bin"
        run(compiler["llvm-objcopy"], "-O", "binary", elf, binary)
        hook = binary.read_bytes()
        require(0 < len(hook) <= args.max_hook_bytes,
                "hook binary exceeds timer slot")

        timer_source = inputs["timer"].read_bytes()
        hole = args.timer_hole_offset
        require(0 <= hole < len(timer_source) and
                hole + args.max_hook_bytes <= len(timer_source),
                "timer slot is outside the image")
        require(not any(timer_source[hole:hole + args.max_hook_bytes]),
                "timer slot is not empty")
        timer = bytearray(timer_source)
        timer[hole:hole + len(hook)] = hook

        kernel_source = inputs["kernel"].read_bytes()
        site = args.call_site_va - args.kernel_virtual_base
        old = bytes.fromhex(args.expected_call_bytes)
        require(len(old) == 4 and 0 <= site <= len(kernel_source) - 4,
                "call site is outside the kernel image")
        require(kernel_source[site:site + 4] == old,
                "call site bytes differ from expected")
        require((int.from_bytes(old, "little") & 0xff000000) == 0xeb000000,
                "existing instruction is not an ARM BL")
        delta = slot_va - (args.call_site_va + 8)
        require(delta % 4 == 0 and -(1 << 25) <= delta < (1 << 25),
                "new ARM BL target is unaligned or out of range")
        new = (0xeb000000 | ((delta >> 2) & 0xffffff)).to_bytes(4, "little")
        kernel = bytearray(kernel_source)
        kernel[site:site + 4] = new
        require(inputs["kernel"].read_bytes() == kernel_source and
                inputs["timer"].read_bytes() == timer_source and
                {name: sha(path) for name, path in inputs.items()} == before,
                "an input changed during assembly")
        require(all(a == b for i, (a, b) in
                    enumerate(zip(kernel_source, kernel))
                    if not site <= i < site + 4),
                "kernel changed outside the call site")
        require(timer[:hole] == timer_source[:hole] and
                timer[hole + args.max_hook_bytes:] ==
                timer_source[hole + args.max_hook_bytes:],
                "timer changed outside the hook slot")
        with (output / "kernel.bin").open("xb") as stream:
            stream.write(kernel)
        with (output / "timer.bin").open("xb") as stream:
            stream.write(timer)
        report.update({"passed": True,
                       "hook_bytes": len(hook),
                       "hook_end": hex(symbols["hook_end"]),
                       "call_site_va": hex(args.call_site_va),
                       "call_site_file_offset": hex(site),
                       "old_call_bytes": old.hex(),
                       "new_call_bytes": new.hex(),
                       "kernel_sha256": sha(output / "kernel.bin"),
                       "timer_sha256": sha(output / "timer.bin"),
                       "changed_kernel_byte_offsets": [hex(i) for i in
                           range(site, site + 4) if kernel_source[i] != kernel[i]]})
    except (OSError, ValueError, KeyError,
            RuntimeError, subprocess.CalledProcessError) as error:
        report["error"] = str(error)
        report["tool_stderr"] = getattr(error, "stderr", None)
    finally:
        (output / "build-report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source-kernel", "source-timer", "entry", "binding",
                 "linker-script", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    for name in ("kernel-sha256", "timer-sha256", "expected-call-bytes"):
        parser.add_argument("--" + name, required=True)
    for name in ("kernel-virtual-base", "timer-virtual-base",
                 "timer-hole-offset", "max-hook-bytes", "call-site-va"):
        parser.add_argument("--" + name, type=number, required=True)
    result = build(parser.parse_args())
    print(json.dumps({key: value for key, value in result.items()
                      if key != "commands"}, indent=2))
    if not result["passed"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
