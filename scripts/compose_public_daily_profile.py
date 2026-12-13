#!/usr/bin/env python3
"""Compose a guarded daily profile from locally built, manifest-checked inputs.

This is the source-only version of the final private daily-profile composition
step. The inputs and output contain firmware-derived bytes and belong in work/.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from applehv.uboot_guard import crc32_guard, guarded_boot, pinephone_production_handoff
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script


ROOT = Path(__file__).resolve().parents[1]
PROFILES = {'iphone313': '7E18', 'm68ap': '4A102', 'n45ap': '4A102'}
PUBLIC_PROFILES = {'iphone-3.1.3': 'iphone313',
                   'iphone-1.1.4': 'm68ap', 'ipod-1.1.4': 'n45ap'}


def sha(path: Path) -> str:
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def checked_file(path: Path, digest: str | None = None) -> None:
    if path.is_symlink() or not path.is_file():
        raise ValueError(f'Expected a regular local file: {path}')
    if digest and sha(path) != digest:
        raise ValueError(f'Input hash mismatch: {path}')


def parse_replacements(values: list[str]) -> dict[str, Path]:
    result = {}
    for value in values:
        name, separator, location = value.partition('=')
        if not separator or Path(name).name != name or not name or not location or name in result:
            raise ValueError('Replacement must be a unique NAME=PATH')
        result[name] = Path(location).resolve()
    return result


def private_output(path: Path) -> None:
    """Refuse to place generated Apple-derived files in a visible Git tree."""
    try:
        relative = path.resolve().relative_to(ROOT)
    except ValueError:
        return
    result = subprocess.run(['git', 'check-ignore', '-q', str(relative)], cwd=ROOT)
    if result.returncode:
        raise ValueError('Output inside this repository must be Git-ignored')


def compose(code: str, parent: Path, replacements: dict[str, Path],
            out: Path, parent_sha256: str) -> dict:
    if code not in PROFILES or not re.fullmatch(r'[A-Za-z0-9.-]+', out.name):
        raise ValueError('Unknown profile or unsafe output directory name')
    private_output(out)
    parent_manifest = parent / 'manifest.json'
    checked_file(parent_manifest, parent_sha256)
    manifest = json.loads(parent_manifest.read_text())
    if manifest.get('build') != PROFILES[code] or not manifest.get('normal_profile') or manifest.get('explicit_trial'):
        raise ValueError('Parent is not the expected normal profile/build')
    if not manifest.get('physical_writes_enabled'):
        raise ValueError('Parent physical-write policy differs')
    files = manifest['files']
    names = [entry['name'] for entry in files]
    if len(names) != len(set(names)) or any(Path(name).name != name for name in names):
        raise ValueError('Parent has duplicate or unsafe file names')
    if not set(replacements) <= set(names) - {'native.guarded.cmd', 'native.guarded.scr'}:
        raise ValueError('Replacement is absent or changes a guarded script')
    if not {'native.guarded.cmd', 'native.guarded.scr'} <= set(names):
        raise ValueError('Parent lacks guarded boot scripts')
    for entry in files:
        source = parent / entry['name']
        checked_file(source, entry['sha256'])
        if source.stat().st_size != entry['bytes']:
            raise ValueError(f'Parent file size differs: {entry["name"]}')
    for source in replacements.values():
        checked_file(source)

    command = command_from_legacy((parent / 'native.guarded.scr').read_bytes())
    if command != (parent / 'native.guarded.cmd').read_text():
        raise ValueError('Parent script text and U-Boot image differ')
    header, boundary, _ = command.partition('setenv ahv_boot_guard 1\n')
    steps = re.findall(r'^  if (.*); then$', command, re.M)
    if not boundary or len(steps) <= 35:
        raise ValueError('Parent guarded boot script is incomplete')
    if not re.fullmatch(r'[A-Za-z0-9.-]+', manifest.get('profile', '')):
        raise ValueError('Parent profile identity is unsafe')
    old_directory = '/profiles/' + manifest['profile'] + '/'
    new_directory = '/profiles/' + out.name + '/'
    copied = {name: replacements.get(name, parent / name)
              for name in names if name not in ('native.guarded.cmd', 'native.guarded.scr')}
    loaders = manifest['loaders']
    for entry in loaders:
        name = entry['name']
        if name not in copied or not entry['path'].startswith(old_directory):
            raise ValueError('Parent loader path or file differs')
        address = int(entry['address'], 16) if isinstance(entry['address'], str) else entry['address']
        needles = [f'fatload {source} {address:#x} {entry["path"]}' for source in
                   ('mmc 1:3', '${devtype} ${devnum}:${distro_bootpart}')]
        matches = [needle for needle in needles if needle in steps]
        if len(matches) != 1 or steps.count(matches[0]) != 1:
            raise ValueError(f'Parent load step is ambiguous: {name}')
        index = steps.index(matches[0])
        original = (parent / name).read_bytes()
        if steps[index + 1:index + 3] != [
                f'test "${{filesize}}" = "{len(original):x}"',
                crc32_guard(address, original)]:
            raise ValueError(f'Parent size or CRC guard differs: {name}')
        data = copied[name].read_bytes()
        steps[index:index + 3] = [
            matches[0].replace(old_directory, new_directory),
            f'test "${{filesize}}" = "{len(data):x}"',
            crc32_guard(address, data),
        ]
        entry.update(path=entry['path'].replace(old_directory, new_directory), bytes=len(data))
        for field in ('sha256', 'loaded_sha256', 'ram_sha256'):
            if field in entry:
                entry[field] = sha(copied[name])
        if 'crc32' in entry:
            entry['crc32'] = zlib.crc32(data) & 0xffffffff
    steps = [step.replace(old_directory, new_directory) for step in steps]
    if not all(step in steps for step in pinephone_production_handoff()):
        raise ValueError('Production handoff is missing')
    if any('mw.l 0x01c20cb4 1' in step or 'mw.l 0x01c20cb8 0xb1' in step for step in steps):
        raise ValueError('Production script arms the trial watchdog')
    output_command = header + guarded_boot(steps)
    output_image = legacy_script(output_command)
    if command_from_legacy(output_image) != output_command:
        raise ValueError('Generated U-Boot image does not round trip')

    out.mkdir(parents=True, exist_ok=False, mode=0o700)
    for name, source in copied.items():
        shutil.copyfile(source, out / name)
    (out / 'native.guarded.cmd').write_text(output_command)
    (out / 'native.guarded.scr').write_bytes(output_image)
    manifest.update(profile=out.name, profile_directory='profiles/' + out.name,
                    status='offline-prepared-not-staged', normal_profile=True,
                    explicit_trial=False, boot_runtime_watchdog=False,
                    runtime_watchdog=False, runtime_cutoff_seconds=None,
                    final_drained_reset_fallback_preserved=True,
                    auto_camera_replay=False, selector_enabled=False,
                    physical_executed=False, hardware_executed=False,
                    apple_userland_words_modified=0, device_access=False,
                    old_primary_profiles_modified=False,
                    script_bytes=len(output_image),
                    script_sha256=sha(out / 'native.guarded.scr'),
                    public_composer='scripts/compose_public_daily_profile.py',
                    parent_manifest_sha256=parent_sha256,
                    replacements={name: sha(path) for name, path in replacements.items()})
    manifest['files'] = [
        {'name': name, 'bytes': (out / name).stat().st_size, 'sha256': sha(out / name)}
        for name in sorted(copied | {'native.guarded.cmd': out / 'native.guarded.cmd',
                                    'native.guarded.scr': out / 'native.guarded.scr'})
    ]
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return {'profile': out.name, 'parent_sha256': parent_sha256,
            'script_sha256': manifest['script_sha256'],
            'files': {entry['name']: entry['sha256'] for entry in manifest['files']}}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', choices=tuple(PUBLIC_PROFILES) + tuple(PROFILES),
                        default='iphone-3.1.3',
                        help='Defaults to the most complete 3.1.3 profile')
    parser.add_argument('--parent', type=Path, required=True)
    parser.add_argument('--parent-sha256', required=True)
    parser.add_argument('--replace', action='append', default=[], metavar='NAME=PATH')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = compose(PUBLIC_PROFILES.get(args.profile, args.profile),
                     args.parent.resolve(), parse_replacements(args.replace),
                     args.out.resolve(), args.parent_sha256)
    print(json.dumps(result, indent=2))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, IndexError) as exc:
        print(f'profile composition failed: {exc}', file=sys.stderr)
        raise SystemExit(1)
