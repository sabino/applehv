#!/usr/bin/env python3
"""Make a rollback-safe local iPod 4A102 setup-state HFS work copy.

The input must be a regular-file copy of the private data volume. This tool
never opens a block device or stages its output on hardware.
"""

import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
HFSPLUS = ROOT / 'vendor/xpwn-tools/hfsplus'
FSCK = (ROOT / 'work/emmc-hfs-fsck-001/diskdev_cmds-540.1.linux3/'
        'fsck_hfs.tproj/fsck_hfs')
ARK = '/root/Library/Lockdown/data_ark.plist'
VOLUME_BYTES = 1048576 * 512


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(4 * 1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def run(*arguments):
    return subprocess.run([str(item) for item in arguments], check=True,
                          capture_output=True)


def check_fsck(image, output):
    result = run(FSCK, '-fn', image)
    output.write_bytes(result.stdout + result.stderr)
    if b'appears to be OK' not in result.stdout + result.stderr:
        raise RuntimeError('fsck reported no clean-volume result')


def transform_ark(original):
    plist = plistlib.loads(original)
    if not isinstance(plist, dict):
        raise ValueError('unexpected local 4A102 setup state')
    connected = plist.get('-iTunesHasConnected')
    if plist.get('-BrickState') is not True or \
            (connected is not None and connected is not False) or \
            plist.get('-DeviceName') != 'iPod':
        raise ValueError('unexpected local 4A102 setup state')
    changed = dict(plist)
    changed['-BrickState'] = False
    changed['-iTunesHasConnected'] = True
    encoded = plistlib.dumps(changed, fmt=plistlib.FMT_XML,
                             sort_keys=False)
    if any(changed.get(k) != v for k, v in plist.items()
           if k not in ('-BrickState', '-iTunesHasConnected')):
        raise RuntimeError('unrelated setup key changed')
    return encoded


def seed(source, out):
    source = Path(source).resolve()
    out = Path(out).resolve()
    if not source.is_file() or source.stat().st_size != VOLUME_BYTES:
        raise ValueError('input must be a 512 MiB regular-file data copy')
    if out.exists():
        raise FileExistsError(out)
    if not HFSPLUS.is_file() or not FSCK.is_file():
        raise FileNotFoundError('pinned HFS tools unavailable')
    out.mkdir(parents=True)
    before = out / 'data-before.hfs'
    after = out / 'data-setup.hfs'
    run('cp', '--reflink=auto', '--sparse=always', source, before)
    run('cp', '--reflink=auto', '--sparse=always', before, after)
    source_hash = sha256(source)
    if sha256(before) != source_hash or sha256(after) != source_hash:
        raise RuntimeError('data work copies differ from input')
    check_fsck(before, out / 'fsck-before.txt')

    original = run(HFSPLUS, before, 'cat', ARK).stdout
    (out / 'data_ark.before.plist').write_bytes(original)
    encoded = transform_ark(original)
    ark_after = out / 'data_ark.setup.plist'
    ark_after.write_bytes(encoded)
    run(HFSPLUS, after, 'rm', ARK)
    run(HFSPLUS, after, 'add', ark_after, ARK)
    actual = run(HFSPLUS, after, 'cat', ARK).stdout
    if actual != encoded:
        raise RuntimeError('HFS ark readback differs from requested state')
    listing = run(HFSPLUS, after, 'ls', '/root/Library/Lockdown').stdout
    if not re.search(rb'^100644\s+0\s+0\s+\d+\s+.*data_ark\.plist$',
                     listing, re.MULTILINE):
        raise RuntimeError('HFS ark owner or mode changed')
    check_fsck(after, out / 'fsck-after.txt')
    result = {
        'source': str(source), 'source_sha256': source_hash,
        'rollback_data': str(before), 'rollback_data_sha256': sha256(before),
        'candidate_data': str(after), 'candidate_data_sha256': sha256(after),
        'rollback_ark_sha256': hashlib.sha256(original).hexdigest(),
        'candidate_ark_sha256': hashlib.sha256(encoded).hexdigest(),
        'changed_keys': {'-BrickState': False, '-iTunesHasConnected': True},
        'other_keys_preserved': all(
            plistlib.loads(encoded).get(k) == v
            for k, v in plistlib.loads(original).items()
            if k not in ('-BrickState', '-iTunesHasConnected')),
        'owner_uid': 0, 'owner_gid': 0, 'mode': '0644',
        'fsck_before_exit': 0, 'fsck_after_exit': 0,
        'device_written': False,
    }
    (out / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data-copy', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(seed(args.data_copy, args.out), indent=2))
