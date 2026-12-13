#!/usr/bin/env python3
"""Build the 4A102 local activation module from exact private firmware inputs.

Apple instruction guards are read from the user's own Mach-O files and emitted
only into the ignored output directory. This source never modifies an Apple
binary on disk or stages a physical device.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from applehv.firmware import inspect_macho
from scripts.build_pinephone_activation_patch import build as build_activation
from scripts.build_pinephone_spinlock import build as build_spinlock
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.compose_public_daily_profile import checked_file, private_output, sha


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-compat/activation_bindings_4a102.c'
COMPAT = ROOT / 'platform/native/pinephone-xnu-compat'
LIBSYSTEM_SHA256 = '2448b6efc012a5a1f18e3079b5e1e3e4103d3693fd06ab19c9157c54c7177cd0'
LOCKDOWND_SHA256 = '094ab8dd92117a0fd35a84f53049c5abbf2135e082648f2baf25fd44e48c0c97'
SPRINGBOARD_SHA256 = 'd78174c08b6dbdd0638b6a3e01774c13f1a2f9087176bd1c1212e14ae1fcabed'
SPINLOCK_GUARD_SHA256 = '7988aa373b5bc4c0cb654fbb9ff7458abb8d948bd0569a20c9d411bf72dc1600'
LOCKDOWN_GUARD_SHA256 = '864a2d70fb809ff88297dc7c3d9143bee890d60a2dc1b208eb7e9c4f4b64afcd'
SPRINGBOARD_GUARD_SHA256 = '5a07de538381d917ae715bd03b6dcea1ea1da4d275f53ff61f1b74255b27e2b2'
SOURCE_KERNEL_SHA256 = 'eaebbe03a2d3c8a77c1a6a3b3eeaad8f8628ab741a189a77425950a5e3f37b38'
SOURCE_DISPLAY_SHA256 = '61e49a29d716fa1b03e24f6e1772110ac3099682c6270c66f186ef9b6f13bfbe'


def run(*arguments: object) -> str:
    return subprocess.check_output(list(map(str, arguments)), text=True)


def macho_bytes(path: Path, expected_hash: str, address: int,
                length: int, segment_name: str) -> bytes:
    checked_file(path, expected_hash)
    macho = inspect_macho(path)
    if macho['cpu_type'] != 12:
        raise ValueError('Expected a 32-bit ARM Mach-O')
    segments = [item for item in macho['commands'] if item['command'] == 1 and
                item['name'] == segment_name and item['vmaddr'] <= address and
                address + length <= item['vmaddr'] + item['filesize']]
    if len(segments) != 1:
        raise ValueError('Guard address does not map uniquely into Mach-O')
    segment = segments[0]
    with path.open('rb') as source:
        source.seek(segment['fileoff'] + address - segment['vmaddr'])
        data = source.read(length)
    if len(data) != length:
        raise ValueError('Guard read is incomplete')
    return data


def array(name: str, data: bytes) -> str:
    lines = [', '.join(f'0x{byte:02x}' for byte in data[index:index + 8])
             for index in range(0, len(data), 8)]
    return f'static const uint8_t {name}[{len(data)}] = {{\n    ' + ',\n    '.join(lines) + '\n};\n'


def generated_guards(libsystem: Path, lockdownd: Path, springboard: Path,
                     output: Path) -> dict:
    specs = [
        ('expected', libsystem, LIBSYSTEM_SHA256, 0x30095ff0, 52,
         '__TEXT', SPINLOCK_GUARD_SHA256),
        ('lockdownd_original', lockdownd, LOCKDOWND_SHA256, 0x0000ddb0, 28,
         '__TEXT', LOCKDOWN_GUARD_SHA256),
        ('springboard_original', springboard, SPRINGBOARD_SHA256, 0x00073d78,
         28, '__TEXT', SPRINGBOARD_GUARD_SHA256),
    ]
    values = {}
    for name, source, file_hash, address, length, segment, guard_hash in specs:
        data = macho_bytes(source, file_hash, address, length, segment)
        if hashlib.sha256(data).hexdigest() != guard_hash:
            raise ValueError(f'Exact-build activation guard differs: {name}')
        values[name] = data

    lock = bytearray(values['lockdownd_original'])
    old_literal_load = struct.unpack_from('<I', lock, 4)[0]
    old_increment = struct.unpack_from('<I', lock, 16)[0]
    # Full file and 28-byte guard hashes pin the original instructions. The
    # selected literal offset moves by one 16-byte record; the old words are
    # read locally and are never stored in tracked source.
    struct.pack_into('<I', lock, 4, old_literal_load + 0x10)
    struct.pack_into('<I', lock, 16, 0xe3a00000 | (4 << 12))
    spring = bytearray(values['springboard_original'])
    old_state_read = struct.unpack_from('<I', spring, 16)[0]
    struct.pack_into('<I', spring, 16, 0xe3a00000 | 1)
    values['lockdownd_replacement'] = bytes(lock)
    values['springboard_replacement'] = bytes(spring)

    header = output / 'activation_guards_4a102.h'
    content = ''.join(array(name, values[name]) for name in (
        'expected', 'lockdownd_original', 'lockdownd_replacement',
        'springboard_original', 'springboard_replacement'))
    content += (
        'static const AhvActivationPatchWord lockdownd_words[2] = {\n'
        f'  {{0x0000ddb4u,0x{old_literal_load:08x}u,0x{old_literal_load + 0x10:08x}u}},\n'
        f'  {{0x0000ddc0u,0x{old_increment:08x}u,0x{struct.unpack_from("<I", lock, 16)[0]:08x}u}}\n'
        '};\n'
        'static const AhvActivationPatchWord springboard_words[1] = {\n'
        f'  {{0x00073d88u,0x{old_state_read:08x}u,0x{struct.unpack_from("<I", spring, 16)[0]:08x}u}}\n'
        '};\n')
    header.write_text(content)
    header.chmod(0o600)
    return {'header': header, 'guard_hashes': {name: hashlib.sha256(value).hexdigest()
                                              for name, value in values.items()}}


def checked_profile(parent: Path, expected_manifest: str) -> dict:
    checked_file(parent / 'manifest.json', expected_manifest)
    manifest = json.loads((parent / 'manifest.json').read_text())
    if manifest.get('build') != '4A102':
        raise ValueError('Source profile build differs')
    for entry in manifest['files']:
        name = entry['name']
        if Path(name).name != name:
            raise ValueError('Unsafe source profile file name')
        checked_file(parent / name, entry['sha256'])
        if (parent / name).stat().st_size != entry['bytes']:
            raise ValueError(f'Source profile size differs: {name}')
    checked_file(parent / 'kernel.bin', SOURCE_KERNEL_SHA256)
    checked_file(parent / 'display.bin', SOURCE_DISPLAY_SHA256)
    return manifest


def build(libsystem: Path, lockdownd: Path, springboard: Path,
          parent: Path, expected_manifest: str, out: Path) -> dict:
    private_output(out)
    manifest = checked_profile(parent, expected_manifest)
    for program in ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy'):
        if not shutil.which(program):
            raise ValueError(f'{program} is required')
    out.mkdir(parents=True, exist_ok=False, mode=0o700)
    guards = generated_guards(libsystem, lockdownd, springboard, out)
    spinlock = build_spinlock(out / 'spinlock')
    activation = build_activation(out / 'activation')
    if not spinlock['passed'] or not activation['passed']:
        raise ValueError('Generic spinlock or activation object did not build')
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mthumb',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic',
             '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
             '-I', COMPAT, '-I', out]
    run('clang', *flags, '-c', SOURCE, '-o', out / 'bindings.o')
    linker = out / 'module.ld'
    linker.write_text(
        'SECTIONS { . = 0xc06a8000; .text : { *(.text.entry) *(.text*) '
        '*(.rodata*) *(.data*) *(.bss*) } . = ALIGN(4); module_end = .; '
        '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
        'ASSERT(module_end <= 0xc06b0000, "activation module overflow")\n')
    elf = out / 'module.elf'
    run('ld.lld', '-T', linker, '--entry=ahv_native_spinlock_poll', '-o', elf,
        out / 'bindings.o', out / 'spinlock/spinlock.o',
        out / 'activation/activation_patch.o')
    if run('llvm-nm', '-u', elf).strip():
        raise ValueError('Activation module has unresolved symbols')
    symbols = {parts[2]: int(parts[0], 16)
               for line in run('llvm-nm', '-an', elf).splitlines()
               if len(parts := line.split()) == 3}
    if symbols['ahv_native_spinlock_poll'] != 0xc06a8000:
        raise ValueError('Module entry address differs')
    module_path = out / 'module.bin'
    run('llvm-objcopy', '-O', 'binary', elf, module_path)
    module = module_path.read_bytes()
    module_length = symbols['module_end'] - 0xc06a8000
    if not len(module) <= module_length < 32768:
        raise ValueError('Activation module exceeds the reserved slot')
    module = module.ljust(module_length, b'\0')
    module_path.write_bytes(module)

    target = out / 'profile'
    target.mkdir(mode=0o700)
    names = [entry['name'] for entry in manifest['files']]
    for name in names:
        if name not in ('kernel.bin', 'display.bin', 'native.guarded.scr'):
            shutil.copyfile(parent / name, target / name)
    kernel = bytearray((parent / 'kernel.bin').read_bytes())
    for offset, old_symbol, new_symbol in (
        (0xc01b8850 - 0xc0000000, 0xc06a8004, 'ahv_spinlock_exec_wrapper'),
        (0xc01b9b10 - 0xc0000000, 0xc06a82d4, 'ahv_spinlock_map_wrapper'),
    ):
        if struct.unpack_from('<I', kernel, offset)[0] != old_symbol | 1:
            raise ValueError('Source kernel wrapper pointer differs')
        struct.pack_into('<I', kernel, offset, symbols[new_symbol] | 1)
    (target / 'kernel.bin').write_bytes(kernel)
    old_display = (parent / 'display.bin').read_bytes()
    display = old_display[:13112]
    if hashlib.sha256(display).hexdigest() != '361013ca668f6c0b7119435a9b6b8f6ff4ddbb35719ff3109a9994d16b9c471c':
        raise ValueError('Source display prefix differs')
    (target / 'display.bin').write_bytes(display.ljust(32768, b'\0') + module)
    command = (parent / 'native.guarded.cmd').read_text()
    guard = f'"${{filesize}}" != "{len(old_display):x}"'
    if command.count(guard) != 1:
        raise ValueError('Source display size guard differs')
    command = command.replace(guard,
                              f'"${{filesize}}" != "{(target / "display.bin").stat().st_size:x}"')
    (target / 'native.guarded.cmd').write_text(command)
    (target / 'native.guarded.scr').write_bytes(legacy_script(command))
    manifest['files'] = [
        {'name': name, 'bytes': (target / name).stat().st_size,
         'sha256': sha(target / name)} for name in names
    ]
    manifest.update(profile='m68ap-offline-activation-candidate',
                    activation={'scope': 'runtime memory only',
                                'target_processes': ['lockdownd', 'SpringBoard'],
                                'apple_binary_on_disk_modified': False},
                    public_activation_source=str(SOURCE.relative_to(ROOT)),
                    source_profile_manifest_sha256=expected_manifest)
    (target / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    report = {'passed': True, 'profile': str(target),
              'kernel_sha256': sha(target / 'kernel.bin'),
              'display_sha256': sha(target / 'display.bin'),
              'module_sha256': sha(module_path),
              'guard_hashes': guards['guard_hashes'],
              'physical_executed': False, 'apple_binary_on_disk_modified': False}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--libsystem', type=Path, required=True)
    parser.add_argument('--lockdownd', type=Path, required=True)
    parser.add_argument('--springboard', type=Path, required=True)
    parser.add_argument('--source-profile', type=Path, required=True)
    parser.add_argument('--source-manifest-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.libsystem.resolve(), args.lockdownd.resolve(),
                           args.springboard.resolve(), args.source_profile.resolve(),
                           args.source_manifest_sha256, args.out.resolve()), indent=2))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, IndexError, subprocess.CalledProcessError) as exc:
        print(f'4A102 activation build failed: {exc}', file=sys.stderr)
        raise SystemExit(1)
