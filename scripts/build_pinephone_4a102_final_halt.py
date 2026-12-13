#!/usr/bin/env python3
"""Prepare a guarded 4A102 final-halt candidate; never stages or powers off."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.legacy_halt_bindings import halt_header, verify_legacy_halt
from scripts.patch_pinephone_xnu_psci_restart import thumb_branch


def build(profile, source, out):
    source, out = Path(source).resolve(), Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory under work/')
    names = ('kernel', 'timer', 'storage', 'audio') if profile == 'm68ap' else ('kernel', 'timer', 'storage')
    images = {name: (source / (name + '.bin')).read_bytes() for name in names}
    spec = verify_legacy_halt(profile, images)
    out.mkdir(); header = out / 'bindings.h'; header.write_text(halt_header(spec))
    source_dir = ROOT / 'platform/native/pinephone-xnu-input'
    files = [source_dir / name for name in ('legacy_halt.S', 'legacy_halt.c', 'poweroff.c')]
    commands = []; objects = []
    for path in files:
        obj = out / (path.name + '.o')
        command = ['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mthumb',
                   '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                   '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-Oz',
                   '-Wall', '-Wextra', '-Werror', '-I', str(source_dir),
                   '-include', str(header), '-c', str(path), '-o', str(obj)]
        commands.append(command); subprocess.run(command, check=True); objects.append(str(obj))
    link = out / 'halt.ld'
    link.write_text('SECTIONS { . = 0xc06d7c00; .text : { *(.text*) *(.rodata*) *(.data*) *(.bss*) } '
                    '. = ALIGN(4); halt_end = .; /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
                    'ASSERT(halt_end <= 0xc06d8000, "legacy halt overflow")\n')
    elf, binary = out / 'halt.elf', out / 'halt.bin'
    command = ['ld.lld', '-T', str(link), '--entry=ahv_legacy_halt_entry', *objects, '-o', str(elf)]
    commands.append(command); subprocess.run(command, check=True)
    if subprocess.check_output(['llvm-nm', '-u', elf]).strip():
        raise ValueError('Unresolved legacy halt symbol')
    subprocess.run(['llvm-objcopy', '-O', 'binary', elf, binary], check=True)
    symbols = subprocess.check_output(['llvm-readelf', '-s', elf], text=True)
    if 'c06d7c01' not in symbols:
        raise ValueError('Final-halt entry moved or is not Thumb')
    addresses = {}
    for line in subprocess.check_output(['llvm-nm', '-an', elf], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            addresses[fields[2]] = int(fields[0], 16)
    timer, kernel = bytearray(images['timer']), bytearray(images['kernel'])
    payload = binary.read_bytes(); timer[0x7c00:0x7c00 + len(payload)] = payload
    offset = (spec['symbols']['halt']['address'] & ~1) - 0xc0000000
    kernel[offset:offset + 4] = thumb_branch(offset + 0xc0000000, 0xc06d7c01)
    if profile == 'm68ap':
        kernel[0xfd58c:0xfd590] = thumb_branch(0xc00fd58c, addresses['ahv_legacy_bsd_entry'] | 1)
    for name, data in (('kernel', kernel), ('timer', timer)):
        (out / (name + '.bin')).write_bytes(data)
    digest = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
    result = dict(profile=profile, build='4A102', payload_bytes=len(payload),
                  payload_sha256=digest(binary), entry='0xc06d7c01', storage_drain=hex(spec['symbols']['drain']['address']),
                  kernel_sha256=digest(out / 'kernel.bin'), timer_sha256=digest(out / 'timer.bin'),
                  physical_executed=False, staged=False, device_writes=False,
                  halt_operation=0, other_operations_unchanged=True, runtime_watchdog_changed=False,
                  pre_bsd_camera_cleanup=profile == 'm68ap',
                  symbols={name: hex(value) for name, value in addresses.items()
                           if name.startswith('ahv_legacy_')},
                  source_sha256={str(p.relative_to(ROOT)): digest(p) for p in files}, commands=commands)
    (out / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', choices=('m68ap', 'n45ap'), required=True)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.profile, args.source, args.out), indent=2))
