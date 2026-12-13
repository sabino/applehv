#!/usr/bin/env python3
"""Initialize reviewed PinePhone SPL over FEL, test and restore one DRAM page.

Plan-only unless --run is supplied. SPL itself changes board power/clock/DRAM
state; review the exact build first. No storage or U-Boot proper is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import time

TEST_ADDRESS = 0x43000000
TEST_SIZE = 4096


def validate_spl(data, expected_hash):
    if hashlib.sha256(data).hexdigest() != expected_hash:
        raise ValueError('SPL differs from the reviewed hash')
    if not 96 <= len(data) <= 0x21200 or len(data) % 4:
        raise ValueError('Invalid A64 SRAM SPL size')
    if data[4:12] != b'eGON.BT0' or data[20:23] != b'SPL':
        raise ValueError('Missing sunxi SPL header')
    words = list(struct.unpack('<' + 'I' * (len(data) // 4), data))
    if words[4] != len(data):
        raise ValueError('Standalone SPL required; appended payloads rejected')
    stored = words[3]
    words[3] = 0x5F0A6C39
    if sum(words) & 0xFFFFFFFF != stored:
        raise ValueError('SPL eGON checksum mismatch')


def trained_size(header):
    if (len(header) != 96 or header[4:12] != b'eGON.FEL' or
            header[20:23] != b'SPL' or not 3 <= header[23] < 32):
        raise ValueError('SPL return/DRAM header is missing')
    size = struct.unpack_from('<I', header, 36)[0]
    if size != 3072:
        raise ValueError(f'Expected this PinePhone to report 3072 MiB, got {size}')
    return size


def run_probe(tool, device, spl, expected_hash, out, command_runner=subprocess.run):
    if not re.fullmatch(r'[0-9]{1,3}:[0-9]{1,3}', device):
        raise ValueError('Explicit USB bus:device selector required')
    data = spl.read_bytes()
    validate_spl(data, expected_hash)
    out.mkdir(parents=True, exist_ok=False)
    report = dict(schema_version=1, passed=False, spl_sha256=expected_hash,
                  commands=[], test_address=hex(TEST_ADDRESS), test_bytes=TEST_SIZE,
                  storage_write_requested=False, restored=False,
                  limitations='One DRAM page only; not a full memory, display or XNU test')
    touched = False
    transport_unknown = False
    saved = out / 'original.bin'

    def call(*args):
        nonlocal transport_unknown
        command = [str(tool), '--dev', device, *map(str, args)]
        entry = {'command': command}
        report['commands'].append(entry)
        started = time.monotonic()
        try:
            result = command_runner(command, capture_output=True, text=True, timeout=30, check=False)
        except subprocess.TimeoutExpired:
            transport_unknown = True
            entry.update(outcome='deadline-exceeded', device_state='unknown')
            report['device_state'] = 'unknown'
            raise
        finally:
            entry['elapsed_seconds'] = time.monotonic() - started
        entry.update(returncode=result.returncode, stdout=result.stdout, stderr=result.stderr,
                     outcome='returned' if result.returncode == 0 else 'tool-error')
        if result.returncode:
            transport_unknown = True
            entry['device_state'] = 'unknown'
            report['device_state'] = 'unknown'
            raise RuntimeError(f'FEL {args[0]} failed with exit status {result.returncode}')
        return result.stdout

    def version():
        if not re.search(r'AWUSBFEX\s+soc=0*1689\(A64\)(?:\s|$)', call('version')):
            raise ValueError('A64 FEL identity not confirmed')

    try:
        version()
        frozen = out / 'sunxi-spl.bin'
        frozen.write_bytes(data)
        call('spl', frozen)
        version()
        header = out / 'returned-spl-header.bin'
        call('read', '0x10000', '96', header)
        report['dram_mib'] = trained_size(header.read_bytes())
        call('read', hex(TEST_ADDRESS), str(TEST_SIZE), saved)
        original = saved.read_bytes()
        if len(original) != TEST_SIZE:
            raise ValueError('Short DRAM backup; refusing pattern writes')
        report['original_sha256'] = hashlib.sha256(original).hexdigest()
        for index, invert in enumerate((0, 0xFFFFFFFF)):
            pattern = b''.join(struct.pack('<I', (TEST_ADDRESS + offset) ^ 0xA5C39E17 ^ invert)
                               for offset in range(0, TEST_SIZE, 4))
            expected = out / f'pattern-{index}.bin'
            expected.write_bytes(pattern)
            observed = out / f'readback-{index}.bin'
            touched = True
            call('write', hex(TEST_ADDRESS), expected)
            call('read', hex(TEST_ADDRESS), str(TEST_SIZE), observed)
            if observed.read_bytes() != pattern:
                raise ValueError(f'DRAM pattern {index} failed')
        report['patterns_matched'] = 2
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
    finally:
        if touched and transport_unknown:
            report['restoration_skipped'] = 'FEL transport failed; device state is unknown'
        elif touched:
            try:
                call('write', hex(TEST_ADDRESS), saved)
                restored = out / 'restored.bin'
                call('read', hex(TEST_ADDRESS), str(TEST_SIZE), restored)
                report['restored'] = restored.read_bytes() == saved.read_bytes()
                if not report['restored']:
                    raise ValueError('DRAM restoration readback mismatch')
                version()
            except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
                report['restore_error'] = str(error)
        report['passed'] = (report.get('patterns_matched') == 2 and report['restored']
                            and 'error' not in report and 'restore_error' not in report)
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--spl', required=True, type=Path)
    parser.add_argument('--expected-spl-sha256', required=True)
    parser.add_argument('--device')
    parser.add_argument('--sunxi-fel', default='sunxi-fel')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--run', action='store_true')
    args = parser.parse_args()
    try:
        validate_spl(args.spl.read_bytes(), args.expected_spl_sha256)
        if not args.run:
            print(json.dumps(dict(plan_only=True, spl_sha256=args.expected_spl_sha256,
                                  test_address=hex(TEST_ADDRESS), test_bytes=TEST_SIZE,
                                  required_review='PinePhone 3 GiB returning SPL build and power settings'), indent=2))
            return 0
        if not args.device or not args.out:
            parser.error('--run requires --device and a new --out')
        tool = shutil.which(args.sunxi_fel)
        if not tool:
            raise ValueError('sunxi-fel executable not found')
        report = run_probe(Path(tool).resolve(), args.device, args.spl.resolve(),
                           args.expected_spl_sha256, args.out.resolve())
        print(json.dumps(report, indent=2))
        return 0 if report['passed'] else 1
    except (OSError, ValueError) as error:
        print(f'FEL DRAM: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
