#!/usr/bin/env python3
"""Pack a private boot-file tree into a new offline FAT32 regular file."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
FAT_BYTES = 1024 ** 3


def sha(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def run(*argv):
    subprocess.run([str(item) for item in argv], check=True,
                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def pack(tree, out):
    tree, out = Path(tree).resolve(), Path(out).resolve()
    work_root = (ROOT / 'work').resolve()
    if not tree.is_relative_to(work_root) or not out.is_relative_to(work_root):
        raise ValueError('boot tree and output must be beneath ignored work/')
    if not tree.is_dir() or out.exists() or out.is_relative_to(tree):
        raise ValueError('expected an existing boot tree and a new separate output')
    paths = sorted(tree.rglob('*'))
    if not paths or any(path.is_symlink() or not (path.is_dir() or path.is_file())
                        for path in paths):
        raise ValueError('empty boot tree, link or unsupported file')
    files = [path for path in paths if path.is_file()]
    if any(path.stat().st_size > FAT_BYTES // 2 for path in files):
        raise ValueError('boot file exceeds offline FAT limit')
    out.mkdir(parents=True)
    image = out / 'boot.fat'
    with image.open('xb') as target:
        target.truncate(FAT_BYTES)
    run('mkfs.fat', '-F', '32', '-I', '-n', 'AHVBOOT', image)
    for directory in (path for path in paths if path.is_dir()):
        name = directory.relative_to(tree).as_posix()
        run('mmd', '-i', image, '::/' + name)
    manifest = []
    for source in files:
        name = source.relative_to(tree).as_posix()
        run('mcopy', '-i', image, source, '::/' + name)
        entry = {'path': name, 'bytes': source.stat().st_size,
                 'sha256': sha(source)}
        manifest.append(entry)
    result = subprocess.run(['fsck.fat', '-n', str(image)],
                            capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError('offline FAT check failed')
    readback = out / 'readback'
    readback.mkdir()
    for entry in manifest:
        target = readback / entry['path']
        target.parent.mkdir(parents=True, exist_ok=True)
        run('mcopy', '-i', image, '::/' + entry['path'], target)
        if target.stat().st_size != entry['bytes'] or sha(target) != entry['sha256']:
            raise RuntimeError(f'FAT readback differs: {entry["path"]}')
    report = {'boot_fat': str(image), 'boot_fat_sha256': sha(image),
              'files': manifest, 'fat_check_exit': result.returncode,
              'readback_verified': True, 'device_accessed': False}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(pack(args.tree, args.out), indent=2))
