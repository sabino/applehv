#!/usr/bin/env python3
"""Enable stock SpringBoard screenshots on an isolated private data work copy."""
import argparse
import io
import json
from pathlib import Path
import plistlib
import re
import stat
import tarfile

from scripts.seed_pinephone_local_setup import HFSPLUS, VOLUME_BYTES, check_fsck, run, sha256

PREFERENCE = 'mobile/Library/Preferences/com.apple.springboard.plist'
DOMAIN = 'com.apple.springboard'
CAMERA_ROLL_DIRECTORIES = (
    ('root/Media', 0o755),
    ('root/Media/DCIM', 0o755),
    ('root/Media/DCIM/.MISC', 0o700),
    ('root/Media/DCIM/999APPLE', 0o755),
    ('mobile/Media', 0o755),
    ('mobile/Media/DCIM', 0o755),
    ('mobile/Media/DCIM/999APPLE', 0o755),
)


def enable_preference(original):
    plist = plistlib.loads(original)
    if not isinstance(plist, dict):
        raise ValueError('SpringBoard preferences must be a dictionary')
    changed = dict(plist)
    changed['SBMobileScreenshotr'] = True
    fmt = plistlib.FMT_BINARY if original.startswith(b'bplist00') else plistlib.FMT_XML
    return plistlib.dumps(changed, fmt=fmt, sort_keys=False)


def directory_attributes(listing, name):
    matches = re.findall(rb'^([0-7]{6})\s+(\d+)\s+(\d+)\s+\d+[^\n]* '
                         + re.escape(name.encode('ascii')) + rb'$', listing,
                         re.MULTILINE)
    if not matches:
        return None
    if len(matches) != 1 or not stat.S_ISDIR(int(matches[0][0], 8)):
        raise ValueError('Camera Roll path must be a stock directory')
    return int(matches[0][0], 8), int(matches[0][1]), int(matches[0][2])


def camera_roll_plan(image):
    created, existing = [], []
    for path, mode in CAMERA_ROLL_DIRECTORIES:
        parent, name = path.rsplit('/', 1)
        attributes = directory_attributes(run(HFSPLUS, image, 'ls', parent).stdout, name)
        if attributes is None:
            created.append((path, mode))
        elif attributes[1:] != (501, 501) or attributes[0] & 0o700 != 0o700:
            raise ValueError('Existing Camera Roll directory is not writable by mobile')
        else:
            existing.append((path, stat.S_IMODE(attributes[0])))
    return created, existing


def preference_archive(path, changed, directories):
    with tarfile.open(path, 'x', format=tarfile.USTAR_FORMAT) as tar:
        for name, mode in directories:
            item = tarfile.TarInfo(name)
            item.type = tarfile.DIRTYPE
            item.uid = item.gid = 501
            item.mode = mode
            tar.addfile(item)
        item = tarfile.TarInfo(PREFERENCE)
        item.uid = item.gid = 501
        item.mode = 0o600
        item.size = len(changed)
        tar.addfile(item, io.BytesIO(changed))


def seed(source, out, prepare_camera_roll=False):
    source, out = Path(source).resolve(), Path(out).resolve()
    if not source.is_file() or source.stat().st_size != VOLUME_BYTES:
        raise ValueError('input must be a 512 MiB regular-file data copy')
    if out.exists():
        raise FileExistsError(out)
    source_hash = sha256(source)
    original = run(HFSPLUS, source, 'cat', PREFERENCE).stdout
    changed = enable_preference(original)
    created, existing = camera_roll_plan(source) if prepare_camera_roll else ([], [])
    out.mkdir(parents=True)
    before, after = out / 'data-before.hfs', out / 'data-screenshot.hfs'
    run('cp', '--reflink=auto', '--sparse=always', source, before)
    run('cp', '--reflink=auto', '--sparse=always', before, after)
    check_fsck(before, out / 'fsck-before.txt')
    (out / 'springboard-before.plist').write_bytes(original)
    (out / 'springboard-after.plist').write_bytes(changed)
    archive = out / 'preference.tar'
    preference_archive(archive, changed, created)
    run(HFSPLUS, after, 'untar', archive)
    if run(HFSPLUS, after, 'cat', PREFERENCE).stdout != changed:
        raise RuntimeError('preference readback differs')
    listing = run(HFSPLUS, after, 'ls', PREFERENCE.rsplit('/', 1)[0]).stdout
    if not re.search(rb'^100600\s+501\s+501\s+' + str(len(changed)).encode()
                     + rb'[^\n]* com\.apple\.springboard\.plist$', listing, re.MULTILINE):
        raise RuntimeError('preference owner, mode or size differs')
    for path, mode in created + existing:
        parent, name = path.rsplit('/', 1)
        attributes = directory_attributes(run(HFSPLUS, after, 'ls', parent).stdout, name)
        if attributes != (stat.S_IFDIR | mode, 501, 501):
            raise RuntimeError('Camera Roll directory readback differs')
    check_fsck(after, out / 'fsck-after.txt')
    report = {'source_sha256': source_hash, 'rollback_sha256': sha256(before),
              'candidate_sha256': sha256(after),
              'paths': [PREFERENCE] + [path for path, _ in created],
              'preference': 'SBMobileScreenshotr', 'value': True,
              'domain': DOMAIN,
              'preference_format': 'binary' if changed.startswith(b'bplist00') else 'XML',
              'directories_created': [{'path': path, 'mode': oct(mode)} for path, mode in created],
              'existing_directories_preserved': [{'path': path, 'mode': oct(mode)} for path, mode in existing],
              'camera_roll_directories_verified': prepare_camera_roll,
              'fsck_before_exit': 0, 'fsck_after_exit': 0,
              'owner_uid': 501, 'owner_gid': 501, 'device_written': False}
    if sha256(source) != source_hash or source_hash != report['rollback_sha256']:
        raise RuntimeError('rollback copy differs from input')
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data-copy', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--prepare-camera-roll', action='store_true',
                        help='prepare missing root/mobile DCIM directories with ownership 501:501')
    args = parser.parse_args()
    print(json.dumps(seed(args.data_copy, args.out, args.prepare_camera_roll), indent=2))
