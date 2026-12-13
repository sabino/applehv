#!/usr/bin/env python3
"""Check A64 WDOG0 whole-system reset with an original synthetic guest."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary


def guest_source(enable):
    return ('.global _start\n_start:\n'
            '    ldr x0, =0x01c20cb4\n'
            '    mov w1, #1\n'
            '    str w1, [x0]\n' +
            ('    str w1, [x0, #4]\n' if enable else '') +
            '1:  wfi\n    b 1b\n')


def run_one(qemu, dtb, reset, guest, output, expect_reset):
    output.mkdir()
    command = [str(qemu), '-M',
               'applehv-pinephone-contract,virtualization=on,secure=on,gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-monitor', 'none',
               '-nic', 'none', '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={guest},addr=0x40080000,force-raw=on']
    start = time.monotonic()
    with (output / 'stdout.txt').open('xb') as stdout, \
            (output / 'stderr.txt').open('xb') as stderr:
        process = subprocess.Popen(command, stdout=stdout, stderr=stderr)
        try:
            process.wait(timeout=4 if expect_reset else 1.5)
            timed_out = False
        except subprocess.TimeoutExpired:
            timed_out = True
            process.kill()
            process.wait()
    elapsed = time.monotonic() - start
    passed = (not timed_out and process.returncode == 0) if expect_reset else timed_out
    return {'expect_reset': expect_reset, 'timed_out': timed_out,
            'returncode': process.returncode, 'elapsed_seconds': elapsed,
            'passed': passed}


def run(qemu, dtb, output, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'phone_touched': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-watchdog-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            control = temporary / 'control.bin'
            arm = temporary / 'arm.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            compile_binary(guest_source(False), 0x40080000, control,
                           clang, objcopy)
            compile_binary(guest_source(True), 0x40080000, arm,
                           clang, objcopy)
            report['control'] = run_one(qemu, dtb, reset, control,
                                        output / 'control', False)
            report['reset'] = run_one(qemu, dtb, reset, arm,
                                      output / 'reset', True)
        report['passed'] = report['control']['passed'] and report['reset']['passed']
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        report['error'] = str(error)
    (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out)
    print(json.dumps(result, indent=2))
    sys.exit(0 if result['passed'] else 1)
