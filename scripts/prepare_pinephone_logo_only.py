#!/usr/bin/env python3
"""Prepare an isolated logo-only initializer and graphics-mode boot arguments.

No hardware writes. Pinned original-source ELF boundaries allow small in-place
changes without relinking the board's hardware initialization or A32 producer.
"""
import argparse
import json
from pathlib import Path
import struct

from prepare_pinephone_handoff_logo import build, ROOT, run, sha
from build_pinephone_uboot_bundle import legacy_script

BASE = 0x40080000
PATTERN = 0x400bc47c
PATTERN_BYTES = 0x228
EARLY = PATTERN + 4
ELF_SHA = '41822c906c82a87a4e2402fa63dacb69dba303433b024611d7a2adacf0e20d3b'
ARGS_SHA = '3df9b2b41aa5e08cee51e913ad543d3d040e2f343bb8ea82cdc949e4cbcd4ba5'


def bl(source, destination):
    delta = destination - source
    assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
    return struct.pack('<I', 0x94000000 | ((delta // 4) & 0x3ffffff))


def prepare(options):
    out = options.out.resolve()
    assert sha(options.initializer_elf.read_bytes()) == ELF_SHA
    bootargs = options.bootargs.read_bytes()
    assert sha(bootargs) == ARGS_SHA
    report = build(out, options.initializer, options.boot_script,
                   options.logo_framebuffer, options.handoff_payload,
                   video_display=1)
    raw = out / 'initializer-elf-original.bin'
    run('llvm-objcopy', '-O', 'binary', options.initializer_elf, raw)
    original = options.initializer.read_bytes()
    elf_raw = bytearray(raw.read_bytes())
    # Previously reviewed booti Image text_offset correction, not executable code.
    assert elf_raw[10] == 0x48 and original[10] == 0x08
    elf_raw[10] = 0x08
    assert bytes(elf_raw) == original
    symbols = {}
    for line in run('llvm-nm', '-S', options.initializer_elf).decode().splitlines():
        parts = line.split()
        if len(parts) == 4:
            symbols[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
    assert symbols['pinephone_display_test_pattern'] == (PATTERN, PATTERN_BYTES)
    assert symbols['pinephone_display_boot_text'] == (0x400bc6e4, 0x2fc)
    assert symbols['display_clean_buffers'] == (0x400bc6a4, 0x40)

    source = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff/early_logo.c'
    run('clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
        '-mgeneral-regs-only', '-ffreestanding', '-fno-builtin',
        '-fno-stack-protector', '-Os', '-Wall', '-Wextra', '-Werror',
        '-c', source, '-o', out / 'early-logo.o')
    linker = out / 'early-logo.ld'
    linker.write_text(f'''SECTIONS {{
      . = {EARLY:#x}; .text : {{ *(.text*) *(.rodata*) }}
      /DISCARD/ : {{ *(.comment*) *(.ARM.exidx*) *(.eh_frame*) }}
    }}
    display_clean_buffers = 0x400bc6a4;
    ASSERT(SIZEOF(.text) <= {PATTERN_BYTES - 4}, "early logo exceeds pattern slot")
    ''')
    run('ld.lld', '-T', linker, '-e', 'ahv_early_boot_logo',
        '-o', out / 'early-logo.elf', out / 'early-logo.o')
    assert not run('llvm-nm', '-u', out / 'early-logo.elf').strip()
    run('llvm-objcopy', '-O', 'binary', out / 'early-logo.elf', out / 'early-logo.bin')
    code = (out / 'early-logo.bin').read_bytes()
    (out / 'early-logo.dis').write_bytes(run('llvm-objdump', '-d', out / 'early-logo.elf'))
    patched = bytearray((out / 'initializer.bin').read_bytes())
    changes = []

    def replace(address, before, after, reason):
        assert len(before) == len(after)
        offset = address - BASE
        assert bytes(patched[offset:offset + len(before)]) == before
        patched[offset:offset + len(before)] = after
        changes.append({'address': hex(address), 'offset': offset,
                        'bytes': len(after), 'reason': reason,
                        'before_sha256': sha(before), 'after_sha256': sha(after)})

    # The old call from bringup sees RET, while the early hook enters at +4.
    slot = struct.pack('<I', 0xd65f03c0) + code
    assert len(slot) <= PATTERN_BYTES
    slot += bytes(PATTERN_BYTES - len(slot))
    replace(PATTERN, original[PATTERN - BASE:PATTERN - BASE + PATTERN_BYTES],
            slot, 'replace RGB/overlay pattern with early logo code; old entry returns')
    replace(0x400bb24c, bl(0x400bb24c, 0x40084bd8), bl(0x400bb24c, EARLY),
            'draw before backlight and display initialization instead of clearing base')
    replace(0x400bca4c, bl(0x400bca4c, 0x40084bd8), struct.pack('<I', 0xd503201f),
            'videoinfo query preserves base pixels; transparent overlay clears remain')
    text_address, text_size = symbols['pinephone_display_boot_text']
    replace(text_address, original[text_address - BASE:text_address - BASE + text_size],
            struct.pack('<II', 0x52800000, 0xd65f03c0) + bytes(text_size - 8),
            'remove diagnostic text and 700/900 ms cosmetic delays; return success')
    assert len(patched) == len(original)
    allowed = [(x['offset'], x['offset'] + x['bytes']) for x in changes]
    allowed.append(tuple(report['changed_region']))
    assert all(x == y or any(a <= i < b for a, b in allowed)
               for i, (x, y) in enumerate(zip(original, patched)))
    (out / 'initializer.bin').write_bytes(patched)

    args = bytearray(bootargs)
    assert struct.unpack_from('<6I', args, 0x14) == (0x47c00000, 0, 2880, 720, 1440, 32)
    commandline = args[0x38:].split(b'\0', 1)[0].split()
    assert b'serial=1' in commandline and b'-v' not in commandline
    assert b'io=0xffdf8fff' in commandline
    struct.pack_into('<I', args, 0x18, 1)
    assert [i for i, (a, b) in enumerate(zip(args, bootargs)) if a != b] == [0x18]
    (out / 'bootargs.bin').write_bytes(args)

    # Explicitly keep loader output on UART, within the selector's fixed budget.
    command = (out / 'native.guarded.cmd').read_text()
    command = command.replace('echo AppleHV XNU boot attempt\n', '')
    command = command.replace('echo Entering XNU\n', '')
    command = 'setenv stdout serial\nsetenv stderr serial\n' + command
    padding = 2470 - 72 - len(command.encode('ascii'))
    assert padding >= 0
    command = command.replace('booti 0x40080000', ' ' * padding + 'booti 0x40080000')
    script = legacy_script(command)
    assert len(script) == 2470
    (out / 'native.guarded.cmd').write_text(command)
    (out / 'native.guarded.scr').write_bytes(script)
    report.update({
        'scope': 'earliest initializer logo, no RGB/text pages, XNU graphics display mode',
        'initializer_sha256': sha(patched), 'initializer_elf_sha256': ELF_SHA,
        'initializer_changes': changes, 'early_logo_code_bytes': len(code),
        'bootargs_source_sha256': sha(bootargs), 'bootargs_sha256': sha(args),
        'script_sha256': sha(script), 'early_logo_source_sha256': sha(source.read_bytes()),
        'preparer_sha256': sha(Path(__file__).read_bytes()),
        'kernel_timer_console_tree_changes': False,
        'physical_executed': False, 'active_boot_media_written': False,
    })
    (out / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('out', 'initializer', 'initializer-elf', 'boot-script',
                 'logo-framebuffer', 'handoff-payload', 'bootargs'):
        parser.add_argument('--' + name, type=Path, required=True)
    print(json.dumps(prepare(parser.parse_args()), indent=2))
