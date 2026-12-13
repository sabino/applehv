#!/usr/bin/env python3
"""Create a blank 4A102 data HFS work volume with the recorded directory seed."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tarfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.hfs_volume import Volume
from scripts.prepare_public import PROFILES

SEED = ROOT / 'specs/guest/legacy-data-seed.json'
DATA_BYTES = 512 * 1024 ** 2


def sha(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def run(*argv):
    return subprocess.run([str(item) for item in argv], check=True,
                          capture_output=True)


def prepare(profile, root, formatter, fsck, hfsplus, out):
    if profile not in ('iphone-1.1.4', 'ipod-1.1.4'):
        raise ValueError('select an exact 4A102 profile')
    root, formatter, fsck, hfsplus, out = (Path(p).resolve() for p in
                                          (root, formatter, fsck, hfsplus, out))
    work_root = (ROOT / 'work').resolve()
    if not all(p.is_relative_to(work_root) for p in
               (root, formatter, fsck, hfsplus, out)):
        raise ValueError('all inputs and output must be beneath ignored work/')
    if out.exists():
        raise FileExistsError(out)
    if sha(root) != PROFILES[profile]['root_hfs_sha256']:
        raise ValueError('root HFS differs from the recorded profile')
    if not all(p.is_file() for p in (formatter, fsck, hfsplus)):
        raise FileNotFoundError('HFS formatter, checker or xpwn tool unavailable')
    seed = json.loads(SEED.read_text())
    if seed.get('schema_version') != 1 or seed.get('build') != '4A102' or \
            seed.get('files') != [] or seed.get('activation_records') is not False:
        raise ValueError('unexpected 4A102 data seed specification')
    out.mkdir(parents=True)
    volume = out / 'data.hfs'
    with volume.open('xb') as image:
        image.truncate(DATA_BYTES)
    run(formatter, '-s', '-v', 'AppleHV 4A102 Data', '-U', '0', '-G', '0',
        '-M', '0755', volume)
    archive = out / 'seed.tar'
    with tarfile.open(archive, 'x', format=tarfile.USTAR_FORMAT) as bundle:
        for item in seed['directories']:
            path = item['path']
            if not path or path.startswith('/') or '..' in Path(path).parts:
                raise ValueError('unsafe data seed path')
            entry = tarfile.TarInfo(path)
            entry.type = tarfile.DIRTYPE
            entry.uid, entry.gid = item['uid'], item['gid']
            entry.mode = int(item['mode'], 8)
            entry.mtime = 0
            bundle.addfile(entry)
    run(hfsplus, volume, 'untar', archive)
    inspected = Volume(volume)
    for item in seed['directories']:
        actual = inspected.entries[item['path']]
        if (actual['uid'], actual['gid'], actual['mode'] & 0o7777) != (
                item['uid'], item['gid'], int(item['mode'], 8)):
            raise ValueError(f'data seed metadata differs: {item["path"]}')
    inspected.close()
    before_fsck = sha(volume)
    checked = run(fsck, '-fn', volume)
    (out / 'fsck-readonly.log').write_bytes(checked.stdout + checked.stderr)
    if sha(volume) != before_fsck:
        raise RuntimeError('read-only HFS check changed the volume')
    report = {'profile': profile, 'root_hfs_sha256': sha(root),
              'seed_spec_sha256': sha(SEED), 'data_hfs': str(volume),
              'data_hfs_sha256': before_fsck, 'data_bytes': DATA_BYTES,
              'directories': len(seed['directories']), 'files': 0,
              'activation_records': False, 'fsck_exit': checked.returncode,
              'physical_device_accessed': False, 'physical_validated': False}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', choices=('iphone-1.1.4', 'ipod-1.1.4'),
                        required=True)
    for option in ('root', 'formatter', 'fsck', 'hfsplus', 'out'):
        parser.add_argument('--' + option, type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(prepare(args.profile, args.root, args.formatter,
                             args.fsck, args.hfsplus, args.out), indent=2))
