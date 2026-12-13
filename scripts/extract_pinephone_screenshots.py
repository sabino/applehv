#!/usr/bin/env python3
"""Extract stock SpringBoard screenshots from an immutable post-run data copy."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re

from scripts.seed_pinephone_local_setup import HFSPLUS, VOLUME_BYTES, run, sha256

DIRECTORIES = ('mobile/Media/DCIM/999APPLE', 'root/Media/DCIM/999APPLE')


def screenshot_names(listing):
    # Accept only the original handler's regular-file names, never arbitrary paths.
    return sorted(set(m.group(1).decode('ascii') for m in re.finditer(
        rb'^100[0-7]{3}[^\n]* (IMG_[0-9]{4}\.TIF)$', listing, re.MULTILINE)))


def png_image(data):
    from PIL import Image
    with Image.open(io.BytesIO(data)) as image:
        if image.format != 'TIFF' or not all(0 < n <= 4096 for n in image.size):
            raise ValueError('expected a bounded stock TIFF screenshot')
        image.load()
        out = io.BytesIO()
        image.convert('RGB').save(out, format='PNG')
        return out.getvalue(), image.size


def extract(source, out):
    source, out = Path(source).resolve(), Path(out).resolve()
    if not source.is_file() or source.stat().st_size != VOLUME_BYTES:
        raise ValueError('input must be a 512 MiB regular-file data copy')
    if out.exists():
        raise FileExistsError(out)
    before = sha256(source)
    out.mkdir(parents=True)
    shots = []
    for directory in DIRECTORIES:
        listing = run(HFSPLUS, source, 'ls', directory).stdout
        for name in screenshot_names(listing):
            data = run(HFSPLUS, source, 'cat', directory + '/' + name).stdout
            png, size = png_image(data)
            stem = directory.split('/')[0] + '-' + name[:-4]
            (out / (stem + '.tif')).write_bytes(data)
            (out / (stem + '.png')).write_bytes(png)
            shots.append({'guest_path': directory + '/' + name,
                          'tiff': stem + '.tif', 'png': stem + '.png',
                          'width': size[0], 'height': size[1],
                          'tiff_sha256': hashlib.sha256(data).hexdigest(),
                          'png_sha256': hashlib.sha256(png).hexdigest()})
    if sha256(source) != before:
        raise RuntimeError('source image changed during extraction')
    report = {'source_sha256': before, 'screenshots': shots,
              'source_unchanged': True, 'device_written': False}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data-copy', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    print(json.dumps(extract(args.data_copy, args.out), indent=2))
