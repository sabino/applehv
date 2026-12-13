#!/usr/bin/env python3
"""Add an original offline zoom fixture to a private 4A102 data work copy.

Only regular-file images are accepted. This tool never stages a block device.
The original DCF reader recognizes JPG, THM and LRZ in DCIM/100APPLE.
"""
import argparse
import io
import json
from pathlib import Path
import tarfile

from scripts.seed_pinephone_local_setup import (HFSPLUS, VOLUME_BYTES,
                                               check_fsck, run, sha256)

DCF = 'mobile/Media/DCIM'
DIRECTORY = DCF + '/100APPLE'
SIZES = {'JPG': (1200, 1600), 'THM': (120, 160), 'LRZ': (240, 320)}


def fixture_images():
    from PIL import Image, ImageDraw
    image = Image.new('RGB', SIZES['JPG'], '#f4f0de')
    draw = ImageDraw.Draw(image)
    colors = ('#d44638', '#2282ac', '#d8a927', '#429655')
    for row in range(8):
        for col in range(6):
            x, y = col * 200, row * 200
            draw.rectangle((x + 8, y + 8, x + 192, y + 192),
                           fill=colors[(row + col) % 4])
            draw.text((x + 24, y + 24), f'{col + 1}:{row + 1}',
                      fill='white', font_size=48)
            for delta in (40, 60, 80, 100, 120, 140, 160):
                draw.line((x + delta, y + 70, x + delta, y + 170),
                          fill='white', width=2)
    draw.rectangle((150, 700, 1050, 900), fill='white', outline='black', width=8)
    draw.text((210, 750), 'OFFLINE PINCH TEST', fill='black', font_size=62)
    images = {}
    for extension, size in SIZES.items():
        buffer = io.BytesIO()
        resized = image.resize(size, Image.Resampling.LANCZOS)
        exif = Image.Exif()
        exif[274] = 1
        resized.save(buffer, 'JPEG', quality=85, optimize=False,
                     progressive=False, exif=exif)
        images[f'IMG_0001.{extension}'] = buffer.getvalue()
    return images


def write_fixture_tar(target, images):
    with tarfile.open(target, 'x', format=tarfile.USTAR_FORMAT) as archive:
        for directory in (DCF, DIRECTORY):
            item = tarfile.TarInfo(directory)
            item.type = tarfile.DIRTYPE
            item.uid = item.gid = 501
            item.mode = 0o755
            archive.addfile(item)
        for name, data in images.items():
            item = tarfile.TarInfo(DIRECTORY + '/' + name)
            item.uid = item.gid = 501
            item.mode = 0o644
            item.size = len(data)
            item.mtime = 1709208000
            archive.addfile(item, io.BytesIO(data))


def seed(source, out):
    source, out = Path(source).resolve(), Path(out).resolve()
    if not source.is_file() or source.stat().st_size != VOLUME_BYTES:
        raise ValueError('input must be a 512 MiB regular-file data copy')
    if out.exists():
        raise FileExistsError(out)
    # Refuse an existing DCIM tree: this initial fixture is for the empty install.
    listing = run(HFSPLUS, source, 'ls', 'mobile/Media').stdout
    if b' DCIM\n' in listing:
        raise ValueError('DCIM already exists; preserve the existing photo library')
    out.mkdir(parents=True)
    before, after = out / 'data-before.hfs', out / 'data-photos.hfs'
    run('cp', '--reflink=auto', '--sparse=always', source, before)
    run('cp', '--reflink=auto', '--sparse=always', before, after)
    check_fsck(before, out / 'fsck-before.txt')
    images = fixture_images()
    fixture = out / 'fixture.tar'
    write_fixture_tar(fixture, images)
    run(HFSPLUS, after, 'untar', fixture)
    for name, data in images.items():
        if run(HFSPLUS, after, 'cat', DIRECTORY + '/' + name).stdout != data:
            raise RuntimeError('fixture HFS readback differs')
        (out / name).write_bytes(data)
    check_fsck(after, out / 'fsck-after.txt')
    report = {'source_sha256': sha256(source), 'rollback_sha256': sha256(before),
              'candidate_sha256': sha256(after), 'paths': [DIRECTORY + '/' + n for n in images],
              'owner_uid': 501, 'owner_gid': 501, 'fsck_before_exit': 0,
              'fsck_after_exit': 0, 'device_written': False}
    if report['source_sha256'] != report['rollback_sha256']:
        raise RuntimeError('rollback copy differs from input')
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data-copy', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    print(json.dumps(seed(args.data_copy, args.out), indent=2))
