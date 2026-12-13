#!/usr/bin/env python3
"""Build the shared native camera service with exact-kernel IOKit bindings.

This only creates original adapter output under work/. It neither patches nor
stages a guest image. Sensor settings are an attributed private build input.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.camera_bindings import emit_camera_header, verify_camera_prefixes
from applehv.native_bindings import select_bindings
from scripts.build_pinephone_camera_probe import build as build_backend, read_plan


def sha(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def build(out, base, limit, plan, stock_kernel, flat_kernel, build_name=None, kernel_jpeg=None):
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory under work/')
    if base % 4096 or not 0xc0000000 <= base < limit <= 0xe0000000 or \
            limit - base > 65536:
        raise ValueError('Camera requires a bounded, page-aligned reviewed slot')
    profile = select_bindings(sha(stock_kernel), build_name)
    flat = Path(flat_kernel).read_bytes()
    verify_camera_prefixes(profile, lambda address, length:
                          flat[address - 0xc0000000:address - 0xc0000000 + length])
    jpeg = None
    if kernel_jpeg is not None:
        directory = Path(kernel_jpeg)
        jpeg = json.loads((directory / 'report.json').read_text())
        code = directory / 'jpeg.bin'
        if profile['build'] != '7E18' or not jpeg.get('passed') or \
                jpeg.get('build') != profile['build'] or jpeg.get('kernel_sha256') != profile['kernel_sha256'] or \
                jpeg.get('apple_userland_words_modified') != 0 or jpeg.get('signature_checks_modified') is not False or \
                code.stat().st_size != jpeg.get('bytes') or sha(code) != jpeg.get('sha256') or \
                not 0 < jpeg['bytes'] <= 32768:
            raise ValueError('Expected a verified clean kernel JPEG payload')
        start, end = int(jpeg['base'], 16), int(jpeg['limit'], 16)
        if start % 4096 or end - start > 32768 or start + jpeg['bytes'] > end or \
                not 0xc0000000 <= start < end <= 0xe0000000 or \
                (start < limit and base < end) or any(
                    not start <= int(jpeg[key], 16) < start + jpeg['bytes']
                    for key in ('entry', 'shutdown_entry')):
            raise ValueError('Kernel JPEG slot overlaps the camera service')
    settings = read_plan(plan)
    if (settings['width'], settings['height'], settings['format']) != (640, 480, 'UYVY') or \
            settings.get('diagnostic_preview') or settings.get('diagnostic_thumbnail'):
        raise ValueError('Camera service requires exclusive VGA UYVY capture')
    out.mkdir(parents=True)
    header = out / 'camera_abi.h'
    header.write_text(emit_camera_header(profile) +
        f'#define AHV_CAMERA_KERNEL_JPEG_ENTRY {jpeg["entry"] if jpeg else "0"}u\n' +
        f'#define AHV_CAMERA_KERNEL_JPEG_SHUTDOWN {jpeg["shutdown_entry"] if jpeg else "0"}u\n')
    adopt_analog = profile['build'] == '7E18'
    backend = build_backend(out / 'backend', base, limit, plan, True,
                            adopt_analog=adopt_analog)
    source = ROOT / 'platform/native/pinephone-xnu-input'
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic',
             '-fno-unwind-tables', '-Os', '-ffunction-sections', '-fdata-sections',
             '-Wall', '-Wextra', '-Werror', '-I', str(source), '-I', str(out)]
    names = ('camera_iokit.c', 'camera_bridge.c', 'camera_preview.c',
             'camera_still.c', 'camera_memory.c', 'camera_sensor.c')
    headers = ('camera_bridge.h', 'camera_preview.h', 'camera_still.h',
               'camera_memory.h', 'camera_sensor.h')
    source_hashes = {name: sha(source / name) for name in names + headers}
    objects = sorted((out / 'backend').glob('*.o'))
    for name in names:
        obj = out / (name + '.o')
        subprocess.run(['clang', *flags, '-c', source / name, '-o', obj], check=True)
        objects.append(obj)
    script = out / 'camera.ld'
    script.write_text(f'SECTIONS {{ . = 0x{base:x}; .text : {{ *(.text*) *(.rodata*) '
        '*(.data*) *(.bss*) } . = ALIGN(4); camera_end = .; '
        '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
        f'ASSERT(camera_end <= 0x{limit:x}, "camera service overflow")\n')
    elf = out / 'camera.elf'
    subprocess.run(['ld.lld', '--gc-sections', '--undefined=ahv_camera_iokit_shutdown',
                    '-T', script, '--entry=ahv_camera_iokit_configure',
                    *objects, '-o', elf], check=True)
    if subprocess.check_output(['llvm-nm', '-u', elf]).strip():
        raise RuntimeError('Unresolved camera service symbols')
    symbols = {parts[2]: int(parts[0], 16) for line in subprocess.check_output(
        ['llvm-nm', '-an', elf], text=True).splitlines() if len(parts := line.split()) == 3}
    binary = out / 'camera.bin'
    subprocess.run(['llvm-objcopy', '-O', 'binary', elf, binary], check=True)
    if source_hashes != {name: sha(source / name) for name in names + headers}:
        raise RuntimeError('Camera sources changed during build')
    report = dict(passed=True, build=profile['build'], kernel_sha256=sha(stock_kernel),
        flat_kernel_sha256=sha(flat_kernel), binding_header_sha256=sha(header),
        entry=hex(symbols['ahv_camera_iokit_configure']),
        shutdown_entry=hex(symbols['ahv_camera_iokit_shutdown']), base=hex(base), limit=hex(limit),
        bytes=binary.stat().st_size, sha256=sha(binary), symbols={n:hex(a) for n,a in symbols.items()},
        shared_backend=backend, source_sha256=source_hashes,
        inherited_analog_adoption=adopt_analog,
        stream_profile=profile['camera']['layout']['stream_profile'],
        native_h1isp_controls_implemented=bool(profile['camera']['layout']['stream_profile']),
        native_userland_vga_and_jpeg_binding_implemented=False,
        native_stock_still_resampling_supported=profile['build'] == '7E18',
        kernel_jpeg_present=bool(jpeg), kernel_jpeg_report=jpeg,
        apple_userland_words_modified=0,
        hardware_executed=False, camera_preview_observed=False, photo_saved=False,
        staging_performed=False)
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('out', 'plan', 'stock-kernel', 'flat-kernel'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--base', type=lambda value: int(value, 0), required=True)
    parser.add_argument('--limit', type=lambda value: int(value, 0), required=True)
    parser.add_argument('--build')
    parser.add_argument('--kernel-jpeg', type=Path,
                        help='Verified original kernel JPEG payload in a separate slot')
    args = parser.parse_args()
    report = build(args.out, args.base, args.limit, args.plan,
                   args.stock_kernel, args.flat_kernel, args.build, args.kernel_jpeg)
    print(json.dumps({k:report[k] for k in ('passed', 'build', 'entry', 'shutdown_entry',
                                         'bytes', 'sha256', 'hardware_executed')}, indent=2))
