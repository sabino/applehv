#!/usr/bin/env python3
"""Compose the guarded 4A102 M68 Camera/halt parent in ignored work only."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil


ROOT = Path(__file__).resolve().parents[1]


def sha(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def compose(manual, halt, out):
    work = (ROOT / 'work').resolve()
    manual, halt, out = (Path(p).resolve() for p in (manual, halt, out))
    if not all(p.is_relative_to(work) for p in (manual, halt, out)):
        raise ValueError('all paths must be beneath ignored work/')
    if out.exists():
        raise FileExistsError(out)
    manifest_path = manual / 'manifest.json'
    manifest = json.loads(manifest_path.read_text())
    if manifest.get('build') != '4A102':
        raise ValueError('expected a 4A102 manual Camera parent')
    for entry in manifest['files']:
        name = entry['name']
        if Path(name).name != name or sha(manual / name) != entry['sha256']:
            raise ValueError(f'parent file mismatch: {name}')
    halt_report_path = halt / 'report.json'
    halt_report = json.loads(halt_report_path.read_text())
    if halt_report.get('build') != '4A102':
        raise ValueError('expected a 4A102 halt parent')
    for name, key in (('kernel.bin', 'kernel_sha256'),
                      ('timer.bin', 'timer_sha256')):
        if sha(halt / name) != halt_report[key]:
            raise ValueError(f'halt payload mismatch: {name}')

    out.mkdir()
    for entry in manifest['files']:
        name = entry['name']
        shutil.copyfile(manual / name, out / name)
        if sha(out / name) != entry['sha256']:
            raise RuntimeError(f'copy mismatch: {name}')
    for name in ('kernel.bin', 'timer.bin'):
        shutil.copyfile(halt / name, out / name)
        if sha(out / name) != halt_report[name.removesuffix('.bin') + '_sha256']:
            raise RuntimeError(f'copy mismatch: {name}')

    manifest.update(
        profile='m68ap-manual-camera-final-halt-candidate',
        status='built_and_qemu_route_checked_not_installed',
        source_manifest_sha256=sha(manifest_path),
        final_halt_report_sha256=sha(halt_report_path),
        final_halt_payload_sha256=halt_report['payload_sha256'],
        stock_bsd_shutdown_required=True,
        authoritative_storage_drain_required=True,
        physical_poweroff_accepted=False,
        physical_executed=False,
        staged=False,
    )
    manifest['files'] = [dict(name=p.name, bytes=p.stat().st_size, sha256=sha(p))
                         for p in sorted(out.iterdir())]
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return {'profile': str(out), 'manifest_sha256': sha(out / 'manifest.json'),
            'physical_executed': False, 'device_accessed': False}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manual', type=Path, required=True)
    parser.add_argument('--halt', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(compose(args.manual, args.halt, args.out), indent=2))
