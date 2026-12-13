#!/usr/bin/env python3
"""Build original VGA conversion glue bound to the guest's stock ImageIO.

This verifies the owned original kernel and shared cache before generating
numeric API constants. It does not alter or stage a guest image.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.native_bindings import select_bindings


def build(out, stock_kernel, cache, base=0x2f100000, native=False):
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory under work/')
    if base % 4096 or not 0x20000000 <= base < 0x30000000:
        raise ValueError('Expected a page-aligned slot below the shared cache')
    kernel_hash = hashlib.sha256(Path(stock_kernel).read_bytes()).hexdigest()
    profile = select_bindings(kernel_hash)
    contract_name = '7e18-camera-native-encoding.json' if native else '7e18-camera-encoding.json'
    contract = json.loads((ROOT / 'specs/guest' / contract_name).read_text())
    data = Path(cache).read_bytes()
    if profile['build'] != contract['build'] or kernel_hash != contract['kernel_sha256'] or \
            hashlib.sha256(data).hexdigest() != contract['cache_sha256']:
        raise ValueError('Encoding ABI requires the exact reviewed kernel and shared cache')
    mapping_offset, mapping_count = struct.unpack_from('<II', data, 16)
    if not 1 <= mapping_count <= 8:
        raise ValueError('Invalid shared-cache mapping table')
    mappings = [struct.unpack_from('<QQQII', data, mapping_offset + i * 32)
                for i in range(mapping_count)]
    symbols = {}
    for image in contract['images'].values():
        for name, record in image['symbols'].items():
            address = int(record['address'], 16)
            if record['state'] not in ('arm', 'thumb') or \
                    bool(address & 1) != (record['state'] == 'thumb'):
                raise ValueError('Invalid API instruction state')
            address &= ~1
            offsets = [offset + address - start for start, size, offset, maximum, initial
                       in mappings if start <= address and address + 16 <= start + size
                       and maximum == initial == 5]
            if len(offsets) != 1 or record['prefix_bytes'] != 16 or hashlib.sha256(
                    data[offsets[0]:offsets[0] + 16]).hexdigest() != record['prefix_sha256']:
                raise ValueError('Encoding API guard changed: ' + name)
            if name in symbols:
                raise ValueError('Duplicate encoding symbol')
            symbols[name] = int(record['address'], 16)
    out.mkdir(parents=True)
    header = out / 'camera_encode_api.h'
    header.write_text('/* Generated only after exact original-cache guards pass. */\n' +
                      ''.join(f'#define AHV_ENCODING_{name} {address:#x}u\n'
                              for name, address in sorted(symbols.items())))
    source = ROOT / 'platform/native/pinephone-xnu-input'
    names = ('camera_native_jpeg_entry.c', 'camera_native_jpeg.c') if native else (
        'camera_encode_entry.c', 'camera_encode.c', 'camera_still.c')
    headers = ('camera_native_jpeg.h',) if native else ('camera_encode.h', 'camera_still.h')
    hashes = {n: hashlib.sha256((source / n).read_bytes()).hexdigest() for n in names + headers}
    objects = []
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
             '-mfloat-abi=soft', '-mfpu=none', '-ffreestanding', '-fno-builtin',
             '-fno-stack-protector', '-fno-pic', '-fno-unwind-tables', '-Os',
             '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror',
             '-I', str(source), '-I', str(out)]
    for name in names:
        obj = out / (name + '.o')
        subprocess.run(['clang', *flags, '-c', source / name, '-o', obj], check=True)
        objects.append(obj)
    script = out / 'encode.ld'
    script.write_text(f'SECTIONS {{ . = {base:#x}; .text : {{ *(.text.entry) *(.text*) '
        '*(.rodata*) *(.data*) *(.bss*) } encode_end = .; '
        '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
        f'ASSERT(encode_end <= {base + 4096:#x}, "encoding helper overflow")\n')
    elf = out / 'encode.elf'
    subprocess.run(['ld.lld', '--gc-sections', '-T', script,
                    '--entry=ahv_camera_encode_entry', *objects, '-o', elf], check=True)
    if subprocess.check_output(['llvm-nm', '-u', elf]).strip():
        raise RuntimeError('Unresolved encoding helper symbols')
    binary = out / 'encode.bin'
    subprocess.run(['llvm-objcopy', '-O', 'binary', elf, binary], check=True)
    if hashes != {n: hashlib.sha256((source / n).read_bytes()).hexdigest() for n in names + headers}:
        raise RuntimeError('Encoding sources changed during build')
    report = dict(passed=True, build=profile['build'], kernel_sha256=kernel_hash,
                  cache_sha256=contract['cache_sha256'], base=hex(base), entry=hex(base),
                  bytes=binary.stat().st_size, sha256=hashlib.sha256(binary.read_bytes()).hexdigest(),
                  source_sha256=hashes, guarded_api_count=len(symbols),
                  native_path=bool(native), contract=contract_name,
                  hardware_executed=False, photo_saved=False, staging_performed=False)
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('out', 'stock-kernel', 'cache'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--base', type=lambda value: int(value, 0), default=0x2f100000)
    parser.add_argument('--native', action='store_true', help='Use the Celestial compressed-IOSurface ABI')
    args = parser.parse_args()
    print(json.dumps(build(args.out, args.stock_kernel, args.cache, args.base, args.native), indent=2))
