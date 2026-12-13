#!/usr/bin/env python3
"""Cross-build the firmware-independent AArch32 user SWP compatibility core.

Private XNU symbol bindings, placement and firmware input remain outside this
object. The report never claims that the object has booted a device.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-compat"
FILES = ("undef_probe.h", "undef_probe.c", "swp_emulate.h", "swp_emulate.c")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(output):
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = {
        "schema_version": 1,
        "passed": False,
        "apple_code_executed": False,
        "xnu_integrated": False,
        "physical_pinephone_executed": False,
        "source_sha256": {name: digest(SOURCE / name) for name in FILES},
        "commands": [],
    }
    try:
        tools = {name: shutil.which(name) for name in
                 ("clang", "ld.lld", "llvm-nm", "llvm-objdump")}
        if not all(tools.values()):
            raise RuntimeError("clang, ld.lld, llvm-nm and llvm-objdump are required")

        def run(*arguments):
            arguments = [str(arg) for arg in arguments]
            report["commands"].append(arguments)
            return subprocess.run(arguments, cwd=output, check=True,
                                  capture_output=True, text=True).stdout

        common = ["--target=armv8a-none-eabi", "-mcpu=cortex-a53", "-marm",
                  "-mfloat-abi=soft", "-mfpu=none", "-ffixed-r9",
                  "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
                  "-fno-pic", "-fno-unwind-tables", "-O2", "-Wall",
                  "-Wextra", "-Werror", "-I", SOURCE]
        objects = []
        for name in ("undef_probe", "swp_emulate"):
            obj = output / (name + ".o")
            run(tools["clang"], *common, "-c", SOURCE / (name + ".c"),
                "-o", obj)
            objects.append(obj)
        core = output / "pinephone_xnu_swp_core.o"
        run(tools["ld.lld"], "-r", "-o", core, *objects)
        symbols = run(tools["llvm-nm"], core)
        asm = run(tools["llvm-objdump"], "-d", core)
        defined = {parts[2] for line in symbols.splitlines()
                   if len(parts := line.split()) == 3 and parts[1] != "U"}
        unresolved = [line for line in symbols.splitlines() if " U " in f" {line} "]
        report.update({
            "object_sha256": digest(core),
            "object_bytes": core.stat().st_size,
            "defined_symbols": sorted(defined),
            "unresolved_symbols": unresolved,
            "simd_instruction_found": any(token in asm.lower() for token in
                                          ("vldr", "vstr", "vpush", "vpop")),
        })
        report["passed"] = ("ahv_try_emulate_user_swp" in defined and
                            "ahv_capture_user_undef" in defined and
                            not unresolved and not report["simd_instruction_found"])
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report["error"] = str(error)
        report["tool_stderr"] = getattr(error, "stderr", None)
    finally:
        (output / "build-report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report["passed"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new output directory")
    args = parser.parse_args()
    if not build(args.output):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
