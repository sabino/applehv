#!/usr/bin/env python3
"""Fetch, verify and build the recorded HFS formatter and checker in work/."""

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tarfile
import urllib.request


ROOT = Path(__file__).resolve().parents[1]
URL = ('https://src.fedoraproject.org/repo/pkgs/hfsplus-tools/'
       'diskdev_cmds-540.1.linux3.tar.gz/0435afc389b919027b69616ad1b05709/'
       'diskdev_cmds-540.1.linux3.tar.gz')
ARCHIVE_SHA256 = 'b01b203a97f9a3bf36a027c13ddfc59292730552e62722d690d33bd5c24f5497'
PATCH = ROOT / 'integrations/hfsprogs/0001-linux-sysctl.patch'
PATCH_SHA256 = '5da6cd3f08c7bca79f24438f2b41a7b94dbb2b81689316c947d4ded7745b92f4'
SOURCE_NAME = 'diskdev_cmds-540.1.linux3'


def sha(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def unpack_source(archive_path, target):
    with tarfile.open(archive_path, 'r:gz') as archive:
        members = archive.getmembers()
        if len(members) > 1000:
            raise ValueError('HFS source archive has too many members')
        for member in members:
            name = PurePosixPath(member.name)
            if name.is_absolute() or '..' in name.parts or \
                    not name.parts or name.parts[0] != SOURCE_NAME or \
                    not (member.isfile() or member.isdir()):
                raise ValueError('unexpected HFS source archive member')
            path = target.joinpath(*name.parts)
            if member.isdir():
                path.mkdir(parents=True, exist_ok=True)
            else:
                if member.size > 16 * 1024 * 1024:
                    raise ValueError('oversized HFS source file')
                path.parent.mkdir(parents=True, exist_ok=True)
                with archive.extractfile(member) as source, path.open('xb') as output:
                    shutil.copyfileobj(source, output)


def prepare(work_dir, supplied_archive=None):
    work_dir = Path(work_dir).resolve()
    if not work_dir.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('output must be beneath ignored work/')
    if work_dir.exists():
        raise FileExistsError(work_dir)
    if sha(PATCH) != PATCH_SHA256:
        raise ValueError('tracked HFS source patch changed')
    work_dir.mkdir(parents=True)
    archive_path = work_dir / 'source.tar.gz'
    if supplied_archive:
        supplied_archive = Path(supplied_archive).resolve()
        if not supplied_archive.is_file() or sha(supplied_archive) != ARCHIVE_SHA256:
            raise ValueError('supplied HFS archive differs from recorded source')
        shutil.copyfile(supplied_archive, archive_path)
    else:
        with urllib.request.urlopen(URL, timeout=60) as response, archive_path.open('xb') as output:
            shutil.copyfileobj(response, output)
    if sha(archive_path) != ARCHIVE_SHA256:
        raise ValueError('downloaded HFS archive differs from recorded source')
    unpack_source(archive_path, work_dir)
    source = work_dir / SOURCE_NAME
    subprocess.run(['patch', '--batch', '--forward', '-p1', '-d', str(source),
                    '-i', str(PATCH)], check=True)
    subprocess.run(['make', f'PWD={source}'], cwd=source, check=True)
    formatter = source / 'newfs_hfs.tproj/newfs_hfs'
    checker = source / 'fsck_hfs.tproj/fsck_hfs'
    if not formatter.is_file() or not checker.is_file():
        raise RuntimeError('HFS build did not produce formatter and checker')
    return {'archive_sha256': sha(archive_path), 'patch_sha256': sha(PATCH),
            'formatter': str(formatter), 'formatter_sha256': sha(formatter),
            'fsck': str(checker), 'fsck_sha256': sha(checker),
            'device_accessed': False}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work-dir', type=Path,
                        default=ROOT / 'work/public-setup/tools/hfsprogs')
    parser.add_argument('--archive', type=Path,
                        help='use an existing copy of the pinned source archive')
    args = parser.parse_args()
    print(json.dumps(prepare(args.work_dir, args.archive), indent=2))
