#!/usr/bin/env python3
"""Build the exact 7E18 local activation module from private extracted inputs.

No extracted Apple bytes are tracked. The SpringBoard state guard is generated
inside the private output directory after exact-build and complete hash checks.
The output is a local profile candidate, never a device staging operation.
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
from scripts.compose_public_daily_profile import checked_file, private_output, sha


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-compat/activation_bindings_7e18.c'
SLOT_VA = 0xC0808100
SLOT_OFFSET = 0x8100
SLOT_LIMIT = 0x9000
SPRINGBOARD_SHA256 = 'b2ca875c968da1917ffe577b708c730c8e59ddfaa3c94efd5510fa57b2d1539d'
LOCKDOWND_SHA256 = '8c0688628bc73cc9fa08986779cdf7107cfe011d0a15c21b2a9fcabc3e18f0be'
STATE_SHA256 = 'd1a0c0136fe000bed2c5a8f6a2fe06233fdfcbec02043e5e688e354dfb8a89bc'
SOURCE_KERNEL_SHA256 = '151ee8839fc7089fa0b574f9e3d5f6936afc6fdec4e39e9df73a3bd74904e7e2'
SOURCE_MODULE_SHA256 = 'bf7a5666fce682c3d3053d7e89d31354d27b801f20bdc6520bb5de6480a21a69'
SOURCE_TREE_SHA256 = '1752a51fd26ecfcfb6c768b13007b41d20d61550ba2877ad5d6df51063e59439'


def run(*arguments: object) -> str:
    return subprocess.check_output(list(map(str, arguments)), text=True)


def state_from_springboard(path: Path) -> tuple[bytes, bytes]:
    checked_file(path, SPRINGBOARD_SHA256)
    macho = inspect_macho(path)
    if macho['cpu_type'] != 12 or macho['filetype'] != 2:
        raise ValueError('Expected exact 32-bit ARM SpringBoard executable')
    address = 0x00107338
    segments = [item for item in macho['commands'] if item['command'] == 1 and
                item['vmaddr'] <= address and address + 32 <= item['vmaddr'] + item['filesize']]
    if len(segments) != 1 or segments[0]['name'] != '__DATA':
        raise ValueError('SpringBoard state address has no unique data mapping')
    segment = segments[0]
    offset = segment['fileoff'] + address - segment['vmaddr']
    with path.open('rb') as source:
        source.seek(offset)
        original = source.read(32)
    if hashlib.sha256(original).hexdigest() != STATE_SHA256:
        raise ValueError('SpringBoard state guard differs from the recorded build')
    if struct.unpack_from('<I', original, 8)[0] != 0xffffffff:
        raise ValueError('SpringBoard activation state is not the expected initial value')
    activated = bytearray(original)
    struct.pack_into('<I', activated, 8, 1)
    return original, bytes(activated)


def private_header(out: Path, original: bytes, activated: bytes) -> Path:
    def array(name: str, data: bytes) -> str:
        rows = [', '.join(f'0x{byte:02x}' for byte in data[index:index + 8])
                for index in range(0, len(data), 8)]
        return f'static const uint8_t {name}[32] = {{\n    ' + ',\n    '.join(rows) + '\n};\n'
    header = out / 'activation_state_7e18.h'
    header.write_text(array('state_original', original) +
                      array('state_activated', activated))
    header.chmod(0o600)
    return header


def thumb_bl(source: int, target: int) -> int:
    offset = target - (source + 4)
    if offset % 2 or not -(1 << 24) <= offset < (1 << 24):
        raise ValueError('Thumb BL target is outside the encoding range')
    value = offset & ((1 << 25) - 1)
    sign = (value >> 24) & 1
    i1, i2 = (value >> 23) & 1, (value >> 22) & 1
    j1, j2 = ((~i1) & 1) ^ sign, ((~i2) & 1) ^ sign
    first = 0xf000 | sign << 10 | (value >> 12) & 0x3ff
    second = 0xd000 | j1 << 13 | j2 << 11 | (value >> 1) & 0x7ff
    return first | second << 16


def checked_profile(profile: Path, manifest_sha256: str) -> dict:
    checked_file(profile / 'manifest.json', manifest_sha256)
    manifest = json.loads((profile / 'manifest.json').read_text())
    if manifest.get('build') != '7E18':
        raise ValueError('Source profile has a different firmware build')
    for entry in manifest['files']:
        name = entry['name']
        if Path(name).name != name:
            raise ValueError('Unsafe profile file name')
        path = profile / name
        checked_file(path, entry['sha256'])
        if path.stat().st_size != entry['bytes']:
            raise ValueError(f'Source profile size differs: {name}')
    return manifest


def build(springboard: Path, lockdownd: Path, profile: Path,
          manifest_sha256: str, out: Path) -> dict:
    private_output(out)
    checked_file(lockdownd, LOCKDOWND_SHA256)
    original, activated = state_from_springboard(springboard)
    manifest = checked_profile(profile, manifest_sha256)
    if any(not shutil.which(name) for name in ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')):
        raise ValueError('Clang, LLD, llvm-nm and llvm-objcopy are required')
    out.mkdir(parents=True, exist_ok=False, mode=0o700)
    private_header(out, original, activated)
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mthumb',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic',
             '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
             '-I', out]
    object_path = out / 'bindings.o'
    run('clang', *flags, '-c', SOURCE, '-o', object_path)
    linker = out / 'activation.ld'
    linker.write_text(
        'SECTIONS { . = 0xc0808100; .text : { *(.text*) *(.rodata*) *(.data*) *(.bss*) } '
        '. = ALIGN(4); activation_end = .; /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
        'ASSERT(activation_end <= 0xc0809000, "activation slot overflow")\n')
    elf = out / 'activation.elf'
    run('ld.lld', '-T', linker, '--entry=ahv_activation_exec_wrapper',
        object_path, '-o', elf)
    if run('llvm-nm', '-u', elf).strip():
        raise ValueError('Activation module has unresolved symbols')
    symbols = {parts[2]: int(parts[0], 16) for line in run('llvm-nm', '-an', elf).splitlines()
               if len(parts := line.split()) == 3}
    binary = out / 'activation.bin'
    run('llvm-objcopy', '-O', 'binary', elf, binary)
    payload = binary.read_bytes()
    if len(payload) != symbols['activation_end'] - SLOT_VA or SLOT_OFFSET + len(payload) > SLOT_LIMIT:
        raise ValueError('Activation payload exceeds the reserved slot')

    candidate = out / 'profile'
    candidate.mkdir(mode=0o700)
    for entry in manifest['files']:
        name = entry['name']
        shutil.copyfile(profile / name, candidate / name)
    kernel_path = candidate / 'kernel.bin'
    module_path = candidate / 'module.bin'
    tree_path = candidate / 'device-tree.bin'
    checked_file(kernel_path, SOURCE_KERNEL_SHA256)
    checked_file(module_path, SOURCE_MODULE_SHA256)
    checked_file(tree_path, SOURCE_TREE_SHA256)
    tree = tree_path.read_bytes()
    if tree[0x12c:0x135] != b'iPhone1,1' or tree[0x246:0x24f] != b'iPhone1,1':
        raise ValueError('Source device-tree identity differs')
    kernel = bytearray(kernel_path.read_bytes())
    hooks = [
        (0x21CC04, symbols['ahv_activation_exec_wrapper'] | 1),
        (0x11DFD8, thumb_bl(0xC011DFD8, symbols['ahv_activation_image_wrapper'])),
        (0x221028, symbols['ahv_activation_hw_machine_wrapper'] | 1),
    ]
    for offset, replacement in hooks:
        if struct.unpack_from('<I', kernel, offset)[0] == replacement:
            raise ValueError(f'Source kernel hook is already patched at {offset:#x}')
        struct.pack_into('<I', kernel, offset, replacement)
    kernel_path.write_bytes(kernel)
    module = bytearray(module_path.read_bytes())
    if (len(module) != 65536 or not any(module[0x8000:0x80FC]) or
            any(module[0x80FC:SLOT_OFFSET]) or any(module[SLOT_OFFSET:SLOT_LIMIT])):
        raise ValueError('Activation module slot is not empty')
    module[SLOT_OFFSET:SLOT_OFFSET + len(payload)] = payload
    module_path.write_bytes(module)
    entries = {entry['name']: entry for entry in manifest['files']}
    for name in ('kernel.bin', 'module.bin', 'device-tree.bin'):
        entries[name]['sha256'] = sha(candidate / name)
    manifest.update(profile='iphone313-stage4-runtime-activation',
                    stage4_activation='runtime local activation, exact 7E18 process guards',
                    stage4_activation_slot='0xc0808100..0xc0809000',
                    stage4_activation_apple_binary_on_disk_modified=False,
                    stage4_activation_network_access=False,
                    public_activation_source=str(SOURCE.relative_to(ROOT)),
                    source_profile_manifest_sha256=manifest_sha256)
    (candidate / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    report = {'passed': True, 'profile': str(candidate),
              'springboard_sha256': SPRINGBOARD_SHA256,
              'lockdownd_sha256': LOCKDOWND_SHA256,
              'state_guard_sha256': STATE_SHA256,
              'activation_sha256': sha(binary), 'kernel_sha256': sha(kernel_path),
              'module_sha256': sha(module_path),
              'runtime_memory_only': True, 'physical_executed': False,
              'apple_binary_on_disk_modified': False}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--springboard', type=Path, required=True)
    parser.add_argument('--lockdownd', type=Path, required=True)
    parser.add_argument('--source-profile', type=Path, required=True)
    parser.add_argument('--source-manifest-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.springboard.resolve(), args.lockdownd.resolve(),
                           args.source_profile.resolve(), args.source_manifest_sha256,
                           args.out.resolve()), indent=2))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, IndexError, subprocess.CalledProcessError) as exc:
        print(f'7E18 activation build failed: {exc}', file=sys.stderr)
        raise SystemExit(1)
