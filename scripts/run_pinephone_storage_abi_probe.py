#!/usr/bin/env python3
"""Build/run an original synthetic AArch32 4A102 callback ABI probe."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.run_pinephone_a32_irq_probe import image_valid  # noqa: E402

WORK = ROOT / 'work'
COMMON = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
PROBE = ROOT / 'platform/baremetal/pinephone-storage-abi-probe'
NATIVE = ROOT / 'platform/native/pinephone-xnu-storage'
SOURCES = (COMMON / 'a32.ld', COMMON / 'link.ld', COMMON / 'start.S',
           COMMON / 'a32.S', PROBE / 'probe.S', PROBE / 'receiver.S',
           PROBE / 'probe.c', NATIVE / 'complete.S', NATIVE / 'complete.h')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def serial_valid(serial):
    lines = serial.splitlines()
    exact = {
        'APPLEHV_PINEPHONE_STORAGE_ABI_PROBE v1': 1,
        'CPSR=0x000001d3': 1,
        'MMIO_DESCRIPTOR=0x01c10416': 1,
        'BRIDGE_TARGET=0x11223344': 1,
        'BRIDGE_PARAMETER=0x55667788': 1,
        'BRIDGE_STATUS=0x89abcdef': 1,
        'BRIDGE_ACTUAL_LO=0x9abcdef0': 1,
        'BRIDGE_ACTUAL_HI=0x12345678': 1,
        'BRIDGE_R9=0x13579bdf': 1,
        'BRIDGE_VALUES_OK=0x00000001': 1,
        'BRIDGE_R9_PRESERVED=0x00000001': 1,
        'THUMB_TARGET=0x11223344': 1,
        'THUMB_PARAMETER=0x55667788': 1,
        'THUMB_STATUS=0x89abcdef': 1,
        'THUMB_ACTUAL_LO=0x9abcdef0': 1,
        'THUMB_ACTUAL_HI=0x12345678': 1,
        'THUMB_R9=0x0badc0de': 1,
        'THUMB_VALUES_OK=0x00000001': 1,
        'THUMB_R9_PRESERVED=0x00000001': 1,
        'NULL_ACTION_NOOP=0x00000001': 1,
        'EABI_DIRECT_ACTUAL_LO=0xdeadbeef': 1,
        'EABI_DIRECT_ACTUAL_HI=0x9abcdef0': 1,
        'EABI_NEGATIVE_MISMATCH=0x00000001': 1,
        'A32_STORAGE_ABI_PASS': 1,
    }
    if any(lines.count(line) != count for line, count in exact.items()):
        return False
    # Reject a correct field plus a contradictory duplicate under the same key.
    for line in exact:
        if '=' not in line:
            continue
        key = line.partition('=')[0]
        values = [item for item in lines if item.startswith(key + '=')]
        if len(values) != 1 or values[0] != line:
            return False
    if any('FAIL' in line or 'FAULT' in line for line in lines):
        return False
    fdt = [line for line in lines if line.startswith('FDT=')]
    mmu = [line for line in lines if line.startswith('MMU_SCTLR=')]
    if len(fdt) != 1 or len(mmu) != 1:
        return False
    try:
        fdt_value = int(fdt[0][4:], 16)
        sctlr = int(mmu[0][10:], 16)
    except ValueError:
        return False
    return fdt_value != 0 and (sctlr & 1) == 1


def run(qemu, dtb, out, timeout=10):
    if not 1 <= timeout <= 30:
        raise ValueError('Probe timeout must be 1–30 seconds')
    qemu, dtb = qemu.resolve(strict=True), dtb.resolve(strict=True)
    out = out.resolve()
    if WORK.resolve() not in out.parents:
        raise ValueError('Evidence output must be under ignored work/')
    out.mkdir(parents=True, exist_ok=False)
    report = {
        'schema_version': 1, 'passed': False,
        'measured_4a102_callback_abi': True,
        'synthetic_callback_only': True, 'apple_executed': False,
        'physical_pinephone_executed': False,
        'complete_pinephone_machine': False,
        'timeout_seconds': timeout,
        'source_sha256': {str(path.relative_to(ROOT)): digest(path)
                          for path in SOURCES} | {
                              'scripts/run_pinephone_storage_abi_probe.py': digest(Path(__file__))
                          },
        'qemu_sha256': digest(qemu), 'dtb_sha256': digest(dtb),
        'commands': [],
    }
    tools = {name: shutil.which(name) for name in
             ('clang', 'ld.lld', 'llvm-objcopy')}
    if not all(tools.values()):
        report['error'] = 'clang, ld.lld and llvm-objcopy are required'
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
        return report

    def command(argv):
        report['commands'].append([str(part) for part in argv])
        subprocess.run(argv, cwd=out, check=True, capture_output=True, text=True)

    try:
        common_flags = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-builtin',
                        '-fno-stack-protector', '-fno-pic', '-O2', '-Wall',
                        '-Wextra', '-Werror']
        include = ['-I', NATIVE]
        for name, source in (('a32', COMMON / 'a32.S'),
                             ('probe_asm', PROBE / 'probe.S'),
                             ('receiver', PROBE / 'receiver.S'),
                             ('complete', NATIVE / 'complete.S'),
                             ('probe_c', PROBE / 'probe.c')):
            command([tools['clang'], '--target=armv8a-none-eabi', '-marm',
                     '-mfloat-abi=soft', *common_flags, *include, '-c', source,
                     '-o', out / (name + '.o')])
        command([tools['ld.lld'], '-T', COMMON / 'a32.ld', '-o', out / 'a32.elf',
                 out / 'a32.o', out / 'probe_asm.o', out / 'receiver.o',
                 out / 'complete.o', out / 'probe_c.o'])
        command([tools['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
                 out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n'
                                    '.incbin "a32.bin"\n')
        command([tools['clang'], '--target=aarch64-none-elf', *common_flags,
                 '-c', COMMON / 'start.S', '-o', out / 'start.o'])
        command([tools['clang'], '--target=aarch64-none-elf', *common_flags,
                 '-c', out / 'blob.S', '-o', out / 'blob.o'])
        command([tools['ld.lld'], '-T', COMMON / 'link.ld', '-o', out / 'probe.elf',
                 out / 'start.o', out / 'blob.o'])
        image = out / 'Image'
        command([tools['llvm-objcopy'], '-O', 'binary', out / 'probe.elf', image])
        image_data = image.read_bytes()
        report['image_sha256'] = hashlib.sha256(image_data).hexdigest()
        report['image_size'] = len(image_data)
        report['image_header_valid'] = image_valid(image_data)
        if not report['image_header_valid']:
            raise ValueError('Invalid AArch64 Image header')

        argv = [str(qemu), '-M',
                'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
                '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
                '-monitor', 'none', '-nic', 'none', '-no-reboot',
                '-kernel', str(image), '-dtb', str(dtb)]
        report['commands'].append(argv)
        with (out / 'stdout.txt').open('wb') as stdout, \
                (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + timeout
                while process.poll() is None and time.monotonic() < deadline:
                    serial_path = out / 'uart0.txt'
                    serial = serial_path.read_text(errors='replace') if serial_path.exists() else ''
                    if ('A32_STORAGE_ABI_PASS' in serial or
                            'STORAGE_ABI_FAIL' in serial):
                        break
                    time.sleep(.02)
                report['stopped_by_runner'] = process.poll() is None
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=5)
        serial_path = out / 'uart0.txt'
        report['serial'] = serial_path.read_text(errors='replace') if serial_path.exists() else ''
        report['serial_valid'] = serial_valid(report['serial'])
        report['cpu_executed'] = bool(report['serial'])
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
    parser.add_argument('--timeout', type=int, default=10)
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out, timeout=args.timeout)
    print(json.dumps({key: value for key, value in result.items()
                      if key not in ('commands',)}, indent=2))
    sys.exit(0 if result['passed'] else 1)
