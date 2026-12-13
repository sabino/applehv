#!/usr/bin/env python3
"""Build an original, early-watchdog, read-only booti handoff snapshot Image."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.firmware_handoff import emit_plan_header, MMIO, PMIC_REGS, OPTIONAL_MMIO
from scripts.run_arm64_boot_probe import validate_image


def build(out, native_rsb_init=False):
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory inside work/')
    src = ROOT / 'platform/baremetal/pinephone-handoff-snapshot'
    common = ROOT / 'platform/common/pinephone-handoff'
    wdog = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff/trial_watchdog_entry.S'
    sources = (src / 'start.S', src / 'probe.c', common / 'rsb_snapshot.c', wdog)
    hashes = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in (*sources, src / 'link.ld', common / 'rsb_snapshot.h',
                        ROOT / 'applehv/firmware_handoff.py', Path(__file__))}
    out.mkdir(parents=True)
    header = out / 'snapshot_plan.h'; header.write_text(emit_plan_header())
    commands = []
    def run(cmd):
        cmd = list(map(str, cmd)); commands.append(cmd)
        (out / 'commands.json').write_text(json.dumps(commands, indent=2) + '\n')
        return subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    objects = []
    for source in sources:
        obj = out / (source.name + '.o'); objects.append(obj)
        run(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
             '-ffreestanding', '-fno-builtin', '-fno-pie', '-fno-stack-protector',
             '-mgeneral-regs-only', '-Os', '-Wall', '-Wextra', '-Werror',
             '-I', common, '-I', out,
             *(['-DAHV_SNAPSHOT_NATIVE_RSB_INIT=1'] if native_rsb_init else []),
             '-c', source, '-o', obj])
    elf = out / 'snapshot.elf'; image = out / 'Image'
    run(['ld.lld', '-T', src / 'link.ld', '-o', elf, *objects])
    if run(['llvm-nm', '-u', elf]).strip():
        raise ValueError('Snapshot has unresolved symbols')
    run(['llvm-objcopy', '-O', 'binary', elf, image])
    data = image.read_bytes()
    if not validate_image(data) or len(data) > 0x10000:
        raise ValueError('Invalid or oversized snapshot Image')
    if hashes != {p: hashlib.sha256((ROOT / p).read_bytes()).hexdigest() for p in hashes}:
        raise ValueError('Snapshot source changed during build')
    (out / 'disassembly.txt').write_bytes(run(['llvm-objdump', '-d', elf]))
    result = dict(passed=True, kind='original-pinephone-handoff-snapshot',
        source_sha256=hashes, image_bytes=len(data), load_address='0x40080000',
        image_sha256=hashlib.sha256(data).hexdigest(),
        plan_sha256=hashlib.sha256(header.read_bytes()).hexdigest(),
        capture_point='booti-entry-before-native-initializer',
        mmio_count=len(MMIO), inner_clock_count=len(OPTIONAL_MMIO), pmic_count=len(PMIC_REGS),
        early_watchdog_seconds=16, xnu_executed=False, hardware_executed=False,
        pmic_register_writes=bool(native_rsb_init), cpu_clock_writes=False,
        pmic_power_register_writes=False, native_rsb_init=bool(native_rsb_init),
        pmic_interface_mode='RSB 0x7c; hardware 0x3a3 assigned runtime 0x2d' if native_rsb_init else None,
        pmic_capture_point='after-native-rsb-transport-init' if native_rsb_init else 'existing-firmware-rsb',
        clock_reset_mux_writes=False, storage_writes=False,
        rsb_transport=('Working native reset/mode/runtime-address sequence; RD8; idle configuration restore.'
                       if native_rsb_init else 'Existing idle firmware RSB only; RD8; idle configuration restore.'))
    (out / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('--out', type=Path, required=True)
    p.add_argument('--native-rsb-init', action='store_true',
                   help='explicit owner-approved native PMIC interface initialization; no power-setting writes')
    args = p.parse_args()
    print(json.dumps(build(args.out, native_rsb_init=args.native_rsb_init), indent=2))
