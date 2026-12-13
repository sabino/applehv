#!/usr/bin/env python3
"""Build and run an original AArch32 MMC0 sector/IRQ probe on partial QEMU."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.run_pinephone_a32_irq_probe import image_valid  # noqa: E402

WORK = ROOT / 'work'
COMMON = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
PROBE = ROOT / 'platform/baremetal/pinephone-a32-mmc-probe'
SOURCE = PROBE / 'probe.c'
SECTOR_OFFSET = 0x100000
SECTOR_BYTES = bytes(range(256)) * 2
CARD_BYTES = 64 * 1024 * 1024
BLOCK_BYTES = 512
CARD_LAST_LBA = CARD_BYTES // BLOCK_BYTES - 1


def synthetic_gpt():
    """Return a deterministic primary/backup GPT around one synthetic partition."""
    mbr = bytearray(BLOCK_BYTES)
    struct.pack_into('<B3sB3sII', mbr, 446, 0, b'\x00\x02\x00', 0xee,
                     b'\xff\xff\xff', 1, CARD_LAST_LBA)
    mbr[510:512] = b'\x55\xaa'
    entries = bytearray(128 * 128)
    entries[0:16] = b'\x11' * 16
    entries[16:32] = b'\x22' * 16
    struct.pack_into('<QQQ', entries, 32, 2048, 4095, 0)
    name = 'AppleHV synthetic'.encode('utf-16le')
    entries[56:56 + len(name)] = name
    entry_crc = zlib.crc32(entries)

    def header(my_lba, alternate_lba, entries_lba):
        block = bytearray(BLOCK_BYTES)
        struct.pack_into('<8sIIIIQQQQ16sQIII', block, 0, b'EFI PART',
                         0x00010000, 92, 0, 0, my_lba, alternate_lba,
                         34, CARD_LAST_LBA - 33, b'\x33' * 16,
                         entries_lba, 128, 128, entry_crc)
        struct.pack_into('<I', block, 16, zlib.crc32(block[:92]))
        return bytes(block)

    return (bytes(mbr), header(1, CARD_LAST_LBA, 2), bytes(entries),
            header(CARD_LAST_LBA, 1, CARD_LAST_LBA - 32), entry_crc)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def serial_valid(output):
    lines = output.splitlines()
    if any('FAIL' in line or 'FAULT' in line for line in lines):
        return False
    if lines.count('APPLEHV_PINEPHONE_A32_MMC0_PROBE v2') != 1 or \
            lines.count('MMC0_SECTOR_PASS') != 1 or \
            lines.count('A32_MMC0_GPT_PASS') != 1:
        return False
    names = ('CPSR', 'FDT', 'MMU_SCTLR', 'MMC0_STATUS', 'MMC0_RCA',
             'MMC0_FIRST', 'MMC0_LAST', 'MMC0_MISMATCH_WORDS',
             'GPT_HEADER_CRC', 'GPT_COMPUTED_CRC', 'GPT_HEADER_VALID',
             'GPT_ENTRY_FIRST_LBA', 'GPT_ENTRY_LAST_LBA', 'GPT_ENTRY_VALID')
    fields = {}
    try:
        for name in names:
            values = [line.partition('=')[2] for line in lines
                      if line.startswith(name + '=')]
            if len(values) != 1 or len(values[0]) != 10 or not values[0].startswith('0x'):
                return False
            fields[name] = int(values[0], 16)
        repeated = {}
        for name in ('MMC0_IRQ_ID', 'MMC0_COMMAND_STATUS', 'MMC0_DATA_STATUS'):
            values = [line.partition('=')[2] for line in lines
                      if line.startswith(name + '=')]
            if len(values) != 3 or any(len(v) != 10 or not v.startswith('0x')
                                       for v in values):
                return False
            repeated[name] = [int(value, 16) for value in values]
    except ValueError:
        return False
    return (fields['CPSR'] & 0x1ff == 0x1d3 and
            fields['FDT'] != 0 and fields['MMU_SCTLR'] & 1 == 1 and
            fields['MMC0_STATUS'] & 0x100 != 0 and fields['MMC0_RCA'] != 0 and
            repeated['MMC0_IRQ_ID'] == [92] * 3 and
            all(value & 0x6 == 0x4 for value in repeated['MMC0_COMMAND_STATUS']) and
            fields['MMC0_FIRST'] == 0x03020100 and
            fields['MMC0_LAST'] == 0xfffefdfc and
            fields['MMC0_MISMATCH_WORDS'] == 0 and
            all(value & 0x8 != 0 for value in repeated['MMC0_DATA_STATUS']) and
            fields['GPT_HEADER_CRC'] == fields['GPT_COMPUTED_CRC'] and
            fields['GPT_HEADER_VALID'] == 1 and
            fields['GPT_ENTRY_FIRST_LBA'] == 2048 and
            fields['GPT_ENTRY_LAST_LBA'] == 4095 and
            fields['GPT_ENTRY_VALID'] == 1)


def run(qemu, dtb, out, timeout=10, corrupt_card=False, corrupt_gpt=False,
        corrupt_entry=False):
    out = out.resolve()
    if WORK.resolve() not in out.parents:
        raise ValueError('Evidence output must be under ignored work/')
    out.mkdir(parents=True, exist_ok=False)
    qemu, dtb = qemu.resolve(strict=True), dtb.resolve(strict=True)
    sources = [COMMON / name for name in
               ('a32.ld', 'link.ld', 'start.S')] + [
                   PROBE / 'a32.S', PROBE / 'mmc_transport.c',
                   PROBE / 'mmc_transport.h', SOURCE]
    report = {'schema_version': 1, 'passed': False, 'apple_executed': False,
              'cpu_executed': False, 'physical_pinephone_executed': False,
              'complete_pinephone_machine': False, 'synthetic_card': True,
              'corrupt_card': corrupt_card, 'corrupt_gpt': corrupt_gpt,
              'corrupt_entry': corrupt_entry,
              'source_sha256': {str(path.relative_to(ROOT)): digest(path.read_bytes())
                                for path in sources},
              'qemu_sha256': digest(qemu.read_bytes()),
              'dtb_sha256': digest(dtb.read_bytes()), 'commands': []}
    tool = {name: shutil.which(name) for name in
            ('clang', 'ld.lld', 'llvm-objcopy')}
    if not all(tool.values()):
        report['error'] = 'clang, ld.lld and llvm-objcopy are required'
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
        return report

    def command(argv):
        report['commands'].append([str(part) for part in argv])
        subprocess.run(argv, cwd=out, check=True, capture_output=True, text=True)

    try:
        common = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-builtin',
                  '-fno-stack-protector', '-fno-pic', '-O2', '-Wall', '-Wextra',
                  '-Werror']
        for name, path in (('a32', PROBE / 'a32.S'),
                           ('transport', PROBE / 'mmc_transport.c'),
                           ('probe', SOURCE)):
            command([tool['clang'], '--target=armv8a-none-eabi', '-marm',
                     '-mfloat-abi=soft',
                     *common, '-c', path, '-o', out / (name + '.o')])
        command([tool['ld.lld'], '-T', COMMON / 'a32.ld', '-o', out / 'a32.elf',
                 out / 'a32.o', out / 'probe.o', out / 'transport.o'])
        command([tool['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
                 out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n'
                                    '.incbin "a32.bin"\n')
        for name, path in (('start', COMMON / 'start.S'),
                           ('blob', out / 'blob.S')):
            command([tool['clang'], '--target=aarch64-none-elf', *common,
                     '-c', path, '-o', out / (name + '.o')])
        command([tool['ld.lld'], '-T', COMMON / 'link.ld', '-o', out / 'probe.elf',
                 out / 'start.o', out / 'blob.o'])
        command([tool['llvm-objcopy'], '-O', 'binary', out / 'probe.elf',
                 out / 'Image'])
        image = (out / 'Image').read_bytes()
        report['image_sha256'] = digest(image)
        report['image_header_valid'] = image_valid(image)
        if not report['image_header_valid']:
            raise ValueError('Invalid AArch64 Image header')

        card = out / 'synthetic-sd.img'
        mbr, primary, entries, backup, entry_crc = synthetic_gpt()
        with card.open('xb') as handle:
            handle.truncate(CARD_BYTES)
            handle.seek(0)
            handle.write(mbr)
            handle.write(primary)
            handle.write(entries)
            handle.seek((CARD_LAST_LBA - 32) * BLOCK_BYTES)
            handle.write(entries)
            handle.write(backup)
            handle.seek(SECTOR_OFFSET)
            handle.write(SECTOR_BYTES)
            if corrupt_card:
                handle.seek(SECTOR_OFFSET + 7)
                handle.write(b'\x99')
            if corrupt_gpt:
                handle.seek(BLOCK_BYTES + 56)
                handle.write(b'\x99')
            if corrupt_entry:
                handle.seek(2 * BLOCK_BYTES + 32)
                handle.write(b'\x01')
        report['card_bytes'] = CARD_BYTES
        report['sector_offset'] = SECTOR_OFFSET
        report['expected_sector_sha256'] = digest(SECTOR_BYTES)
        report['primary_gpt_header_sha256'] = digest(primary)
        report['partition_entries_crc32'] = f'{entry_crc:08x}'
        report['card_sha256'] = digest(card.read_bytes())
        argv = [str(qemu), '-M',
                'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
                '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
                '-monitor', 'none', '-nic', 'none', '-no-reboot',
                '-kernel', str(out / 'Image'), '-dtb', str(dtb),
                '-drive', f'if=sd,format=raw,file={card}']
        report['commands'].append(argv)
        with (out / 'stdout.txt').open('wb') as stdout, \
                (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + timeout
                while True:
                    output = ((out / 'uart0.txt').read_text()
                              if (out / 'uart0.txt').exists() else '')
                    if ('A32_MMC0_GPT_PASS' in output or 'MMC0_FAIL' in output or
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
    parser.add_argument('--corrupt-card', action='store_true')
    parser.add_argument('--corrupt-gpt', action='store_true')
    parser.add_argument('--corrupt-entry', action='store_true')
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out,
                 corrupt_card=args.corrupt_card, corrupt_gpt=args.corrupt_gpt,
                 corrupt_entry=args.corrupt_entry)
    print(json.dumps({key: value for key, value in result.items()
                      if key not in ('commands',)}, indent=2))
    sys.exit(0 if result['passed'] else 1)
