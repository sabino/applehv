#!/usr/bin/env python3
"""Build a diagnostic-only task-local camera text installer with private guards.

Only numeric addresses and hashes are distributed. Exact original instruction
guards are read from the owner's cache and generated below work/. No staging
or guest image modification happens in this builder.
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


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def build(out, stock_kernel, flat_kernel, cache, encode, base, limit, native=False,
          diagnostic_userland_text=False):
    if diagnostic_userland_text is not True:
        raise ValueError('Camera text installation requires explicit diagnostic_userland_text=True')
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory under work/')
    if base % 4096 or not 0xc0000000 <= base < limit <= 0xe0000000 or limit - base > 65536:
        raise ValueError('Expected a bounded, page-aligned reviewed kernel slot')
    kernel_hash = sha(stock_kernel)
    profile = select_bindings(kernel_hash)
    contract = json.loads((ROOT / 'specs/guest/7e18-camera-launch.json').read_text())
    app_name = '7e18-camera-native-encoding.json' if native else '7e18-camera-encoding.json'
    app = json.loads((ROOT / 'specs/guest' / app_name).read_text())
    target = 'mediaserverd' if native else 'MobileSlideShow'
    if app.get('target_process', 'MobileSlideShow') != target:
        raise ValueError('Unexpected camera process contract')
    if profile['build'] != contract['build'] or kernel_hash != contract['kernel_sha256'] or \
            app['build'] != profile['build'] or app['kernel_sha256'] != kernel_hash:
        raise ValueError('Camera launch requires the exact reviewed kernel')
    flat = Path(flat_kernel).read_bytes()
    for name, record in contract['symbols'].items():
        address = int(record['address'], 16)
        offset = (address & ~1) - 0xc0000000
        state = record['state']
        valid_state = (state == 'thumb' and address & 1) or \
            (name == 'kernel_map' and state == 'data' and address % 4 == 0)
        if not valid_state or record['prefix_bytes'] != 16 or \
                hashlib.sha256(flat[offset:offset + 16]).hexdigest() != record['prefix_sha256']:
            raise ValueError('Camera launch kernel prefix changed: ' + name)
    for name, hook in contract['hooks'].items():
        offset = int(hook['address'], 16) - 0xc0000000
        if flat[offset:offset + 4] != int(hook['original'], 16).to_bytes(4, 'little'):
            raise ValueError('Camera launch syscall hook changed: ' + name)
    data = Path(cache).read_bytes()
    if hashlib.sha256(data).hexdigest() != app['cache_sha256']:
        raise ValueError('Camera launch requires the exact reviewed shared cache')
    mo, mc = struct.unpack_from('<II', data, 16)
    if not 1 <= mc <= 8:
        raise ValueError('Invalid shared-cache mappings')
    mappings = [struct.unpack_from('<QQQII', data, mo + i * 32) for i in range(mc)]

    def read(address, length):
        offsets = [f + address - a for a, n, f, mp, ip in mappings
                   if a <= address and address + length <= a + n and mp == ip == 5]
        if len(offsets) != 1:
            raise ValueError('Expected executable shared-cache text')
        result = data[offsets[0]:offsets[0] + length]
        if len(result) != length:
            raise ValueError('Truncated camera guard')
        return result

    encoder = json.loads((Path(encode) / 'report.json').read_text())
    code = (Path(encode) / 'encode.bin').read_bytes()
    entry = int(encoder['entry'], 16)
    if not encoder['passed'] or encoder['kernel_sha256'] != kernel_hash or \
            encoder.get('native_path', False) != bool(native) or \
            encoder['cache_sha256'] != app['cache_sha256'] or \
            hashlib.sha256(code).hexdigest() != encoder['sha256'] or \
            not 0 < len(code) <= 4096 or int(encoder['base'], 16) != entry or entry % 4096:
        raise ValueError('Encoding helper changed or exceeds its single page')
    guards = []
    for record in app['runtime_guards']:
        address, length = int(record['address'], 16), record['bytes']
        if not 4 <= length <= 128 or address % 4 or length % 4:
            raise ValueError('Invalid camera runtime guard')
        raw = read(address, length)
        if hashlib.sha256(raw).hexdigest() != record['sha256']:
            raise ValueError('Camera runtime guard changed: ' + record['name'])
        guards.append((address, raw))
    words = []
    for record in app['runtime_words']:
        address = int(record['address'], 16)
        replacement = entry if record['replacement'] == 'encode_entry' else int(record['replacement'], 16)
        if address % 4 or words and address <= words[-1][0] or \
                sum(a <= address and address + 4 <= a + len(g) for a, g in guards) != 1:
            raise ValueError('Camera words require ordered, unique full guards')
        original = struct.unpack('<I', read(address, 4))[0]
        if original == replacement:
            raise ValueError('Camera replacement must change its guarded word')
        words.append((address, original, replacement))
    if not 1 <= len(words) <= 16:
        raise ValueError('Camera transaction exceeds the shared rollback limit')
    for image in app['images'].values():
        for record in image['symbols'].values():
            address = int(record['address'], 16) & ~1
            raw = read(address, 16)
            if hashlib.sha256(raw).hexdigest() != record['prefix_sha256']:
                raise ValueError('Stock ImageIO helper API changed')
            guards.append((address, raw))
    out.mkdir(parents=True)
    header = out / 'camera_launch_abi.h'
    header.write_text('/* Generated numeric kernel bindings after all guards pass. */\n' +
        f'#define AHV_CAMERA_LAUNCH_EXPECTED_NAME {json.dumps(target)}\n' +
        ''.join(f'#define AHV_CAMERA_LAUNCH_{name.upper()} {record["address"]}u\n'
                for name, record in sorted(contract['symbols'].items())) +
        ''.join(f'#define AHV_CAMERA_LAUNCH_{name.upper()} {value:#x}u\n'
                for name, value in sorted(contract['layout'].items())))
    private = out / 'camera_app_contract.h'
    private.write_text('/* Private owned-cache guards. Do not redistribute. */\n' +
        f'#define AHV_CAMERA_ENCODE_BASE {entry:#x}u\n' +
        'static const uint8_t camera_encode_code[] = {' + ','.join(hex(v) for v in code) + '};\n' +
        'static const AhvActivationPatchWord camera_app_words[] = {\n' +
        ''.join('{%#xu,%#xu,%#xu},\n' % w for w in words) + '};\n' +
        ''.join('static const uint8_t guard_%u[] = {%s};\n' %
                (i, ','.join(hex(v) for v in raw)) for i, (a, raw) in enumerate(guards)) +
        'static const AhvCameraGuard camera_app_guards[] = {\n' +
        ''.join('{%#xu,%uu,guard_%u},\n' % (a, len(raw), i)
                for i, (a, raw) in enumerate(guards)) + '};\n')
    sources = [ROOT / 'platform/native/pinephone-xnu-input/camera_launch.c',
               ROOT / 'platform/native/pinephone-xnu-compat/activation_patch.c']
    inputs = sources + [ROOT / 'platform/native/pinephone-xnu-compat/activation_patch.h']
    hashes = {str(p.relative_to(ROOT)): sha(p) for p in inputs}
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm', '-mfloat-abi=soft',
             '-mfpu=none', '-ffixed-r9', '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
             '-fno-pic', '-fno-unwind-tables', '-Os', '-ffunction-sections', '-fdata-sections',
             '-Wall', '-Wextra', '-Werror', '-I', str(out),
             '-I', str(ROOT / 'platform/native/pinephone-xnu-compat')]
    objects = []
    for source in sources:
        obj = out / (source.name + '.o')
        subprocess.run(['clang', *flags, '-c', source, '-o', obj], check=True)
        objects.append(obj)
    script = out / 'launch.ld'
    script.write_text(f'SECTIONS {{ . = {base:#x}; .text : {{ *(.text*) *(.rodata*) '
        '*(.data*) *(.bss*) } launch_end = .; /DISCARD/ : { *(.ARM.exidx*) '
        '*(.ARM.extab*) *(.comment*) } }\n' +
        f'ASSERT(launch_end <= {limit:#x}, "camera launch overflow")\n')
    elf = out / 'launch.elf'
    subprocess.run(['ld.lld', '--gc-sections', '--undefined=ahv_camera_shared_check',
        '-T', script, '--entry=ahv_camera_shared_map', *objects, '-o', elf], check=True)
    if subprocess.check_output(['llvm-nm', '-u', elf]).strip():
        raise RuntimeError('Unresolved camera launch symbols')
    symbols = {p[2]: int(p[0], 16) for line in subprocess.check_output(
        ['llvm-nm', '-an', elf], text=True).splitlines() if len(p := line.split()) == 3}
    binary = out / 'launch.bin'
    subprocess.run(['llvm-objcopy', '-O', 'binary', elf, binary], check=True)
    if hashes != {str(p.relative_to(ROOT)): sha(p) for p in inputs}:
        raise RuntimeError('Camera launch sources changed during build')
    report = dict(passed=True, build=profile['build'], kernel_sha256=kernel_hash,
        cache_sha256=app['cache_sha256'], base=hex(base), limit=hex(limit),
        bytes=binary.stat().st_size, sha256=sha(binary), source_sha256=hashes,
        kernel_api_guard_count=len(contract['symbols']), runtime_guard_count=len(guards),
        patch_word_count=len(words), hooks=[dict(name=name, address=hook['address'],
            original=hook['original'], replacement=hex(symbols['ahv_camera_' + name]))
            for name, hook in contract['hooks'].items()],
        exact_process=target, native_path=bool(native), contract=app_name,
        diagnostic_only=True, apple_userland_words_modified=len(words),
        signature_checks_modified=False, physical_executed=False, image_modified=False)
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('out', 'stock-kernel', 'flat-kernel', 'cache', 'encode'):
        parser.add_argument('--' + name, type=Path, required=True)
    for name in ('base', 'limit'):
        parser.add_argument('--' + name, type=lambda value: int(value, 0), required=True)
    parser.add_argument('--native', action='store_true', help='Target the stock recorder mediaserverd process')
    parser.add_argument('--diagnostic-userland-text', action='store_true',
                        help='Explicitly allow a diagnostic signed-text installation; never final')
    args = parser.parse_args()
    print(json.dumps(build(args.out, args.stock_kernel, args.flat_kernel,
        args.cache, args.encode, args.base, args.limit, args.native,
        args.diagnostic_userland_text), indent=2))
