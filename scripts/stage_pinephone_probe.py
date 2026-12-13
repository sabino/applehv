#!/usr/bin/env python3
"""Stage an original ARM64 diagnostic on an existing PinePhone JumpDrive FAT volume.

No partition table or raw block device is changed. The existing boot script,
DTB and initramfs are left intact. The original kernel is retained on-card and
copied to an output directory with its hash. A serial cable is needed to see
the diagnostic result; a blank screen is not a pass.
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import sys


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def valid_image(data):
    if len(data) < 64:
        return False
    offset, size, flags = struct.unpack_from('<QQQ', data, 8)
    return (data[56:60] == b'ARM\x64' and offset == 0x80000 and
            size == len(data) and flags == 8)


def validate_card(mount, *, allow_staged=False):
    required = ('boot.scr', 'Image.gz', 'initramfs.gz',
                'sun50i-a64-pinephone-1.2.dtb')
    if not mount.is_dir() or not all((mount / name).is_file() for name in required):
        raise ValueError('Expected JumpDrive boot files are missing')
    script = (mount / 'boot.scr').read_bytes()
    if b'/Image.gz' not in script or b'booti ' not in script:
        raise ValueError('Boot script does not load Image.gz with booti')
    dtb = (mount / 'sun50i-a64-pinephone-1.2.dtb').read_bytes()
    if len(dtb) < 40 or dtb[:4] != bytes.fromhex('d00dfeed') or \
            b'pine64,pinephone-1.2\0' not in dtb:
        raise ValueError('PinePhone 1.2 device tree was not identified')
    if (mount / 'Image.applehv.tmp').exists():
        raise ValueError('Card has a temporary Image')
    staged = (mount / 'Image.jumpdrive.gz').exists()
    if staged != allow_staged:
        raise ValueError('Card staging state does not match requested operation')
    return required


def stage(mount, image, backup):
    required = validate_card(mount)
    data = image.read_bytes()
    if not valid_image(data):
        raise ValueError('Input is not the checked ARM64 probe Image')
    if backup.exists():
        raise ValueError('Backup directory already exists')
    backup.mkdir(parents=True)
    before = {name: digest(mount / name) for name in required}
    for name in required:
        shutil.copy2(mount / name, backup / name)
        if digest(backup / name) != before[name]:
            raise IOError(f'Backup verification failed: {name}')
    compressed = gzip.compress(data, compresslevel=9, mtime=0)
    if shutil.disk_usage(mount).free < len(compressed) + 4096:
        raise ValueError('Insufficient free space on the FAT partition')
    temp = mount / 'Image.applehv.tmp'
    with temp.open('xb') as output:
        output.write(compressed)
        output.flush()
        os.fsync(output.fileno())
    if gzip.decompress(temp.read_bytes()) != data:
        raise IOError('Probe did not read back correctly from the card')
    (mount / 'Image.gz').rename(mount / 'Image.jumpdrive.gz')
    temp.rename(mount / 'Image.gz')
    os.sync()
    if digest(mount / 'Image.jumpdrive.gz') != before['Image.gz'] or \
            gzip.decompress((mount / 'Image.gz').read_bytes()) != data or \
            any(digest(mount / name) != before[name] for name in required if name != 'Image.gz'):
        raise IOError('Post-stage readback or original-file verification failed')
    report = {'schema_version': 1, 'staged': True, 'mount': str(mount),
              'probe_image_sha256': hashlib.sha256(data).hexdigest(),
              'staged_gzip_sha256': digest(mount / 'Image.gz'),
              'original_sha256': before,
              'original_on_card': 'Image.jumpdrive.gz',
              'apple_executed': False, 'pinephone_executed': False,
              'physical_boot_pending': True}
    (backup / 'stage-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def update(mount, image, backup, expected_current):
    required = validate_card(mount, allow_staged=True)
    data = image.read_bytes()
    if not valid_image(data):
        raise ValueError('Input is not the checked ARM64 probe Image')
    if digest(mount / 'Image.gz') != expected_current:
        raise ValueError('Card Image.gz differs from the expected staged version')
    if backup.exists():
        raise ValueError('Backup directory already exists')
    backup.mkdir(parents=True)
    before = {name: digest(mount / name) for name in
              (*required, 'Image.jumpdrive.gz')}
    for name in before:
        shutil.copy2(mount / name, backup / name)
        if digest(backup / name) != before[name]:
            raise IOError(f'Backup verification failed: {name}')
    compressed = gzip.compress(data, compresslevel=9, mtime=0)
    if shutil.disk_usage(mount).free < len(compressed) + 4096:
        raise ValueError('Insufficient free space on the FAT partition')
    temp = mount / 'Image.applehv.tmp'
    with temp.open('xb') as output:
        output.write(compressed)
        output.flush()
        os.fsync(output.fileno())
    if gzip.decompress(temp.read_bytes()) != data:
        raise IOError('Probe did not read back correctly from the card')
    temp.replace(mount / 'Image.gz')
    os.sync()
    if gzip.decompress((mount / 'Image.gz').read_bytes()) != data or \
            any(digest(mount / name) != before[name] for name in before if name != 'Image.gz'):
        raise IOError('Post-update readback or original-file verification failed')
    report = {'schema_version': 1, 'updated': True, 'mount': str(mount),
              'probe_image_sha256': hashlib.sha256(data).hexdigest(),
              'staged_gzip_sha256': digest(mount / 'Image.gz'),
              'previous_sha256': before, 'original_on_card': 'Image.jumpdrive.gz',
              'apple_executed': False, 'pinephone_executed': False,
              'physical_boot_pending': True}
    (backup / 'stage-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def restore(mount, backup, expected_current, expected_jumpdrive):
    """Restore exact saved bytes on a reviewed mounted FAT volume, never raw media."""
    required = validate_card(mount, allow_staged=True)
    names = (*required, 'Image.jumpdrive.gz')
    if any((mount / name).is_symlink() for name in names):
        raise ValueError('Restore refuses symlinked boot files')
    if backup.resolve().is_relative_to(mount.resolve()):
        raise ValueError('Backup must be outside the card directory')
    before = {name: digest(mount / name) for name in names}
    if before['Image.gz'] != expected_current:
        raise ValueError('Card Image.gz differs from the expected current version')
    if before['Image.jumpdrive.gz'] != expected_jumpdrive:
        raise ValueError('Saved JumpDrive differs from the original backup hash')
    data = (mount / 'Image.jumpdrive.gz').read_bytes()
    try:
        original = gzip.decompress(data)
    except (OSError, EOFError) as error:
        raise ValueError('Saved JumpDrive kernel is not valid gzip') from error
    if len(original) < 64 or original[56:60] != b'ARM\x64':
        raise ValueError('Saved JumpDrive kernel lacks an ARM64 Image header')
    if shutil.disk_usage(mount).free < len(data) + 4096:
        raise ValueError('Insufficient free space on the FAT partition')
    backup.mkdir(parents=True, exist_ok=False)
    for name in names:
        shutil.copy2(mount / name, backup / name)
        if digest(backup / name) != before[name]:
            raise IOError(f'Backup verification failed: {name}')
    temp = mount / 'Image.applehv.tmp'
    with temp.open('xb') as output:
        output.write(data)
        output.flush()
        os.fsync(output.fileno())
    if digest(temp) != expected_jumpdrive:
        raise IOError('Restored kernel temporary file failed readback')
    if any(digest(mount / name) != before[name] for name in names):
        raise IOError('Card files changed during restoration; original not replaced')
    temp.replace(mount / 'Image.gz')
    os.sync()
    if digest(mount / 'Image.gz') != expected_jumpdrive or any(
            digest(mount / name) != before[name] for name in names if name != 'Image.gz'):
        raise IOError('Restoration readback or preserved-file verification failed')
    report = {'schema_version': 1, 'restored': True, 'mount': str(mount),
              'previous_sha256': before, 'restored_sha256': expected_jumpdrive,
              'original_on_card': 'Image.jumpdrive.gz',
              'physical_boot_pending': True}
    (backup / 'restore-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mount', required=True, type=Path)
    parser.add_argument('--image', type=Path)
    parser.add_argument('--backup', required=True, type=Path,
                        help='new output directory on a different storage device')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--update', action='store_true',
                        help='replace a previously staged probe; preserve JumpDrive backup')
    mode.add_argument('--restore', action='store_true',
                      help='restore the preserved JumpDrive kernel, keeping its backup')
    parser.add_argument('--expected-jumpdrive-sha256',
                        help='required for restore; hash from the original backup record')
    parser.add_argument('--expected-current-sha256',
                        help='required with --update; hash of current card Image.gz')
    args = parser.parse_args()
    if (args.update or args.restore) != bool(args.expected_current_sha256):
        parser.error('--update/--restore requires --expected-current-sha256, and vice versa')
    if args.restore != bool(args.expected_jumpdrive_sha256):
        parser.error('--restore requires --expected-jumpdrive-sha256, and vice versa')
    if args.restore == bool(args.image):
        parser.error('provide --image for stage/update, but not for --restore')
    try:
        mount = args.mount.resolve(strict=True)
        image = args.image.resolve(strict=True) if args.image else None
        backup = args.backup.resolve()
        result = (restore(mount, backup, args.expected_current_sha256,
                          args.expected_jumpdrive_sha256) if args.restore else
                  update(mount, image, backup, args.expected_current_sha256)
                  if args.update else stage(mount, image, backup))
    except (OSError, ValueError) as error:
        print(f'stage failed: {error}', file=sys.stderr)
        return 1
    print(json.dumps(result, indent=2))
    return 0


if __name__ == '__main__':
    sys.exit(main())
