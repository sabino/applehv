#!/usr/bin/env python3
"""Seed an offline 7E18 data volume from the user's verified HFS root."""
import argparse
import hashlib
import io
import json
import os
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.hfs_volume import Volume, sha

parser = argparse.ArgumentParser(description=__doc__)
for option in ('source', 'formatter', 'fsck', 'hfsplus', 'out'):
    parser.add_argument('--' + option, type=Path, required=True)
args = parser.parse_args()
SOURCE, FORMATTER, FSCK, HFS, OUT = (getattr(args, name).resolve() for name in
                                    ('source', 'formatter', 'fsck', 'hfsplus', 'out'))
work_root = (ROOT / 'work').resolve()
if not all(path.is_relative_to(work_root) for path in
           (SOURCE, FORMATTER, FSCK, HFS, OUT)):
    parser.error('all inputs and output must be beneath ignored work/')
if OUT.exists():
    parser.error('output directory already exists')
SOURCE_SHA = 'c3251e7f092c939d5818e92086cb47680981cfb03731de7b55d238c942eb5e82'
DATA_BYTES = 512 * 1024**2
report = {'schema_version': 1, 'passed': False, 'physical_device_written': False,
          'qemu_executed': False, 'source': str(SOURCE), 'source_sha256': SOURCE_SHA,
          'source_bytes': SOURCE.stat().st_size, 'input_opened_read_only': True,
          'activation_state_seeded': False, 'prior_1x_data_imported': False,
          'commands': [], 'tools': {str(p): sha(p) for p in [FORMATTER, FSCK, HFS]}}


def save(name, value):
    with (OUT / name).open('x') as handle:
        json.dump(value, handle, indent=2)
        handle.write('\n')


def run(name, arguments, accepted=(0,)):
    completed = subprocess.run([str(arg) for arg in arguments], capture_output=True)
    with (OUT / name).open('xb') as handle:
        handle.write(completed.stdout + completed.stderr)
    report['commands'].append({'argv': [str(arg) for arg in arguments],
                               'exit': completed.returncode, 'log': name})
    assert completed.returncode in accepted, (name, completed.returncode)
    return completed.returncode


def verify_seed(path, expected):
    volume = Volume(path)
    mismatches = []
    for name, source in expected.items():
        target = volume.entries.get(name)
        if target is None:
            mismatches.append({'path': name, 'missing': True})
            continue
        target = volume.public(target)
        keys = ['record_type', 'uid', 'gid', 'mode', 'admin_flags', 'owner_flags',
                'bytes', 'resource_bytes']
        if source['record_type'] == 2:
            keys.append('sha256')
        for key in keys:
            if source[key] != target[key]:
                mismatches.append({'path': name, 'key': key,
                                   'expected': source[key], 'actual': target[key]})
    extras = sorted(set(volume.entries) - set(expected))
    assert all(name.startswith(('.HFS+ Private Directory Data', '\0\0\0\0HFS+ Private Data', '.journal', '.journal_info_block'))
               or name == '[HFS+ Private Data]' for name in extras), extras
    headers = volume.header_report()
    volume.close()
    return {'mismatches': mismatches, 'formatter_internal_paths': extras,
            'headers': headers, 'paths_checked': len(expected)}


def main():
    assert sha(SOURCE) == SOURCE_SHA
    OUT.mkdir()
    source = Volume(SOURCE)
    selected = {name.removeprefix('private/var').lstrip('/'): item
                for name, item in source.entries.items()
                if name == 'private/var' or name.startswith('private/var/')}
    assert len(selected) == 49
    counts = (sum(stat.S_ISDIR(item['mode']) for item in selected.values()),
              sum(stat.S_ISREG(item['mode']) for item in selected.values()),
              sum(stat.S_ISLNK(item['mode']) for item in selected.values()))
    if counts != (41, 7, 1):
        raise ValueError(f'unexpected stock data seed kinds: {counts}')
    expected = {name: source.public(item) for name, item in selected.items()}
    for name, item in selected.items():
        assert item['admin_flags'] == item['owner_flags'] == item['resource_bytes'] == 0
    save('seed-manifest.json', {'source_sha256': SOURCE_SHA, 'entries': expected,
                               'stock_paths_selected': len(selected)})
    archive_path = OUT / 'stock-var-seed.tar'
    with tarfile.open(archive_path, 'x', format=tarfile.USTAR_FORMAT) as archive:
        for name, item in sorted(selected.items(), key=lambda pair: (pair[0].count('/'), pair[0])):
            if not name:
                continue
            member = tarfile.TarInfo(name)
            member.uid = item['uid']
            member.gid = item['gid']
            member.mode = stat.S_IMODE(item['mode'])
            member.mtime = max(0, item['mtime_hfs'] - 2082844800)
            if stat.S_ISDIR(item['mode']):
                member.type = tarfile.DIRTYPE
                archive.addfile(member)
            elif stat.S_ISLNK(item['mode']):
                member.type = tarfile.SYMTYPE
                member.linkname = source.contents(item).decode()
                archive.addfile(member)
            else:
                assert stat.S_ISREG(item['mode'])
                data = source.contents(item)
                member.size = len(data)
                archive.addfile(member, io.BytesIO(data))
    source.close()
    data_path = OUT / 'data.hfsx'
    with data_path.open('xb') as handle:
        handle.truncate(DATA_BYTES)
    run('format.log', [FORMATTER, '-s', '-v', 'AppleHV 7E18 Data', '-U', '0', '-G', '0', '-M', '0755', data_path])
    run('seed.log', [HFS, data_path, 'untar', archive_path])
    seed_check = verify_seed(data_path, expected)
    save('seed-verification-before-fsck.json', seed_check)
    # The archived hfsplus untar gave the stock timezone symlink mode 0644.
    # The source catalog specifies 0755. Preserve the initial volume and fix
    # only that one catalog field in a new work copy, as in the recorded run.
    mismatch = [{'path': 'db/timezone/localtime', 'key': 'mode',
                 'expected': 0o120755, 'actual': 0o120644}]
    if seed_check['mismatches'] not in ([], mismatch):
        raise ValueError(f'unexpected seed metadata differences: {seed_check["mismatches"]}')
    ready = OUT / 'data-ready.hfsx'
    with data_path.open('rb') as source_data, ready.open('xb') as target:
        shutil.copyfileobj(source_data, target, 1024**2)
    if seed_check['mismatches']:
        original = Volume(data_path)
        item = original.entries['db/timezone/localtime']
        offset = item['_mode_physical_offset']
        assert original.contents(item) == b'/usr/share/zoneinfo/US/Pacific'
        original.close()
        with ready.open('r+b') as target:
            target.seek(offset)
            assert target.read(2) == struct.pack('>H', 0o120644)
            target.seek(offset)
            target.write(struct.pack('>H', 0o120755))
            target.flush()
            os.fsync(target.fileno())
    corrected = verify_seed(ready, expected)
    if corrected['mismatches']:
        raise ValueError(f'corrected seed differs from stock: {corrected["mismatches"]}')
    save('seed-verification-corrected.json', corrected)
    report['symlink_mode_correction'] = bool(seed_check['mismatches'])
    data_path = ready
    before_fsck = sha(data_path)
    fsck_result = run('fsck-seeded-readonly.log', [FSCK, '-dfn', data_path], accepted=(0, 8))
    assert sha(data_path) == before_fsck
    report['seeded_sha256'] = before_fsck
    if fsck_result:
        rollback = OUT / 'data.before-fsck.hfsx'
        with data_path.open('rb') as src, rollback.open('xb') as dst:
            shutil.copyfileobj(src, dst, 1024**2)
        assert sha(rollback) == before_fsck
        run('fsck-seeded-repair.log', [FSCK, '-dfy', data_path], accepted=(0,))
    final_sha = sha(data_path)
    run('fsck-final-readonly.log', [FSCK, '-dfn', data_path])
    assert sha(data_path) == final_sha
    final_check = verify_seed(data_path, expected)
    assert not final_check['mismatches'], final_check['mismatches']
    assert all(header['clean_unmount'] for header in final_check['headers'].values())
    save('seed-verification-final.json', final_check)
    report.update({'passed': True, 'data': str(data_path), 'data_bytes': DATA_BYTES,
                   'data_sha256': final_sha, 'data_headers': final_check['headers'],
                   'stock_seed_directories_including_volume_root': counts[0],
                   'stock_seed_regular_files': counts[1], 'stock_seed_symlinks': counts[2],
                   'seed_ownership_mode_and_content_exact': True,
                   'seed_timestamps_preserved': False,
                   'timestamp_note': 'Existing hfsplus untar assigns new catalog timestamps; UID/GID/mode/content are exact.',
                   'read_only_fsck_exit': 0, 'read_only_fsck_preserved_hash': True,
                   'source_preserved': sha(SOURCE) == SOURCE_SHA})
    assert report['source_preserved']


if __name__ == '__main__':
    try:
        main()
    except Exception as error:
        report['error'] = repr(error)
        raise
    finally:
        if OUT.is_dir():
            save('data-report.json', report)
        print(json.dumps({key: value for key, value in report.items() if key not in ('commands','tools')}, indent=2))
