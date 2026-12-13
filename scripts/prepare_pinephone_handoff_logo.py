#!/usr/bin/env python3
"""Prepare the hash-pinned physical logo handoff candidate; never stage hardware."""
import argparse
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
SOURCE_DIR = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff'
sys.path.insert(0, str(ROOT / 'scripts'))
from build_pinephone_uboot_bundle import legacy_script

def sha(data):
    return hashlib.sha256(data).hexdigest()

def run(*args):
    return subprocess.check_output([str(x) for x in args], cwd=ROOT, stderr=subprocess.STDOUT)

def patch_selector_compatible_script(script):
    """Add an optional bounded logo load without changing selector script size."""
    header = bytearray(script[:64]); crc = struct.unpack_from('>I', header, 4)[0]
    struct.pack_into('>I', header, 4, 0)
    assert zlib.crc32(header) == crc
    assert zlib.crc32(script[64:]) == struct.unpack_from('>I', script, 24)[0]
    length, zero = struct.unpack_from('>II', script, 64)
    assert zero == 0 and length == len(script) - 72
    command = script[72:].decode('ascii')
    assert command.count('echo Entering XNU\n') == 1
    # The recovery SD selector accepts only a 2470-byte native script. Its
    # existing 68 spaces of echo padding leave room for this bounded load.
    # A missing or short asset is cosmetic: draw_boot_logo verifies its hash
    # and still enters XNU when it cannot draw the logo.
    extra = 'fatload mmc 1:3 0x43008000 /native/applelogo-grey.bin 0x3c00\n'
    padding = 'echo AppleHV continuing XNU without watchdog' + ' ' * 68 + '\n'
    assert len(extra) <= 68 and command.count(padding) == 1
    command = command.replace('echo Entering XNU\n', extra + 'echo Entering XNU\n')
    command = command.replace(padding, padding.replace(' ' * 68 + '\n', ' ' * (68 - len(extra)) + '\n'))
    patched = legacy_script(command)
    assert len(patched) == len(script) == 2470
    return command, patched

def build(out, source, source_script, logo_source, old_payload, video_display=0):
    assert video_display in (0, 1)
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    initializer = source.read_bytes()
    assert sha(initializer) == '059aba98d9401792c5111189d0e1af905b930831f8cd1c1170fb06df84cfc0cb'
    old = old_payload.read_bytes()
    assert sha(old) == 'e09a29b28da05e2bdc58b7cfba2b6ad0930da615ff2e730cf6ebb9d67d72c130'
    assert initializer.count(old) == 1
    offset = initializer.index(old)
    assert offset == 321562
    framebuffer = logo_source.read_bytes()
    assert sha(framebuffer) == '3f4c7dffe1f3e713c9648aaee55c9d4b00d2fdc38dbc803a92e48eb3b887fb31'
    grey = bytearray()
    for y in range(160, 320):
        for x in range(112, 208):
            b, g, r, a = framebuffer[(y * 320 + x) * 4:(y * 320 + x) * 4 + 4]
            assert b == g == r and a == 255
            grey.append(b)
    assert len(grey) == 96 * 160
    checksum = 2166136261
    for value in grey:
        checksum = ((checksum ^ value) * 16777619) & 0xffffffff
    (out / 'applelogo-grey.bin').write_bytes(grey)

    handoff = ROOT / 'platform/baremetal/pinephone-a32-display-handoff'
    source_dir = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff'
    original = (source_dir / 'main.c').read_text()
    start = original.index('    AhvFbConsole console;')
    end = original.index('    __asm__ volatile("dsb sy"', start)
    main_source = original[:start] + '''    if (!draw_boot_logo((volatile uint32_t *)(uintptr_t)handoff->framebuffer_base,
                        handoff->width, handoff->height, handoff->stride_bytes,
                        handoff->framebuffer_allocation_bytes,
                        (const uint8_t *)0x43008000u, LOGO_HASH)) {
        /* A cosmetic asset failure must not change the kernel entry path. */
        record(3, 0x4c01);
    }
''' + original[end:]
    main_source = main_source.replace('#include "framebuffer_console.h"', '#include "logo.h"')
    main_source = main_source.replace('args[6] != 0 ||', f'args[6] != {video_display} ||')
    (out / 'main.c').write_text(main_source)
    sources = [handoff / 'start.S', source_dir / 'enter.S', out / 'main.c', handoff / 'handoff.c']
    objects = []
    for src in sources:
        obj = out / (src.stem + '.o')
        run('clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
            '-mfloat-abi=soft', '-mfpu=none', '-ffreestanding', '-fno-builtin',
            '-fno-stack-protector', '-O2', '-Wall', '-Wextra', '-Werror',
            '-I', handoff, '-I', SOURCE_DIR, '-DKERNEL_ENTRY_PHYS=0x500607ecu',
            '-DBOOTARGS_PHYS=0x50678000u', f'-DLOGO_HASH=0x{checksum:08x}u',
            '-c', src, '-o', obj)
        objects.append(obj)
    elf = out / 'handoff.elf'
    run('ld.lld', '-T', handoff / 'link.ld', '-o', elf, *objects)
    assert not run('llvm-nm', '-u', elf).strip()
    (out / 'handoff.dis').write_bytes(run('llvm-objdump', '-d', elf))
    run('llvm-objcopy', '-O', 'binary', elf, out / 'handoff.bin')
    code = (out / 'handoff.bin').read_bytes()
    assert 0 < len(code) <= len(old) < 0x8000
    assert 0x8000 + len(grey) <= 0x10000
    # The producer still copies its unchanged 3520-byte payload; no initializer
    # relocation, Image-header change, heap change or new memory reservation.
    patched = initializer[:offset] + code + bytes(len(old) - len(code)) + initializer[offset + len(old):]
    assert len(patched) == len(initializer)
    assert patched[:offset] == initializer[:offset]
    assert patched[offset + len(old):] == initializer[offset + len(old):]
    assert b'AARCH32 KERNEL HANDOFF' not in code and b'ENTERING XNU' not in code
    (out / 'initializer.bin').write_bytes(patched)

    script = source_script.read_bytes()
    assert sha(script) == '43a013165807f7593fb71bcd93eacd4fda533527757d34be00c2b65a22e059f0'
    command, patched_script = patch_selector_compatible_script(script)
    (out / 'native.guarded.cmd').write_text(command)
    (out / 'native.guarded.scr').write_bytes(patched_script)
    report = {
        'initializer_source_sha256': sha(initializer), 'initializer_sha256': sha(patched),
        'initializer_bytes': len(patched), 'changed_region': [offset, offset + len(old)],
        'old_payload_bytes': len(old), 'new_payload_bytes': len(code),
        'logo_source_sha256': sha(framebuffer), 'logo_grey_sha256': sha(grey),
        'logo_grey_bytes': len(grey), 'logo_fnv1a': hex(checksum),
        'logo_address': '0x43008000', 'logo_end': '0x4300bc00',
        'asset_size': [96, 160], 'display_size': [192, 320], 'placement': [264, 560],
        'script_source_sha256': sha(script), 'script_sha256': sha(patched_script),
        'recovery_selector_required_script_bytes': 2470,
        'video_display_mode': video_display,
        'physical_executed': False, 'active_boot_media_written': False,
        'scope': 'Replace A32 handoff screen text; keep serial messages and kernel entry unchanged',
        'source_sha256': {str(p): sha(p.read_bytes()) for p in
                          [*sources, SOURCE_DIR / 'logo.h', Path(__file__), handoff / 'link.ld']},
    }
    (out / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('out', 'initializer', 'boot-script', 'logo-framebuffer', 'handoff-payload'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.out, args.initializer, args.boot_script,
                           args.logo_framebuffer, args.handoff_payload), indent=2))
