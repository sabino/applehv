#!/usr/bin/env python3
"""Apply only the DEDUPE entries of an explicitly reviewed retention manifest."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.work_images import identity, reflink_identical, regular_work_file


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('--apply', action='store_true')
    parser.add_argument('--approved-sha256')
    parser.add_argument('--receipt', type=Path)
    args = parser.parse_args()
    data = args.manifest.read_bytes()
    manifest_hash = hashlib.sha256(data).hexdigest()
    plan = json.loads(data)
    entries = [item for item in plan['files'] if item.get('class') == 'DEDUPE']
    indexed = {item['path']: item for item in plan['files']}
    if args.apply and (args.approved_sha256 != manifest_hash or args.receipt is None):
        parser.error('--apply requires the approved manifest hash and a new receipt')
    # Validate every pathname before performing even the first replacement.
    for item in entries:
        target = regular_work_file(ROOT, item['path'])
        regular_work_file(ROOT, item['dedupe_source'])
        token = tuple(item[key] for key in ('device', 'inode', 'size', 'mtime_ns', 'ctime_ns'))
        if identity(target.stat()) != token:
            raise ValueError('target changed since inventory: ' + item['path'])
    if not args.apply:
        print(json.dumps({'manifest_sha256': manifest_hash, 'apply': False,
                          'files': len(entries), 'paths_retained': True}, indent=2))
        return
    with args.receipt.open('x') as receipt:
        receipt.write(json.dumps({'manifest_sha256': manifest_hash}) + '\n')
        receipt.flush()
        for item in entries:
            source = indexed[item['dedupe_source']]
            cached = source if (not source.get('hash_status', '').startswith('recorded') and
                                source.get('hash_status')) else None
            result = reflink_identical(ROOT, item['dedupe_source'], item['path'],
                                      item['sha256'], verified_source_record=cached)
            receipt.write(json.dumps(result) + '\n')
            receipt.flush()
    print(json.dumps({'files_reflinked': len(entries), 'receipt': str(args.receipt)}))


if __name__ == '__main__':
    main()
