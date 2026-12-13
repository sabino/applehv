#!/usr/bin/env python3
"""Bound one private XNU run on the partial PinePhone QEMU machine.

The staged kernel and Apple tree are user-supplied private work files. A
successful invocation means the bounded observation completed, not OS boot.
"""
import argparse
from datetime import datetime
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'work'
EXCEPTIONS = ('6 [FIQ]', '5 [IRQ]', '4 [Data Abort]', '1 [Undefined Instruction]')


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def private(path):
    path = path.resolve(strict=True)
    if WORK.resolve() not in path.parents:
        raise ValueError('Private diagnostic input must be under ignored work/')
    return path


def checked_private(path, expected):
    path = private(path)
    if sha256(path) != expected:
        raise ValueError(f'Hash differs for {path.name}')
    return path


def rtc_arguments(base):
    if base is None:
        return []
    parsed = datetime.strptime(base, '%Y-%m-%dT%H:%M:%S')
    if parsed.strftime('%Y-%m-%dT%H:%M:%S') != base:
        raise ValueError('RTC base must be UTC YYYY-MM-DDTHH:MM:SS')
    return ['-rtc', f'base={base},clock=vm']


def run(qemu, image, dtb, kernel, kernel_sha256, tree, tree_sha256,
        bootargs, bootargs_sha256, out, timeout=10, card=None, live_uart=False,
        rtc_base=None):
    rtc_options = rtc_arguments(rtc_base)
    out = out.resolve()
    if WORK.resolve() not in out.parents:
        raise ValueError('Evidence output must be under ignored work/')
    if not 1 <= timeout <= 30:
        raise ValueError('Diagnostic timeout must be 1–30 seconds')
    qemu = qemu.resolve(strict=True)
    image, dtb = private(image), private(dtb)
    kernel = checked_private(kernel, kernel_sha256)
    tree = checked_private(tree, tree_sha256)
    bootargs = checked_private(bootargs, bootargs_sha256)
    card = private(card) if card else None
    out.mkdir(parents=True, exist_ok=False)
    report = {
        'schema_version': 1, 'diagnostic_only': True,
        'native_xnu_boot_observed': False, 'complete_pinephone_machine': False,
        'physical_pinephone_executed': False, 'synthetic_sd_card': bool(card),
        'input_sha256': {name: sha256(path) for name, path in (
            ('qemu', qemu), ('image', image), ('dtb', dtb), ('kernel', kernel),
            ('tree', tree), ('bootargs', bootargs))},
        'timeout_seconds': timeout,
        'rtc_base_utc': rtc_base,
    }
    if card:
        report['input_sha256']['card'] = sha256(card)
    argv = [str(qemu), '-M',
            'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
            '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '512M',
            '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
            '-monitor', 'none', '-nic', 'none', '-no-reboot',
            '-kernel', str(image), '-dtb', str(dtb),
            '-device', f'loader,file={kernel},addr=0x50000000,force-raw=on',
            '-device', f'loader,file={tree},addr=0x50664000,force-raw=on',
            '-device', f'loader,file={bootargs},addr=0x5066c000,force-raw=on',
            '-d', 'int,guest_errors,unimp', '-D', str(out / 'qemu.log'),
            *rtc_options]
    if card:
        argv += ['-drive', f'if=sd,format=raw,snapshot=on,file={card}']
    report['command'] = argv
    uart_position = 0

    def show_new_uart():
        nonlocal uart_position
        path = out / 'uart0.txt'
        if not live_uart or not path.exists():
            return
        with path.open('rb') as stream:
            stream.seek(uart_position)
            data = stream.read()
            uart_position = stream.tell()
        if data:
            sys.stdout.buffer.write(data)
            sys.stdout.buffer.flush()

    try:
        with (out / 'stdout.txt').open('wb') as stdout, \
                (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + timeout
                while process.poll() is None and time.monotonic() < deadline:
                    show_new_uart()
                    time.sleep(.05)
                show_new_uart()
                report['stopped_by_timeout'] = process.poll() is None
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=5)
                show_new_uart()
            report['qemu_exit_code'] = None if report['stopped_by_timeout'] else process.returncode
    except OSError as error:
        report['error'] = str(error)
    for filename, key in (('uart0.txt', 'uart'), ('qemu.log', 'trace')):
        path = out / filename
        data = path.read_bytes() if path.exists() else b''
        report[key + '_bytes'] = len(data)
        report[key + '_sha256'] = hashlib.sha256(data).hexdigest()
        if key == 'uart':
            lines = data.decode('utf-8', errors='replace').splitlines()
            report['last_uart_lines'] = lines[-40:]
            report['root_mount_marker_seen'] = any(
                re.search(r'root(?:ing)? (?:device|filesystem).*mounted', line, re.I)
                for line in lines)
            report['launchd_observed'] = any('launchd[' in line for line in lines)
        else:
            content = data.decode('utf-8', errors='replace')
            report['exception_counts'] = {name: content.count(name)
                                          for name in EXCEPTIONS}
            report['unimplemented_count'] = content.lower().count('unimplemented')
            dfars = re.findall(r'DFAR (0x[0-9a-f]+)', content)
            report['data_abort_dfar_count'] = len(dfars)
            report['data_abort_unique_dfar_count'] = len(set(dfars))
            report['first_data_abort_dfar'] = dfars[0] if dfars else None
            report['last_data_abort_dfar'] = dfars[-1] if dfars else None
    if card:
        report['card_input_preserved'] = sha256(card) == report['input_sha256']['card']
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--image', type=Path, required=True)
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--kernel', type=Path, required=True)
    parser.add_argument('--expect-kernel-sha256', required=True)
    parser.add_argument('--tree', type=Path, required=True)
    parser.add_argument('--expect-tree-sha256', required=True)
    parser.add_argument('--bootargs', type=Path, required=True)
    parser.add_argument('--expect-bootargs-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--timeout', type=int, default=10)
    parser.add_argument('--card', type=Path)
    parser.add_argument('--live-uart', action='store_true',
                        help='Stream UART output to this terminal as QEMU runs')
    parser.add_argument('--rtc-base',
                        help='Reproducible UTC RTC base, YYYY-MM-DDTHH:MM:SS, clock=vm')
    args = parser.parse_args()
    report = run(args.qemu, args.image, args.dtb, args.kernel,
                 args.expect_kernel_sha256, args.tree, args.expect_tree_sha256,
                 args.bootargs, args.expect_bootargs_sha256, args.out,
                 timeout=args.timeout, card=args.card, live_uart=args.live_uart,
                 rtc_base=args.rtc_base)
    print(json.dumps({key: value for key, value in report.items()
                      if key not in ('command', 'last_uart_lines')}, indent=2))
    sys.exit(1 if report.get('error') or
             report.get('qemu_exit_code') not in (None, 0) else 0)
