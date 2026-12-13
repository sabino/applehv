#!/usr/bin/env python3
"""Compose private-input production profiles using only tracked source logic.

The firmware-derived parent files and generated payloads stay in an ignored
work directory. This script never stages or writes a physical device.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from applehv.uboot_guard import crc32_guard, guarded_boot, pinephone_production_handoff
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.compose_public_daily_profile import (PUBLIC_PROFILES, checked_file,
                                                   private_output, sha)


def verified_parent(parent: Path, expected_sha256: str,
                    file_lock: Path | None = None) -> dict:
    checked_file(parent / 'manifest.json', expected_sha256)
    manifest = json.loads((parent / 'manifest.json').read_text())
    if 'files' not in manifest:
        if file_lock is None:
            raise ValueError('Parent without a file inventory requires --parent-file-lock')
        checked_file(file_lock)
        locked = json.loads(file_lock.read_text())
        manifest['files'] = locked['files']
        if 'build' not in manifest:
            manifest['build'] = locked['build']
    names = [entry['name'] for entry in manifest['files']]
    if len(names) != len(set(names)) or any(Path(name).name != name for name in names):
        raise ValueError('Parent has duplicate or unsafe file names')
    for entry in manifest['files']:
        source = parent / entry['name']
        checked_file(source, entry['sha256'])
        if source.stat().st_size != entry['bytes']:
            raise ValueError(f'Parent file size differs: {entry["name"]}')
    return manifest


def write_profile(out: Path, source_files: dict[str, Path], command: str,
                  manifest: dict, parent_sha256: str) -> dict:
    if not re.fullmatch(r'[A-Za-z0-9.-]+', out.name):
        raise ValueError('Unsafe output profile name')
    private_output(out)
    if 'native.guarded.cmd' in source_files or 'native.guarded.scr' in source_files:
        raise ValueError('Generated script must not be copied from a parent')
    for source in source_files.values():
        checked_file(source)
    script = legacy_script(command)
    if command_from_legacy(script) != command:
        raise ValueError('Generated U-Boot script does not round trip')
    out.mkdir(parents=True, exist_ok=False, mode=0o700)
    for name, source in source_files.items():
        shutil.copyfile(source, out / name)
    (out / 'native.guarded.cmd').write_text(command)
    (out / 'native.guarded.scr').write_bytes(script)
    manifest.update(profile=out.name, profile_directory='profiles/' + out.name,
                    normal_profile=True, explicit_trial=False,
                    boot_runtime_watchdog=False, runtime_watchdog=False,
                    script_bytes=len(script), script_sha256=sha(out / 'native.guarded.scr'),
                    public_composer='scripts/compose_public_production_profile.py',
                    parent_manifest_sha256=parent_sha256)
    manifest['files'] = [
        {'name': name, 'bytes': (out / name).stat().st_size, 'sha256': sha(out / name)}
        for name in sorted(source_files | {'native.guarded.cmd': out / 'native.guarded.cmd',
                                          'native.guarded.scr': out / 'native.guarded.scr'})
    ]
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return {'profile': out.name, 'script_sha256': manifest['script_sha256'],
            'files': {entry['name']: entry['sha256'] for entry in manifest['files']}}


def compose_313(parent: Path, parent_sha256: str, out: Path) -> dict:
    manifest = verified_parent(parent, parent_sha256)
    if (manifest.get('build') != '7E18' or not manifest.get('normal_profile') or
            manifest.get('trigger_polls') != 0 or not manifest.get('physical_writes_enabled') or
            manifest.get('timed_watchdog') or manifest.get('allocator_frontier') != '0x50900000' or
            manifest.get('kernel_ram_word_checks') or manifest.get('initializer_ram_word_checks')):
        raise ValueError('7E18 parent does not have the accepted production preconditions')
    command = command_from_legacy((parent / 'native.guarded.scr').read_bytes())
    if command != (parent / 'native.guarded.cmd').read_text():
        raise ValueError('Parent U-Boot script and text differ')
    header, boundary, _ = command.partition('setenv ahv_boot_guard 1\n')
    steps = re.findall(r'^  if (.*); then$', command, re.M)
    retired = 'mw.l 0x01c20cb4 0 && mw.l 0x01c20cb8 0'
    if not boundary or len(steps) != 51 or steps.count(retired) != 1:
        raise ValueError('Unexpected 7E18 parent boot steps')
    index = steps.index(retired)
    steps[index:index + 1] = pinephone_production_handoff()
    steps.insert(2, 'mw.b 0x50840000 0 0xc0000')
    if not re.fullmatch(r'[A-Za-z0-9.-]+', manifest.get('profile', '')):
        raise ValueError('Parent profile identity is unsafe')
    old_directory = '/profiles/' + manifest['profile'] + '/'
    new_directory = '/profiles/' + out.name + '/'
    steps = [step.replace(old_directory, new_directory) for step in steps]
    output = header + guarded_boot(steps)
    if old_directory in output or retired in output or output.count('setexpr.l') != 1:
        raise ValueError('7E18 production boot command is incomplete')
    sources = {entry['name']: parent / entry['name'] for entry in manifest['files']
               if entry['name'] not in ('native.guarded.cmd', 'native.guarded.scr')}
    for entry in manifest['loaders']:
        if not entry['path'].startswith(old_directory):
            raise ValueError('Parent loader path differs')
        entry['path'] = entry['path'].replace(old_directory, new_directory)
    manifest.update(boot_method='eMMC visible menu, isolated AHVBOOT production directory',
                    physical_writes_enabled=True,
                    driver_slot_zeroing={'physical': '0x50840000', 'bytes': 786432,
                                         'before_driver_loads': True},
                    production_handoff=pinephone_production_handoff())
    return write_profile(out, sources, output, manifest, parent_sha256)


def compose_legacy(code: str, parent: Path, parent_sha256: str,
                   timer: Path, timer_report: Path, out: Path,
                   replacement_kernel: Path | None = None,
                   parent_file_lock: Path | None = None) -> dict:
    if code not in ('m68ap', 'n45ap'):
        raise ValueError('Unknown legacy profile')
    manifest = verified_parent(parent, parent_sha256, parent_file_lock)
    if manifest.get('build') != '4A102':
        raise ValueError('Legacy parent build differs')
    checked_file(timer_report)
    report = json.loads(timer_report.read_text())
    if not report.get('passed') or not report.get('production') or report.get('boot_runtime_watchdog_arm'):
        raise ValueError('Timer report is not for production')
    checked_file(timer, report['timer_sha256'])
    if replacement_kernel:
        checked_file(replacement_kernel)
    kernel = replacement_kernel or parent / 'kernel.bin'
    checked_file(kernel, report['kernel_input_sha256'])
    script = command_from_legacy((parent / 'native.guarded.scr').read_bytes())
    loads = re.findall(
        r'fatload (?:\$\{devtype\} \$\{devnum\}:\$\{distro_bootpart\}|mmc 1:3) '
        r'(0x[0-9a-f]+) (/(?:profiles/m68ap|native)/([A-Za-z0-9.-]+))', script)
    if len(loads) != 12 or len({name for _, _, name in loads}) != 12:
        raise ValueError('Expected twelve unique legacy payload loads')
    pinned_names = {entry['name'] for entry in manifest['files']}
    load_names = {name for _, _, name in loads}
    if not load_names <= pinned_names:
        raise ValueError('One or more legacy loads lack file-hash pins')
    sources = {name: parent / name for name in load_names}
    sources.update({'timer.bin': timer, 'kernel.bin': kernel})
    steps = ['setenv stdout serial', 'setenv stderr serial',
             'gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107',
             'mw.b 0x50670000 0 0x70000']
    loaders = []
    for address, _, name in loads:
        if name not in sources:
            raise ValueError(f'Legacy payload missing: {name}')
        data = sources[name].read_bytes()
        path = '/profiles/' + out.name + '/' + name
        steps += [f'fatload mmc 1:3 {address} {path}',
                  f'test "${{filesize}}" = "{len(data):x}"',
                  crc32_guard(int(address, 16), data)]
        loaders.append({'name': name, 'address': address, 'path': path,
                        'bytes': len(data), 'sha256': sha(sources[name])})
    steps += pinephone_production_handoff() + [
        'test -z "${bootargs}" || setenv bootargs', 'test -z "${bootargs}"',
        f'echo AHV_EMMC_PRODUCTION {code} boot-runtime-watchdog=off',
    ]
    command = guarded_boot(steps)
    output_manifest = {
        'schema_version': 1, 'build': '4A102',
        'guest_product': 'iPhone1,1' if code == 'm68ap' else 'iPod1,1',
        'physical_executed': False, 'selector_enabled': False,
        'physical_writes_enabled': True, 'writes_volatile_only': False,
        'runtime_cutoff_seconds': None, 'auto_camera_replay': False,
        'production_timer_report_sha256': sha(timer_report), 'loaders': loaders,
        'production_handoff': pinephone_production_handoff(),
        'cpu_clock_changed': False, 'old_primary_profiles_modified': False,
        'raw_region_writes': False,
    }
    return write_profile(out, sources, command, output_manifest, parent_sha256)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', choices=tuple(PUBLIC_PROFILES) +
                        ('iphone313', 'm68ap', 'n45ap'),
                        default='iphone-3.1.3',
                        help='Defaults to the most complete 3.1.3 profile')
    parser.add_argument('--parent', type=Path, required=True)
    parser.add_argument('--parent-sha256', required=True)
    parser.add_argument('--timer', type=Path)
    parser.add_argument('--timer-report', type=Path)
    parser.add_argument('--kernel', type=Path)
    parser.add_argument('--parent-file-lock', type=Path,
                        help='Required when the parent manifest lacks a file inventory')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    parent = args.parent.resolve()
    out = args.out.resolve()
    code = PUBLIC_PROFILES.get(args.profile, args.profile)
    if code == 'iphone313':
        if args.timer or args.timer_report or args.kernel:
            parser.error('7E18 production accepts only the parent profile')
        result = compose_313(parent, args.parent_sha256, out)
    else:
        if not args.timer or not args.timer_report:
            parser.error('legacy production requires --timer and --timer-report')
        result = compose_legacy(code, parent, args.parent_sha256,
                                args.timer.resolve(), args.timer_report.resolve(), out,
                                args.kernel.resolve() if args.kernel else None,
                                args.parent_file_lock.resolve() if args.parent_file_lock else None)
    print(json.dumps(result, indent=2))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, IndexError) as exc:
        print(f'production composition failed: {exc}', file=sys.stderr)
        raise SystemExit(1)
