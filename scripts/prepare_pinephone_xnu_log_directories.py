#!/usr/bin/env python3
"""Add missing /private/var/logs directories to a backed-up HFS data image.

This works on a regular-file clone only. It never opens a block device or
stages the phone, and refuses an unexpected source hash or dirty HFS image.
"""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tarfile


ROOT = Path(__file__).resolve().parents[1]
HFSPLUS = ROOT / 'vendor/xpwn-tools/hfsplus'
FSCK = ROOT / 'work/emmc-hfs-fsck-001/diskdev_cmds-540.1.linux3/fsck_hfs.tproj/fsck_hfs'
DATA_BYTES = 536870912
DIRECTORIES = (
    ('logs/', 0, 0, 0o755),
    ('logs/CrashReporter/', 0, 0, 0o755),
    ('logs/BTServer/', 501, 501, 0o755),
)


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--source-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True,
                        help='new output directory below work/')
    args = parser.parse_args()
    source = args.source.resolve(strict=True)
    out = args.out.resolve(strict=False)
    if not source.is_file() or source.stat().st_size != DATA_BYTES:
        parser.error('source must be a 512 MiB regular-file data image')
    if not out.is_relative_to((ROOT / 'work').resolve()) or out.exists():
        parser.error('--out must be a new directory under work/')
    if len(args.source_sha256) != 64 or sha256(source) != args.source_sha256:
        parser.error('source hash mismatch')
    if not HFSPLUS.is_file() or not FSCK.is_file():
        parser.error('required local HFS tools are unavailable')
    with source.open('rb') as stream:
        stream.seek(1024)
        header = stream.read(12)
    if header[:2] not in (b'H+', b'HX'):
        parser.error('source is not HFS+')
    if not struct.unpack_from('>I', header, 4)[0] & 0x100:
        parser.error('source was not cleanly unmounted')

    out.mkdir(parents=True)
    archive = out / 'log-directories.tar'
    with tarfile.open(archive, 'x', format=tarfile.USTAR_FORMAT) as tar:
        for name, uid, gid, mode in DIRECTORIES:
            member = tarfile.TarInfo(name)
            member.type = tarfile.DIRTYPE
            member.uid, member.gid, member.mode = uid, gid, mode
            member.mtime = 0
            tar.addfile(member)
    image = out / 'data-with-logs.hfs'
    subprocess.run(['cp', '--reflink=auto', str(source), str(image)], check=True)
    with (out / 'hfs-import.log').open('x') as log:
        subprocess.run([str(HFSPLUS), str(image), 'untar', str(archive)],
                       check=True, stdout=log, stderr=subprocess.STDOUT)
    with (out / 'hfs-list.log').open('x') as log:
        subprocess.run([str(HFSPLUS), str(image), 'ls', 'logs'],
                       check=True, stdout=log, stderr=subprocess.STDOUT)
    listing = (out / 'hfs-list.log').read_text()
    if not ('040755   0   0' in listing and 'CrashReporter' in listing
            and '040755 501 501' in listing and 'BTServer' in listing):
        raise RuntimeError('new directory ownership or mode failed verification')
    with (out / 'fsck.txt').open('x') as log:
        fsck = subprocess.run([str(FSCK), '-dfn', str(image)],
                              stdout=log, stderr=subprocess.STDOUT)
    if fsck.returncode:
        raise RuntimeError(f'fsck_hfs exited {fsck.returncode}')
    with image.open('rb') as stream:
        stream.seek(1024)
        attributes = struct.unpack_from('>I', stream.read(12), 4)[0]
    if not attributes & 0x100:
        raise RuntimeError('output lost the clean-unmount bit')
    report = {
        'time_utc': datetime.now(timezone.utc).isoformat(),
        'source_sha256': args.source_sha256,
        'output_sha256': sha256(image),
        'directories': [{'path': path, 'uid': uid, 'gid': gid, 'mode': oct(mode)}
                        for path, uid, gid, mode in DIRECTORIES],
        'fsck_exit': fsck.returncode,
        'volume_attributes': f'0x{attributes:08x}',
        'phone_media_written': False,
    }
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
