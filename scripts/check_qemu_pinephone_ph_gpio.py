#!/usr/bin/env python3
"""Probe the A64 PH4 input and PH11 reset-output PIO contract in QEMU."""

import argparse
import hashlib
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary, qmp
from check_qemu_pinephone_rsb import parse_words


PIO = 0x01c20800
READY_HIGH = 0x50483448
READY_LOW = 0x5048344c
DONE = 0x50484f4b
BEFORE = 0x42454652
AFTER = 0x41465452
EXPECTED = (0x77777777, 0x00007777, 0, 0x00001777,
            0x77707777, 0x800, 0x800, READY_HIGH,
            0x810, READY_LOW, 0x800, 0, DONE)
NEGATIVE = {
    'read': ('ldr w4, [x0, #0x114]', 'read +0x114'),
    'write': ('str w4, [x0, #0x114]', 'write +0x114'),
    'other-pin': ('ldr w4, =0x77777077\n    str w4, [x0, #0xfc]',
                  'write +0xfc'),
    'bad-ph4-mode': ('ldr w4, =0x77727777\n    str w4, [x0, #0xfc]',
                     'write +0xfc'),
    'bad-ph11-mode': ('ldr w4, =0x00002777\n    str w4, [x0, #0x100]',
                      'write +0x100'),
    'other-pb-pin': ('ldr w4, =0x00000177\n    str w4, [x0, #0x28]',
                     'write +0x28'),
    'other-pd-pin': ('mov w4, #1\n    str w4, [x0, #0x8c]',
                     'write +0x8c'),
}


PROBE_SOURCE = f"""
.global _start
_start:
    ldr x0, ={PIO:#x}
    ldr x1, =0x40090000
    ldr w4, [x0, #0xfc]
    str w4, [x1, #0]
    ldr w4, [x0, #0x100]
    str w4, [x1, #4]
    ldr w4, [x0, #0x10c]
    str w4, [x1, #8]
    orr w4, w4, #0x800
    str w4, [x0, #0x10c]
    ldr w4, [x0, #0x100]
    bic w4, w4, #0xf000
    orr w4, w4, #0x1000
    str w4, [x0, #0x100]
    ldr w4, [x0, #0x100]
    str w4, [x1, #12]
    ldr w4, [x0, #0xfc]
    bic w4, w4, #0xf0000
    str w4, [x0, #0xfc]
    ldr w4, [x0, #0xfc]
    str w4, [x1, #16]
    ldr w4, [x0, #0x10c]
    str w4, [x1, #20]
    orr w4, w4, #0x10
    str w4, [x0, #0x10c]
    ldr w4, [x0, #0x10c]
    str w4, [x1, #24]
    ldr w4, ={READY_HIGH:#x}
    str w4, [x1, #28]
1:  ldr w4, [x0, #0x10c]
    tst w4, #0x10
    b.eq 1b
    str w4, [x1, #32]
    ldr w4, ={READY_LOW:#x}
    str w4, [x1, #36]
2:  ldr w4, [x0, #0x10c]
    tst w4, #0x10
    b.ne 2b
    str w4, [x1, #40]
    bic w4, w4, #0x800
    str w4, [x0, #0x10c]
    ldr w4, [x0, #0x10c]
    str w4, [x1, #44]
    ldr w4, ={DONE:#x}
    str w4, [x1, #48]
3:  b 3b
"""


def negative_source(mode):
    operation, _ = NEGATIVE[mode]
    return ('.global _start\n_start:\n'
            f'    ldr x0, ={PIO:#x}\n'
            '    ldr x1, =0x40090000\n'
            f'    ldr w4, ={BEFORE:#x}\n'
            '    str w4, [x1]\n'
            '    mov w4, #1\n' +
            f'    {operation}\n' +
            f'    ldr w4, ={AFTER:#x}\n'
            '    str w4, [x1, #8]\n'
            '1:  b 1b\n')


def run_one(qemu, dtb, reset, probe, out, secure, mode, timeout=5):
    out.mkdir()
    qmp_path = out / 'qmp'
    log_path = out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2,ph4-input-high=off',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null',
               '-serial', 'null', '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-d', 'guest_errors', '-D', str(log_path),
               '-qmp', f'unix:{qmp_path},server=on,wait=off']
    count = len(EXPECTED) if mode is None else 3
    with (out / 'stdout.txt').open('wb') as stdout, \
            (out / 'stderr.txt').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=stdout, stderr=stderr)
        try:
            deadline = time.monotonic() + timeout
            while not qmp_path.exists():
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError('QMP did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(qmp_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')

                    def words_now():
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': f'xp /{count}wx 0x40090000'})
                        return parse_words(response, count)

                    while True:
                        words = words_now()
                        if mode is None and words[7] == READY_HIGH:
                            break
                        if mode is not None and words[0] == BEFORE:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('PIO probe did not reach first marker')
                        time.sleep(0.01)
                    if mode is None:
                        initial_words = words
                        qmp(sock, reader, 'qom-set',
                            {'path': '/machine', 'property': 'ph4-input-high',
                             'value': True})
                        while words[9] != READY_LOW:
                            if time.monotonic() >= deadline:
                                raise RuntimeError('PH4 high was not observed')
                            words = words_now()
                            time.sleep(0.01)
                        qmp(sock, reader, 'qom-set',
                            {'path': '/machine', 'property': 'ph4-input-high',
                             'value': False})
                        while words[-1] != DONE:
                            if time.monotonic() >= deadline:
                                raise RuntimeError('PH4 low was not observed')
                            words = words_now()
                            time.sleep(0.01)
                        registers = ''
                    else:
                        initial_words = None
                        time.sleep(0.03)
                        registers = qmp(sock, reader, 'human-monitor-command',
                                        {'command-line': 'info registers'})
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    log = log_path.read_text()
    if mode is None:
        passed = (words == EXPECTED and initial_words[6] == 0x800 and
                  process.returncode == 0 and
                  'unsupported PIO' not in log)
    else:
        passed = (words == (BEFORE, 0, 0) and
                  f'unsupported PIO {NEGATIVE[mode][1]}' in log and
                  'PC=0000000000000200' in registers and
                  process.returncode == 0)
    return {'secure': secure, 'mode': mode or 'control',
            'words': words, 'passed': passed,
            'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'external_ph4_only': True, 'goodix_controller_model': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-ph-gpio-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            binaries = {}
            for mode in (None, *NEGATIVE):
                binary = temporary / f'{mode or "control"}.bin'
                compile_binary(PROBE_SOURCE if mode is None else
                               negative_source(mode), 0x40080000,
                               binary, clang, objcopy)
                binaries[mode] = binary
            report['modes'] = [run_one(qemu, dtb, reset, binaries[mode],
                                       out / (('secure' if secure else 'nonsecure') +
                                              '-' + (mode or 'control')),
                                       secure, mode)
                               for secure in (False, True)
                               for mode in binaries]
        report['passed'] = all(mode['passed'] for mode in report['modes'])
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        report['error'] = str(error)
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
