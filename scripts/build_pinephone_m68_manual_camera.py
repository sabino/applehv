#!/usr/bin/env python3
"""Rebuild the accepted 4A102 camera with manual input; no device access."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.camera_manual_profile import replace_camera_payload
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script

REPORT_SHA = '131f1adc31e8f801d7b8cfd77d68685409245fe99351ed53c483911aa2645da1'
PROFILE_SHA = '15c2f974ced71091ff18d566737d06487a4e3bd8cba34933a34862dffe33d38f'
MODULE_SHA = '8b8d5c8f6a85ec6cfa0900b5626f020d2740ed01a3268dfccd2c11e112192409'
SHARED = 'platform/native/pinephone-xnu-input/'
PRIVATE = 'work/camera-app-20261001-001/'
SOURCES = tuple(SHARED + n for n in (
    'camera_bridge.c', 'camera_still.c', 'camera_preview.c', 'camera_session.c',
    'camera_capture.c', 'camera_counter.c', 'camera_gate0.c', 'camera_memory.c',
    'usb_input.c')) + ('work/camera-viewfinder-20261001-001/probe10/settings.generated.c',
                     PRIVATE + 'camera_native_diag22.c', PRIVATE + 'bindings22.c')
RELOCATED = {
    'work/camera-viewfinder-20261001-001/probe10/settings.generated.c':
        SHARED + 'm68-camera22/settings.generated.c',
    PRIVATE + 'camera_native_diag22.c': SHARED + 'm68-camera22/camera_native_diag22.c',
    PRIVATE + 'bindings22.c': SHARED + 'm68-camera22/bindings22.c',
    PRIVATE + 'ui_replay.c': SHARED + 'm68-camera22/ui_replay.c',
    PRIVATE + 'build_camera22.py': SHARED + 'm68-camera22/historical_build_camera22.py',
}


def source_path(tree, name):
    """Prefer the byte-identical tracked source for an archived work path."""
    relocated = RELOCATED.get(name)
    if relocated is not None and (tree / relocated).is_file():
        return tree / relocated
    return tree / name


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def build(source_tree, profile, report_path, out):
    source_tree, profile, report_path, out = (
        Path(p).resolve() for p in (source_tree, profile, report_path, out))
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Output must be a new directory under work/')
    if digest(report_path) != REPORT_SHA or digest(profile / 'manifest.json') != PROFILE_SHA:
        raise ValueError('Accepted camera report or profile differs')
    old = json.loads(report_path.read_text())
    manifest = json.loads((profile / 'manifest.json').read_text())
    for name, expected in old['source_sha256'].items():
        if digest(source_path(source_tree, name)) != expected:
            raise ValueError('Accepted camera source differs: ' + name)
    for record in manifest['files']:
        if digest(profile / record['name']) != record['sha256']:
            raise ValueError('Accepted profile payload differs: ' + record['name'])
    out.mkdir(); module = out / 'module'; module.mkdir()
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic',
             '-fno-unwind-tables', '-Os', '-ffunction-sections', '-fdata-sections',
             '-DAHV_CAMERA_APP_BACKEND=1', '-Wall', '-Wextra', '-Werror',
             '-I', str(source_tree / SHARED)]
    commands = []
    def run(command):
        command = list(map(str, command)); commands.append(command)
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (module / f'command-{len(commands):03}.log').write_bytes(result.stdout)
        (module / 'commands.json').write_text(json.dumps(commands, indent=2) + '\n')
        if result.returncode:
            raise RuntimeError(result.stdout.decode(errors='replace'))
        return result.stdout
    objects = []
    for name in (*SOURCES, PRIVATE + 'ui_replay.c'):
        source = source_path(source_tree, name); obj = module / (source.name + '.o')
        optimization = [] if source.name in ('camera_preview.c', 'camera_still.c') else ['-Oz']
        run(['clang', *flags, *optimization, '-c', source, '-o', obj]); objects.append(obj)
    link = module / 'module.ld'
    link.write_text('SECTIONS { . = 0xc06b4000; .text : { *(.text*) *(.rodata*) '
                    '*(.data*) *(.bss*) } . = ALIGN(4); camera_end = .; /DISCARD/ : '
                    '{ *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
                    'ASSERT(camera_end <= 0xc06bc000, "camera overflow")\n')
    def relink(items, stem):
        elf, binary = module / (stem + '.elf'), module / (stem + '.bin')
        run(['ld.lld', '--gc-sections', '--undefined=ahv_camera_app_bsd_boot',
             '-T', link, '--entry=ahv_camera_native_probe', *items, '-o', elf])
        if run(['llvm-nm', '-u', elf]).strip():
            raise ValueError('Unresolved camera symbol')
        run(['llvm-objcopy', '-O', 'binary', elf, binary])
        return elf, binary
    _, original = relink(objects, 'accepted')
    if digest(original) != MODULE_SHA:
        raise ValueError('Fresh original camera rebuild is not byte-identical')
    manual = ROOT / SHARED / 'camera_manual_input.c'
    obj = module / 'camera_manual_input.c.o'
    run(['clang', *flags, '-Oz', '-c', manual, '-o', obj])
    elf, binary = relink([*objects[:-1], obj], 'camera')
    symbols = {words[2]: '0x' + words[0] for line in run(['llvm-nm', '-an', elf]).decode().splitlines()
               if len(words := line.split()) == 3}
    new = dict(module_entry=symbols['ahv_camera_native_probe'],
               module_sha256=digest(binary), module_bytes=binary.stat().st_size,
               symbols=symbols, original_source_rebuild_byte_identical=True,
               accepted_source_report_sha256=REPORT_SHA, manual_input_only=True,
               ui_replay_linked=False, source_sha256={**old['source_sha256'],
               SHARED + 'camera_manual_input.c': digest(manual)}, commands=commands)
    new['public_source_paths'] = {name: RELOCATED[name] for name in RELOCATED}
    new['additional_header_sha256'] = {str(p.relative_to(source_tree)): digest(p)
                                      for p in (source_tree / SHARED).glob('*.h')
                                      if str(p.relative_to(source_tree)) not in old['source_sha256']}
    new['source_sha256'].pop(PRIVATE + 'ui_replay.c')
    audio, timer = replace_camera_payload((profile / 'audio.bin').read_bytes(),
                                          (profile / 'timer.bin').read_bytes(),
                                          binary.read_bytes(), old, new)
    target = out / 'profile'; target.mkdir()
    for record in manifest['files']:
        shutil.copyfile(profile / record['name'], target / record['name'])
    (target / 'audio.bin').write_bytes(audio); (target / 'timer.bin').write_bytes(timer)
    command = command_from_legacy((target / 'native.guarded.scr').read_bytes())
    old_size = format((profile / 'audio.bin').stat().st_size, 'x')
    needle = f'"{old_size}"; then echo size:audio'
    if command.count(needle) != 1:
        raise ValueError('Accepted audio loader size guard differs')
    command = command.replace(needle, f'"{len(audio):x}"; then echo size:audio')
    (target / 'native.guarded.scr').write_bytes(legacy_script(command))
    manifest.update(profile='m68ap-camera-manual-input', status='built_not_executed',
                    accepted_parent_manifest_sha256=PROFILE_SHA, manual_input_only=True,
                    ui_replay_linked=False, synthetic_input_enabled=False,
                    camera_manual_module_sha256=new['module_sha256'])
    manifest['files'] = [dict(name=p.name, bytes=p.stat().st_size, sha256=digest(p))
                         for p in sorted(target.iterdir())]
    (target / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    new.update(profile_manifest_sha256=digest(target / 'manifest.json'),
               kernel_byte_identical=digest(target / 'kernel.bin') == digest(profile / 'kernel.bin'),
               timer_byte_identical=timer == (profile / 'timer.bin').read_bytes(),
               physical_executed=False, device_writes=False, apple_userland_words_modified=0)
    (out / 'report.json').write_text(json.dumps(new, indent=2) + '\n')
    return {key: value for key, value in new.items() if key not in ('symbols', 'source_sha256', 'commands')}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('accepted-source-tree', 'accepted-profile', 'accepted-report', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.accepted_source_tree, args.accepted_profile,
                           args.accepted_report, args.out), indent=2))
