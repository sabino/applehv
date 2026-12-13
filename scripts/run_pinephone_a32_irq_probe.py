#!/usr/bin/env python3
"""Build/run an original AArch32 timer IRQ guest in the partial A64 QEMU machine."""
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
SOURCE = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def image_valid(image):
    if len(image) < 64:
        return False
    offset, size, flags = struct.unpack_from('<QQQ', image, 8)
    return (image[56:60] == b'ARM\x64' and offset == 0x80000 and
            size == len(image) and flags == 8)


def serial_valid(output, delivery='irq'):
    if delivery not in ('irq', 'fiq'):
        raise ValueError('delivery must be irq or fiq')
    route = delivery.upper()
    lines = output.splitlines()
    required = (f'APPLEHV_PINEPHONE_A32_{route}_PROBE '
                f'v{1 if delivery == "fiq" else 3}',
                'CPSR=0x000001d3', 'MMIO_DESCRIPTOR=0x01c10416',
                f'{route}_ID=0x0000001e',
                'A32_TIMEBASE_PASS',
                f'A32_TIMER_{route}_PASS')
    if not all(lines.count(line) == 1 for line in required):
        return False
    if any('FAIL' in line or 'FAULT' in line for line in lines):
        return False
    prefixes = ('CPSR=', 'FDT=', 'MMU_SCTLR=', 'MMIO_DESCRIPTOR=',
                'GICD_TYPER=', 'CNTFRQ=', 'TIMEBASE_START=',
                'TIMEBASE_END=', f'TIMEBASE_{route}=', f'{route}_ID=')
    if delivery == 'fiq':
        prefixes += ('GICC_CTLR=',)
    for prefix in prefixes:
        if sum(line.startswith(prefix) for line in lines) != 1:
            return False
    try:
        gic = int(next(line[11:] for line in lines
                       if line.startswith('GICD_TYPER=')), 16)
        sctlr = int(next(line[10:] for line in lines
                         if line.startswith('MMU_SCTLR=')), 16)
        frequency = int(next(line[7:] for line in lines
                             if line.startswith('CNTFRQ=')), 16)
        if delivery == 'fiq':
            gicc = int(next(line[10:] for line in lines
                            if line.startswith('GICC_CTLR=')), 16)
            if (gicc & 9) != 9:
                return False
        def counter(prefix):
            value = next(line[len(prefix):] for line in lines
                         if line.startswith(prefix))
            high, low = value.split(':')
            if len(high) != 10 or len(low) != 10:
                raise ValueError('invalid timebase width')
            return (int(high, 16) << 32) | int(low, 16)
        start = counter('TIMEBASE_START=')
        end = counter('TIMEBASE_END=')
        interrupt = counter(f'TIMEBASE_{route}=')
        return ((sctlr & 0x1005) == 1 and gic != 0 and
                1000 <= frequency <= 1000000000 and start < end < interrupt)
    except (ValueError, StopIteration):
        return False


def run(qemu, dtb, out, timeout=10, delivery='irq'):
    if delivery not in ('irq', 'fiq'):
        raise ValueError('delivery must be irq or fiq')
    qemu, dtb = qemu.resolve(strict=True), dtb.resolve(strict=True)
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tool = {name: shutil.which(name) for name in
            ('clang', 'ld.lld', 'llvm-objcopy')}
    report = {'schema_version': 1, 'passed': False, 'apple_executed': False,
              'interrupt_delivery': delivery,
              'physical_pinephone_executed': False,
              'complete_pinephone_machine': False,
              'source_sha256': {str(p.relative_to(ROOT)): digest(p)
                                for p in sorted(SOURCE.iterdir()) if p.is_file()},
              'qemu_sha256': digest(qemu), 'dtb_sha256': digest(dtb),
              'commands': []}
    if not all(tool.values()):
        report['error'] = 'clang, ld.lld and llvm-objcopy are required'
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
        return report

    def command(argv):
        report['commands'].append([str(item) for item in argv])
        subprocess.run(argv, cwd=out, check=True, capture_output=True, text=True)

    try:
        common = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-builtin',
                  '-fno-stack-protector', '-fno-pic', '-O2', '-Wall', '-Wextra',
                  '-Werror']
        for name in ('a32.S', 'timebase.S', 'probe.c'):
            command([tool['clang'], '--target=armv8a-none-eabi', '-marm',
                     *common,
                     *(['-DAPPLEHV_FIQ_PROBE'] if delivery == 'fiq' else []),
                     '-c', SOURCE / name, '-o', out / (name + '.o')])
        command([tool['ld.lld'], '-T', SOURCE / 'a32.ld', '-o', out / 'a32.elf',
                 out / 'a32.S.o', out / 'timebase.S.o', out / 'probe.c.o'])
        command([tool['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
                 out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n'
                                    '.incbin "a32.bin"\n')
        for name, source in (('start', SOURCE / 'start.S'),
                             ('blob', out / 'blob.S')):
            command([tool['clang'], '--target=aarch64-none-elf', *common,
                     '-c', source, '-o', out / (name + '.o')])
        elf, image = out / 'probe.elf', out / 'Image'
        command([tool['ld.lld'], '-T', SOURCE / 'link.ld', '-o', elf,
                 out / 'start.o', out / 'blob.o'])
        command([tool['llvm-objcopy'], '-O', 'binary', elf, image])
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
                    if (f'A32_TIMER_{delivery.upper()}_PASS' in output or
                            f'A32_{delivery.upper()}_PROBE_FAIL' in output or
                            'A32_IRQ_PROBE_FAULT' in output or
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
        report['serial_valid'] = serial_valid(report['serial'], delivery)
        report['passed'] = report['serial_valid'] and report['stopped_by_runner']
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
        report['stderr'] = getattr(error, 'stderr', None)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--delivery', choices=('irq', 'fiq'), default='irq')
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out, delivery=args.delivery)
    print(json.dumps({key: value for key, value in result.items()
                      if key not in ('commands',)}, indent=2))
    sys.exit(0 if result['passed'] else 1)
