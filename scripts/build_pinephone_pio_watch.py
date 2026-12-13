#!/usr/bin/env python3
"""Add a read-only PIO transition watch to the pinned 90-second phone timer."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-pio-watch'
BASE = 0xc06d0000
SLOT = 0xc06d9400
LIMIT = 0xc06da400
EXPECTED_SHA = '6ae55cc07043d19c5224500ae9ad59df567e6ada4e53b46d3bd87a9678df3e72'


def sha(blob):
    return hashlib.sha256(blob).hexdigest()


def arm_branch(site, target):
    delta = target - site - 8
    if delta % 4 or not -(1 << 25) <= delta < (1 << 25):
        raise ValueError('ARM branch out of range')
    return (0xea000000 | (delta // 4 & 0xffffff)).to_bytes(4, 'little')


def thumb_bl(site, target):
    delta = (target & ~1) - site - 4
    if delta % 2 or not -(1 << 24) <= delta < (1 << 24):
        raise ValueError('Thumb BL out of range')
    bits = delta & 0x1ffffff
    sign, i1, i2 = (bits >> 24) & 1, (bits >> 23) & 1, (bits >> 22) & 1
    j1, j2 = 1 ^ i1 ^ sign, 1 ^ i2 ^ sign
    return ((0xf000 | (sign << 10) | ((bits >> 12) & 0x3ff))
            .to_bytes(2, 'little') +
            (0xd000 | (j1 << 13) | (j2 << 11) | ((bits >> 1) & 0x7ff))
            .to_bytes(2, 'little'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-timer', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve(strict=False)
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        parser.error('--out must be a new directory under work/')
    source = args.source_timer.read_bytes()
    if len(source) != 0x10000 or sha(source) != EXPECTED_SHA:
        parser.error('source timer does not match the pinned phone bundle')
    if any(source[SLOT - BASE:LIMIT - BASE]):
        parser.error('PIO watch slot is not empty')
    out.mkdir(parents=True)
    linker = out / 'hook.ld'
    linker.write_text(
        f'SECTIONS {{ . = 0x{SLOT:x}; .text : {{ *(.text*) *(.rodata*) '
        f'*(.data*) *(.bss*) }} . = ALIGN(4); pio_watch_end = .; '
        f'/DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) }} }}\n'
        f'ASSERT(pio_watch_end <= 0x{LIMIT:x}, "PIO watch slot overflow")\n')
    flags = ['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
             '-ffreestanding', '-fno-pic', '-fno-stack-protector', '-Os']
    subprocess.run(flags + ['-marm', '-c', str(SOURCE / 'entry.S'),
                            '-o', str(out / 'entry.o')], check=True)
    subprocess.run(flags + ['-mthumb', '-c', str(SOURCE / 'pio_watch.c'),
                            '-o', str(out / 'pio_watch.o')], check=True)
    elf = out / 'pio_watch.elf'
    subprocess.run(['ld.lld', '-T', str(linker), '-o', str(elf),
                    str(out / 'entry.o'), str(out / 'pio_watch.o')], check=True)
    symbols = {}
    for line in subprocess.check_output(['llvm-nm', '-n', str(elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            symbols[fields[2]] = int(fields[0], 16)
    required = ('pio_watch_irq_entry', 'pio_watch_heartbeat_entry',
                'pio_watch_anx_wrapper', 'pio_watch_end')
    if any(name not in symbols for name in required) or symbols['pio_watch_end'] > LIMIT:
        raise ValueError('PIO watch has invalid layout')
    binary = out / 'pio_watch.bin'
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf), str(binary)], check=True)
    hook = binary.read_bytes()
    timer = bytearray(source)
    timer[SLOT - BASE:SLOT - BASE + len(hook)] = hook
    patches = [
        (0xc06d0464, '8b1f00ea', arm_branch(0xc06d0464, symbols['pio_watch_irq_entry'])),
        (0xc06d82b8, 'ff5f2de9', arm_branch(0xc06d82b8, symbols['pio_watch_heartbeat_entry'])),
        (0xc06d8a12, '00f04ef8', thumb_bl(0xc06d8a12, symbols['pio_watch_anx_wrapper'])),
    ]
    for site, old, new in patches:
        offset = site - BASE
        if timer[offset:offset + 4] != bytes.fromhex(old):
            raise ValueError(f'pinned callsite mismatch at {site:#x}')
        timer[offset:offset + 4] = new
    (out / 'timer.bin').write_bytes(timer)
    report = {
        'source_timer_sha256': EXPECTED_SHA,
        'timer_sha256': sha(timer),
        'hook_bytes': len(hook),
        'pio_writes': [],
        'patches': [{'va': hex(site), 'old': old, 'new': new.hex()}
                    for site, old, new in patches],
        'symbols': {k: hex(v) for k, v in symbols.items() if k.startswith('pio_watch')},
    }
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
