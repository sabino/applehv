#!/usr/bin/env python3
"""Build and run an original A64 EL1 timer/GIC diagnostic in partial QEMU."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/pinephone-irq-probe'


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def image_valid(image):
    if len(image) < 64:
        return False
    offset, size, flags = struct.unpack_from('<QQQ', image, 8)
    return (image[56:60] == b'ARM\x64' and offset == 0x80000 and
            size == len(image) and flags == 8)


def serial_valid(output):
    lines = output.splitlines()
    required = ('APPLEHV_PINEPHONE_IRQ_PROBE v1',
                'EL=0x0000000000000004',
                'IRQ_ID=0x000000000000001e', 'EL1_TIMER_IRQ_PASS')
    if not all(lines.count(line) == 1 for line in required):
        return False
    for prefix in ('EL=', 'FDT=', 'GICD_TYPER=', 'CNTFRQ=', 'IRQ_ID='):
        if len([line for line in lines if line.startswith(prefix)]) != 1:
            return False
    if any('FAIL' in line or 'TIMEOUT' in line or 'FAULT' in line for line in lines):
        return False
    try:
        gic = next(line.split('=', 1)[1] for line in lines
                   if line.startswith('GICD_TYPER='))
        frequency = next(line.split('=', 1)[1] for line in lines
                         if line.startswith('CNTFRQ='))
        return int(gic, 16) != 0 and int(frequency, 16) >= 1000
    except ValueError:
        return False


def run(qemu, dtb, out, timeout=10):
    qemu, dtb = qemu.resolve(strict=True), dtb.resolve(strict=True)
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    compiler = shutil.which('clang')
    linker = shutil.which('ld.lld')
    objcopy = shutil.which('llvm-objcopy')
    report = {'schema_version': 1, 'passed': False, 'apple_executed': False,
              'physical_pinephone_executed': False,
              'complete_pinephone_machine': False,
              'source_sha256': {str(p.relative_to(ROOT)): sha256(p)
                                for p in sorted(SOURCE.iterdir()) if p.is_file()},
              'qemu_sha256': sha256(qemu), 'dtb_sha256': sha256(dtb),
              'commands': []}
    if not all((compiler, linker, objcopy)):
        report['error'] = 'clang, ld.lld and llvm-objcopy are required'
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
        return report

    def command(argv):
        report['commands'].append([str(item) for item in argv])
        subprocess.run(argv, cwd=out, check=True, capture_output=True, text=True)

    try:
        flags = [compiler, '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                 '-ffreestanding', '-fno-builtin', '-fpie', '-fno-stack-protector',
                 '-mgeneral-regs-only', '-O2', '-Wall', '-Wextra', '-Werror']
        for name in ('start.S', 'probe.c'):
            command([*flags, '-c', SOURCE / name, '-o', out / (name + '.o')])
        elf, image = out / 'probe.elf', out / 'Image'
        command([linker, '-T', SOURCE / 'link.ld', '-o', elf,
                 out / 'start.S.o', out / 'probe.c.o'])
        command([objcopy, '-O', 'binary', elf, image])
        binary = image.read_bytes()
        report['image_header_valid'] = image_valid(binary)
        report['image_sha256'] = hashlib.sha256(binary).hexdigest()
        report['image_size'] = len(binary)
        if not report['image_header_valid']:
            raise ValueError('Invalid AArch64 Image header')

        argv = [str(qemu), '-M',
                'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
                '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
                '-monitor', 'none', '-nic', 'none', '-no-reboot',
                '-kernel', str(image), '-dtb', str(dtb)]
        report['commands'].append(argv)
        with (out / 'stdout.txt').open('wb') as stdout, (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + timeout
                while True:
                    output = ((out / 'uart0.txt').read_text()
                              if (out / 'uart0.txt').exists() else '')
                    if ('EL1_TIMER_IRQ_PASS' in output or
                            'IRQ_PROBE_FAIL' in output or
                            'IRQ_PROBE_TIMEOUT' in output or
                            'IRQ_PROBE_FAULT' in output or
                            process.poll() is not None or time.monotonic() > deadline):
                        break
                    time.sleep(.02)
                report['stopped_by_runner'] = process.poll() is None
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)
        report['serial'] = ((out / 'uart0.txt').read_text()
                            if (out / 'uart0.txt').exists() else '')
        report['serial_valid'] = serial_valid(report['serial'])
        report['passed'] = report['serial_valid'] and report['stopped_by_runner']
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out)
    print(json.dumps({key: value for key, value in result.items()
                      if key not in ('commands',)}, indent=2))
    sys.exit(0 if result['passed'] else 1)
