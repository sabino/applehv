#!/usr/bin/env python3
"""Exercise synthetic MMC0 write/read persistence across separate QEMU boots."""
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
sys.path.insert(0, str(ROOT))
from scripts.run_pinephone_a32_irq_probe import image_valid  # noqa: E402
from scripts.run_pinephone_a32_mmc_probe import run as run_read_probe  # noqa: E402

WORK = ROOT / 'work'
COMMON = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
PROBE = ROOT / 'platform/baremetal/pinephone-a32-mmc-probe'
WRITE_OFFSET = 0x400000
PATTERN = b''.join(struct.pack('<I', 0x5a00cafe ^ (i * 0x01010101))
                   for i in range(128))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def sector(card):
    with card.open('rb') as stream:
        stream.seek(WRITE_OFFSET)
        return stream.read(512)


def expected_replacement_digest(card):
    """Hash the fixture as if only the designated sector had been written."""
    sha = hashlib.sha256()
    with card.open('rb') as stream:
        remaining = WRITE_OFFSET
        while remaining:
            chunk = stream.read(min(1024 * 1024, remaining))
            if not chunk:
                raise ValueError('Synthetic card ends before the write sector')
            sha.update(chunk)
            remaining -= len(chunk)
        if len(stream.read(512)) != 512:
            raise ValueError('Synthetic card has an incomplete write sector')
        sha.update(PATTERN)
        while chunk := stream.read(1024 * 1024):
            sha.update(chunk)
    return sha.hexdigest()


def build(mode, out, commands):
    tools = {name: shutil.which(name) for name in
             ('clang', 'ld.lld', 'llvm-objcopy')}
    if not all(tools.values()):
        raise RuntimeError('clang, ld.lld and llvm-objcopy are required')

    def command(argv):
        commands.append([str(value) for value in argv])
        subprocess.run(argv, cwd=out, capture_output=True, text=True,
                       check=True)

    common = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-builtin',
              '-fno-stack-protector', '-fno-pic', '-O2', '-Wall', '-Wextra',
              '-Werror']
    for name, path in (('a32', PROBE / 'a32.S'),
                       ('transport', PROBE / 'mmc_transport.c'),
                       ('probe', PROBE / 'probe.c')):
        flags = ['-DMMC_WRITE_PROBE' if mode == 'write'
                 else '-DMMC_VERIFY_ONLY'] if name == 'probe' else []
        command([tools['clang'], '--target=armv8a-none-eabi', '-marm',
                 '-mfloat-abi=soft', *common, *flags, '-c', path,
                 '-o', out / (name + '.o')])
    command([tools['ld.lld'], '-T', COMMON / 'a32.ld', '-o', out / 'a32.elf',
             out / 'a32.o', out / 'probe.o', out / 'transport.o'])
    command([tools['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
             out / 'a32.bin'])
    (out / 'blob.S').write_text('.section .a32_blob, "a"\n'
                                '.incbin "a32.bin"\n')
    for name, path in (('start', COMMON / 'start.S'),
                       ('blob', out / 'blob.S')):
        command([tools['clang'], '--target=aarch64-none-elf', *common,
                 '-c', path, '-o', out / (name + '.o')])
    command([tools['ld.lld'], '-T', COMMON / 'link.ld', '-o', out / 'probe.elf',
             out / 'start.o', out / 'blob.o'])
    command([tools['llvm-objcopy'], '-O', 'binary', out / 'probe.elf',
             out / 'Image'])
    if not image_valid((out / 'Image').read_bytes()):
        raise ValueError('Invalid AArch64 Image header')
    return out / 'Image'


def valid_serial(mode, serial):
    lines = serial.splitlines()
    header = ('APPLEHV_PINEPHONE_A32_MMC0_WRITE_PROBE v1' if mode == 'write'
              else 'APPLEHV_PINEPHONE_A32_MMC0_VERIFY_PROBE v1')
    terminal_markers = {'before': 'MMC0_FAIL_PERSISTED',
                        'write': 'MMC0_WRITE_READ_PASS',
                        'after': 'MMC0_PERSISTED_PASS'}
    expected = terminal_markers[mode]
    if any(line in terminal_markers.values() and line != expected
           for line in lines):
        return False
    if lines.count(header) != 1 or lines.count(expected) != 1 or any(
            'FAIL' in line and line != expected for line in lines):
        return False
    interrupts = 5 if mode == 'write' else 1
    fields = {
        'MMC0_IRQ_ID': ['0x0000005c'] * interrupts,
        'MMC0_COMMAND_STATUS': ['0x00000004'] * interrupts,
        'MMC0_DATA_STATUS': ['0x0000000c'] * (4 if mode == 'write' else 1),
        'MMC0_WRITE_STATUS': ['0x0000000c'] if mode == 'write' else [],
        'MMC0_WRITTEN_MISMATCH_WORDS': ['0x00000080' if mode == 'before'
                                         else '0x00000000'],
    }
    for name, values in fields.items():
        if [line.partition('=')[2] for line in lines
                if line.startswith(name + '=')] != values:
            return False
    if mode == 'write' and lines.count('A32_MMC0_GPT_PASS') != 1:
        return False
    return True


def guest(qemu, dtb, image, card, out, mode, timeout=10):
    out.mkdir(parents=True, exist_ok=False)
    argv = [str(qemu), '-M',
            'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
            '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
            '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
            '-monitor', 'none', '-nic', 'none', '-no-reboot', '-kernel', str(image),
            '-dtb', str(dtb), '-drive', f'if=sd,format=raw,file={card}']
    with (out / 'stdout.txt').open('wb') as stdout, \
            (out / 'stderr.txt').open('wb') as stderr:
        process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
        try:
            deadline = time.monotonic() + timeout
            marker = {'before': 'MMC0_FAIL_PERSISTED',
                      'write': 'MMC0_WRITE_READ_PASS',
                      'after': 'MMC0_PERSISTED_PASS'}[mode]
            while process.poll() is None and time.monotonic() < deadline:
                path = out / 'uart0.txt'
                output = path.read_text() if path.exists() else ''
                if marker in output or 'MMC0_FAIL' in output:
                    break
                time.sleep(.02)
            stopped = process.poll() is None
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
    serial = (out / 'uart0.txt').read_text() if (out / 'uart0.txt').exists() else ''
    return {'mode': mode, 'passed': valid_serial(mode, serial) and stopped,
            'stopped_by_runner': stopped, 'serial': serial, 'command': argv}


def run(qemu, dtb, out):
    out = out.resolve()
    if WORK.resolve() not in out.parents:
        raise ValueError('Evidence output must be under ignored work/')
    qemu, dtb = qemu.resolve(strict=True), dtb.resolve(strict=True)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False, 'synthetic_sd_card': True,
              'apple_executed': False, 'physical_pinephone_executed': False,
              'xnu_root_mounted': False, 'qemu_sha256': digest(qemu),
              'dtb_sha256': digest(dtb), 'write_offset': WRITE_OFFSET,
              'expected_sector_sha256': hashlib.sha256(PATTERN).hexdigest(),
              'source_sha256': {str(path.relative_to(ROOT)): digest(path)
                                for path in (Path(__file__).resolve(),
                                             COMMON / 'start.S',
                                             COMMON / 'link.ld',
                                             COMMON / 'a32.ld',
                                             PROBE / 'a32.S',
                                             PROBE / 'probe.c',
                                             PROBE / 'mmc_transport.c',
                                             PROBE / 'mmc_transport.h')},
              'commands': []}
    try:
        baseline = run_read_probe(qemu, dtb, out / 'baseline')
        report['baseline_passed'] = baseline['passed']
        if not baseline['passed']:
            raise RuntimeError('Read/GPT baseline failed')
        card = out / 'baseline/synthetic-sd.img'
        report['before_sector_sha256'] = hashlib.sha256(sector(card)).hexdigest()
        report['before_card_sha256'] = digest(card)
        report['expected_after_card_sha256'] = expected_replacement_digest(card)
        # Keep each compiled mode and each QEMU boot in its own output path.
        write_dir = out / 'write-build'
        write_dir.mkdir()
        write_image = build('write', write_dir, report['commands'])
        verify_dir = out / 'verify-build'
        verify_dir.mkdir()
        verify_image = build('verify', verify_dir, report['commands'])
        report['write_image_sha256'] = digest(write_image)
        report['verify_image_sha256'] = digest(verify_image)
        before = guest(qemu, dtb, verify_image, card, out / 'before', 'before')
        report['before'] = before
        report['card_unchanged_before_write'] = digest(card) == report['before_card_sha256']
        writer = guest(qemu, dtb, write_image, card, out / 'write', 'write')
        report['write'] = writer
        report['host_sector_matches'] = sector(card) == PATTERN
        report['actual_after_card_sha256'] = digest(card)
        report['only_target_sector_changed'] = (
            report['actual_after_card_sha256'] == report['expected_after_card_sha256'])
        after = guest(qemu, dtb, verify_image, card, out / 'after', 'after')
        report['after'] = after
        report['card_unchanged_after_reboot'] = digest(card) == report['actual_after_card_sha256']
        report['passed'] = all((baseline['passed'], before['passed'],
                                report['card_unchanged_before_write'],
                                writer['passed'], report['host_sector_matches'],
                                report['only_target_sector_changed'],
                                after['passed'], report['card_unchanged_after_reboot']))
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
    parser.add_argument('--dtb', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out)
    print(json.dumps({key: value for key, value in result.items()
                      if key not in ('commands', 'before', 'write', 'after')},
                     indent=2))
    sys.exit(0 if result['passed'] else 1)
