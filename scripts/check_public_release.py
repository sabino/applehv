#!/usr/bin/env python3
"""Check tracked source artifacts before a proposed public source release."""

import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
PRIVATE_DIRECTORIES = ('work/', 'firmware/', 'vendor/', 'dist/', 'build/')
PRIVATE_SUFFIXES = ('.ipsw', '.dmg', '.img', '.qcow2', '.rom', '.bin', '.elf', '.key', '.p12', '.pfx')
PRIVATE_MARKERS = tuple(b'-----BEGIN ' + kind + b'PRIVATE KEY-----'
                        for kind in (b'', b'OPENSSH '))
MAX_TEXT_BYTES = 2 * 1024 * 1024
CHAIN_SPEC = ROOT / 'specs/public-reproduction-chain.json'


def git(*args):
    return subprocess.run(
        ['git', *args], cwd=ROOT, check=True, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    ).stdout


def main():
    errors = []
    review = []
    incomplete_stages = []
    try:
        tracked_files = set(item.decode('utf-8', 'surrogateescape') for item in
                            git('ls-files', '--cached', '-z').split(b'\0') if item)
        candidate_files = [item for item in git(
            'ls-files', '--cached', '--others', '--exclude-standard', '-z'
        ).split(b'\0') if item]
        history = [item for item in git('rev-list', '--objects', '--all').splitlines() if item]
    except (OSError, subprocess.CalledProcessError) as exc:
        print(json.dumps({'status': 'error', 'reason': str(exc)}, indent=2))
        return 2

    try:
        chain = json.loads(CHAIN_SPEC.read_text())
        for stage in chain['tracked_stages']:
            source = stage['source']
            if source not in tracked_files or not (ROOT / source).is_file():
                errors.append(f'reproduction stage source is not tracked: {source}')
        incomplete_stages = [stage['name'] for stage in chain['missing_stages']]
    except (OSError, ValueError, KeyError, TypeError) as exc:
        errors.append(f'invalid public reproduction chain: {exc}')

    for encoded_path in candidate_files:
        name = encoded_path.decode('utf-8', 'surrogateescape')
        lowered = name.lower()
        if lowered.startswith(PRIVATE_DIRECTORIES) or lowered.endswith(PRIVATE_SUFFIXES):
            errors.append(f'private artifact path tracked: {name}')
            continue
        candidate = ROOT / name
        if candidate.is_symlink():
            errors.append(f'symlink requires manual replacement: {name}')
            continue
        blob = candidate.read_bytes()
        if any(marker in blob for marker in PRIVATE_MARKERS):
            errors.append(f'private key marker in tracked file: {name}')
        if len(blob) > MAX_TEXT_BYTES:
            review.append(f'large tracked file requires manual inspection: {name}')

    historic_private = []
    for line in history:
        _, _, encoded_name = line.partition(b' ')
        if not encoded_name:
            continue
        name = encoded_name.decode('utf-8', 'surrogateescape')
        lowered = name.lower()
        if lowered.startswith(PRIVATE_DIRECTORIES) or lowered.endswith(PRIVATE_SUFFIXES):
            historic_private.append(name)
    if historic_private:
        review.append(f'{len(set(historic_private))} private-looking paths occur in Git history')

    print(json.dumps({
        'status': 'fail' if errors else ('incomplete' if incomplete_stages else 'pass_with_review'),
        'source_chain_declared_complete': not errors and not incomplete_stages,
        'incomplete_stages': incomplete_stages,
        'candidate_files': len(candidate_files),
        'history_objects': len(history),
        'errors': errors,
        'manual_review': review + [
            'Inspect the full proposed tree and Git history for identifiers, credentials, '
            'proprietary bytes, third-party licensing and sensitive logs.'
        ],
        'history_private_paths': sorted(set(historic_private))[:30],
    }, indent=2))
    return 1 if errors or incomplete_stages else 0


if __name__ == '__main__':
    sys.exit(main())
