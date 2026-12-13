#!/usr/bin/env python3
"""Build a Linux Image-shaped early boot probe and run it on QEMU virt.

The same Image is a PinePhone U-Boot handoff candidate, not a physical result.
No Apple input, removable medium, block device or host configuration is used.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/arm64-boot-probe'


def validate_image(image):
    if len(image) < 64:
        return False
    offset, size, flags = struct.unpack_from('<QQQ', image, 8)
    return (image[56:60] == b'ARM\x64' and offset == 0x80000 and
            size == len(image) and flags == 8)


def validate_output(output):
    lines = output.splitlines()
    required = ('APPLEHV_ARM64_BOOT_PROBE v1', 'BOARD=QEMU_VIRT',
                'CURRENT_EL=0x0000000000000008', 'BOOT_PROBE_PASS')
    return (all(lines.count(line) == 1 for line in required) and
            not any(line.startswith('BOARD=PINEPHONE') for line in lines) and
            len([line for line in lines if line.startswith('MIDR=')]) == 1 and
            len([line for line in lines if line.startswith('MPIDR=')]) == 1 and
            len([line for line in lines if line.startswith('FDT=')]) == 1)


def run(command, out, commands):
    commands.append([str(x) for x in command])
    subprocess.run(command, cwd=out, check=True, capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path,
                        help='new output directory; existing paths are refused')
    args = parser.parse_args()
    tools = {name: shutil.which(name) for name in
             ('clang', 'ld.lld', 'llvm-objcopy', 'qemu-system-aarch64')}
    missing = [name for name, path in tools.items() if not path]
    if missing:
        parser.error('Missing tools: ' + ', '.join(missing))
    out = args.out.resolve()
    try:
        out.mkdir(parents=True, exist_ok=False)
    except FileExistsError:
        parser.error('Output already exists; select a new --out path')
    report = {'schema_version': 1, 'passed': False, 'qemu_machine': 'virt-11.1',
              'qemu_cpu': 'cortex-a53', 'apple_executed': False,
              'pinephone_executed': False, 'pinephone_machine_emulated': False,
              'source_sha256': {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
                                for p in sorted(SOURCE.iterdir()) if p.is_file()},
              'commands': []}
    try:
        common = [tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                  '-ffreestanding', '-fno-builtin', '-fpie', '-fno-stack-protector',
                  '-mgeneral-regs-only', '-O2', '-Wall', '-Wextra', '-Werror']
        for name in ('start.S', 'probe.c'):
            run([*common, '-c', SOURCE / name, '-o', out / (name + '.o')],
                out, report['commands'])
        elf = out / 'probe.elf'
        image = out / 'Image'
        run([tools['ld.lld'], '-T', SOURCE / 'link.ld', '-o', elf,
             out / 'start.S.o', out / 'probe.c.o'], out, report['commands'])
        run([tools['llvm-objcopy'], '-O', 'binary', elf, image], out, report['commands'])
        data = image.read_bytes()
        report['image_header_valid'] = validate_image(data)
        report['image_sha256'] = hashlib.sha256(data).hexdigest()
        report['image_size'] = len(data)
        if not report['image_header_valid']:
            raise ValueError('Invalid AArch64 Image header')
        command = [tools['qemu-system-aarch64'], '-M', 'virt-11.1,virtualization=on,secure=off',
                   '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
                   '-display', 'none', '-serial', 'stdio', '-monitor', 'none',
                   '-nic', 'none', '-no-reboot', '-kernel', str(image)]
        report['commands'].append(command)
        with subprocess.Popen(command, cwd=out, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True) as process:
            try:
                stdout, stderr = process.communicate(timeout=3)
                report['stopped_by_runner'] = False
            except subprocess.TimeoutExpired:
                process.terminate()
                stdout, stderr = process.communicate(timeout=2)
                report['stopped_by_runner'] = True
        (out / 'serial.txt').write_text(stdout)
        (out / 'stderr.txt').write_text(stderr)
        report['serial_valid'] = validate_output(stdout)
        report['passed'] = report['serial_valid'] and report['stopped_by_runner']
        print(stdout, end='')
    except (OSError, ValueError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
        report['stderr'] = getattr(error, 'stderr', None)
        print(error, file=sys.stderr)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('ARM64 boot probe:', 'PASS' if report['passed'] else 'FAIL', '|', out)
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
