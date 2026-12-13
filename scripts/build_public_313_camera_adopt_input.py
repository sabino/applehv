#!/usr/bin/env python3
"""Relink the accepted 7E18 input module to the final Camera entry points.

All input objects, reports, and output binaries remain in ignored work/.
This ports the final input relink without copying the historical build output.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-input'
OBJECTS = (
    'native_start', 'native_buttons', 'physical_buttons', 'buttons',
    'twi0_probe', 'gt917s_config', 'touch_spi_observe', 'native_spi',
    'z2_spi', 'goodix', 'mt44', 'touch_bridge', 'touch_mem',
    'axp803_battery', 'battery_native', 'usb_input', 'native_shutdown',
    'poweroff', 'native_halt',
)
ACCEPTED_INPUT_SHA256 = '03942b0c7e752f811b5b6ce1c9506e2db205ea0323693bd63c1462d97660934e'
ACCEPTED_CAMERA_PROBE = 0xc085315c


def sha(path: Path) -> str:
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def checked(path: Path, expected: str) -> None:
    if path.is_symlink() or not path.is_file() or sha(path) != expected:
        raise ValueError(f'Missing or changed input: {path}')


def build(parent: Path, camera_report: Path, camera_payload: Path, out: Path) -> dict:
    if parent.is_symlink() or camera_report.is_symlink() or camera_payload.is_symlink():
        raise ValueError('Inputs must not be symlinks')
    parent, camera_report, camera_payload, out = (
        path.resolve() for path in (parent, camera_report, camera_payload, out)
    )
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory under ignored work/')
    old_report_path = parent / 'report.json'
    if old_report_path.is_symlink() or not old_report_path.is_file():
        raise ValueError('Input report must be a regular file')
    old = json.loads(old_report_path.read_text())
    camera = json.loads(camera_report.read_text())
    if old.get('build') != '7E18' or camera.get('build') != '7E18':
        raise ValueError('Both reports must describe exact 7E18 builds')
    if old.get('module_payload_sha256') != ACCEPTED_INPUT_SHA256:
        raise ValueError('Input parent is not the accepted module')
    checked(parent / 'native_buttons.bin', ACCEPTED_INPUT_SHA256)
    checked(parent / 'native_abi.h', old['binding_header_sha256'])
    checked(camera_payload, camera['sha256'])
    if camera_payload.stat().st_size != camera['bytes']:
        raise ValueError('Camera payload size differs from its report')
    if camera.get('base') != '0xc0850000':
        raise ValueError('Camera placement differs')
    for name, digest in old['adapter_source_sha256'].items():
        if Path(name).name != name:
            raise ValueError('Unsafe source name in parent report')
        checked(SOURCE / name, digest)
    for name in OBJECTS:
        if name != 'native_buttons':
            path = parent / (name + '.o')
            if path.is_symlink() or not path.is_file():
                raise ValueError(f'Missing parent object: {path}')
    link = parent / 'input.ld'
    if link.is_symlink() or not link.is_file():
        raise ValueError('Missing parent linker script')

    out.mkdir(mode=0o700)
    commands = []

    def run(command: list[str | Path]) -> bytes:
        command = list(map(str, command))
        commands.append(command)
        result = subprocess.run(command, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, check=False)
        (out / f'command-{len(commands):03}.log').write_bytes(result.stdout)
        (out / 'commands.json').write_text(json.dumps(commands, indent=2) + '\n')
        if result.returncode:
            raise RuntimeError(f'{command[0]} failed; see {out / "commands.json"}')
        return result.stdout

    flags = [
        'clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
        '-Os', '-ffreestanding', '-fno-builtin', '-fno-pic',
        '-mfloat-abi=soft', '-fno-stack-protector', '-fno-unwind-tables',
        '-fno-exceptions', '-ffixed-r9', '-include', parent / 'native_abi.h',
        '-DAHV_NATIVE_BATTERY=1', '-DAHV_USB_INPUT_SOURCE_MA=900',
        '-DAHV_CAMERA_GATE0=1', '-DAHV_TOUCH_GATE0=1',
        '-DAHV_TOUCH_RESPONDER=1', '-DAHV_TOUCH_DELIVERY=1',
    ]

    def relink(stem: str, probe: int, shutdown: int) -> tuple[Path, bytes]:
        obj, elf, binary = (out / (stem + suffix)
                            for suffix in ('.o', '.elf', '.bin'))
        run([*flags, f'-DAHV_CAMERA_PROBE_VA={probe}',
             f'-DAHV_CAMERA_SHUTDOWN_VA={shutdown}', '-c',
             SOURCE / 'native_buttons.c', '-o', obj])
        objects = [obj if name == 'native_buttons' else parent / (name + '.o')
                   for name in OBJECTS]
        run(['ld.lld', '-T', link, '--entry=ahv_native_button_start',
             *objects, '-o', elf])
        if run(['llvm-nm', '-u', elf]).strip():
            raise ValueError('Unresolved input module symbols')
        run(['llvm-objcopy', '-O', 'binary', elf, binary])
        return binary, run(['llvm-nm', '-an', elf])

    baseline, old_symbols = relink('accepted', ACCEPTED_CAMERA_PROBE,
                                   int(old['camera_shutdown_va'], 0))
    checked(baseline, ACCEPTED_INPUT_SHA256)
    current, new_symbols = relink('input', int(camera['entry'], 0),
                                  int(camera['shutdown_entry'], 0))
    if old_symbols != new_symbols:
        raise ValueError('Relink moved input symbol addresses')
    before, after = baseline.read_bytes(), current.read_bytes()
    if len(before) != len(after) or len(after) != old['module_bytes']:
        raise ValueError('Input module size changed')
    changes = [index for index in range(0, len(after), 4)
               if before[index:index + 4] != after[index:index + 4]]
    if len(changes) != 2:
        raise ValueError('Expected exactly two changed instruction words')
    for index in changes:
        a = int.from_bytes(before[index:index + 4], 'little')
        b = int.from_bytes(after[index:index + 4], 'little')
        if a & 0xfff00000 != b & 0xfff00000 or a & 0xfff00000 != 0xe3000000 \
                or a & 0xfff0f000 != b & 0xfff0f000:
            raise ValueError(f'Changed instruction is not the guarded MOVW at {index}')
    report = {
        'build': '7E18', 'status': 'offline-built-not-executed',
        'old_rebuild_byte_identical': True,
        'entry_addresses_unchanged': True, 'changed_instruction_words': changes,
        'input_sha256': sha(current), 'camera_entry': camera['entry'],
        'camera_shutdown_entry': camera['shutdown_entry'],
        'camera_report_sha256': sha(camera_report),
        'camera_payload_sha256': sha(camera_payload),
        'old_input_report_sha256': sha(old_report_path),
        'apple_userland_text_changes': 0, 'device_access': False,
    }
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('input-parent', 'camera-report', 'camera-payload', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.input_parent, args.camera_report,
                           args.camera_payload, args.out), indent=2))
