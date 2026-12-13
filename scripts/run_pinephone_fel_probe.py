#!/usr/bin/env python3
"""Run a reviewed returning SRAM LED probe on an A64 already in FEL.

Without --run this validates the build and prints a plan only. This never
enters FEL, writes storage, initializes DRAM or resets the phone.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time


def checked_image(manifest_path):
    manifest = json.loads(manifest_path.read_text())
    if (manifest.get('schema_version') != 1 or
            manifest.get('kind') != 'pinephone-a64-fel-led-probe' or
            manifest.get('load_address') != 0x10000 or
            manifest.get('entry_address') != 0x10000 or
            manifest.get('max_size') != 0x1000 or
            manifest.get('image_file') != 'fel-led.bin'):
        raise ValueError('Unexpected probe manifest contract')
    path = manifest_path.parent / 'fel-led.bin'
    if path.is_symlink() or not path.is_file():
        raise ValueError('Probe must be a regular, non-symlink file')
    data = path.read_bytes()
    if not 0 < len(data) <= 0x1000 or len(data) != manifest.get('image_size'):
        raise ValueError('Probe exceeds the reviewed 0x10000..0x10fff window')
    if hashlib.sha256(data).hexdigest() != manifest.get('image_sha256'):
        raise ValueError('Probe hash mismatch')
    return data, manifest


def is_a64_version(output):
    return re.search(r'AWUSBFEX\s+soc=0*1689\(A64\)(?:\s|$)', output) is not None


def execute_probe(tool, manifest_path, out, command_runner=subprocess.run, *, device):
    if not re.fullmatch(r'[0-9]{1,3}:[0-9]{1,3}', device):
        raise ValueError('Explicit USB bus:device selector required')
    data, manifest = checked_image(manifest_path)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False, 'commands': [],
              'image_sha256': manifest['image_sha256'],
              'execution_requested': False, 'fel_responsive_after': False,
              'storage_write_requested': False, 'led_observation': 'pending'}

    def run(*args):
        command = [str(tool), '--dev', device, *map(str, args)]
        record = {'command': command}
        report['commands'].append(record)
        started = time.monotonic()
        try:
            result = command_runner(command, capture_output=True, text=True,
                                    timeout=15, check=False)
        except subprocess.TimeoutExpired:
            record.update(outcome='deadline-exceeded', device_state='unknown')
            raise
        finally:
            record['elapsed_seconds'] = time.monotonic() - started
        record.update(returncode=result.returncode, stdout=result.stdout,
                      stderr=result.stderr, outcome='returned' if result.returncode == 0 else 'tool-error')
        if result.returncode:
            raise RuntimeError(f'FEL command failed: {args[0]}')
        return result.stdout

    try:
        if not is_a64_version(run('version')):
            raise ValueError('Connected FEL device did not identify as A64')
        # Freeze the validated bytes for this run; do not upload a mutable input.
        upload = out / 'upload.bin'
        upload.write_bytes(data)
        run('write', '0x10000', upload)
        readback = out / 'readback.bin'
        run('read', '0x10000', str(len(data)), readback)
        if readback.read_bytes() != data:
            raise ValueError('SRAM readback mismatch; execution refused')
        report['execution_requested'] = True
        run('execute', '0x10000')
        report['fel_responsive_after'] = is_a64_version(run('version'))
        if not report['fel_responsive_after']:
            raise ValueError('FEL return not confirmed')
        report['passed'] = True
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', required=True, type=Path)
    parser.add_argument('--sunxi-fel', default='sunxi-fel')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--device', help='reviewed FEL USB bus:device number; required with --run')
    parser.add_argument('--run', action='store_true', help='perform the reviewed physical SRAM test')
    args = parser.parse_args()
    try:
        data, manifest = checked_image(args.manifest.resolve())
        if not args.run:
            print(json.dumps({'plan_only': True, 'size': len(data),
                              'load_address': '0x10000', 'entry_address': '0x10000',
                              'image_sha256': manifest['image_sha256'],
                              'sequence': ['identify A64 FEL', 'upload SRAM',
                                           'verify SRAM readback', 'execute',
                                           'confirm FEL responds again']}, indent=2))
            return 0
        if not args.out or not args.device:
            parser.error('--run requires --device and a new --out directory')
        tool = shutil.which(args.sunxi_fel)
        if not tool:
            raise ValueError('sunxi-fel executable not found')
        report = execute_probe(Path(tool).resolve(), args.manifest.resolve(), args.out.resolve(), device=args.device)
        print(json.dumps(report, indent=2))
        return 0 if report['passed'] else 1
    except (OSError, ValueError) as error:
        print(f'FEL probe: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
