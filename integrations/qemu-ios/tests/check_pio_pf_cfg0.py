#!/usr/bin/env python3
"""Guest-check the A64 PF_CFG0 slice used by the PinePhone SPL."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'scripts'))
from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary, qmp  # noqa: E402

PIO = 0x01c20800
RAM_MARKERS = 0x40090000
BEFORE = 0x42454652
DONE = 0x50464330
INITIAL = 0x07777777
FINAL = 0x07222222

CONTROL = f'''\
.global _start
_start:
    ldr x0, ={PIO:#x}
    ldr x1, ={RAM_MARKERS:#x}
    ldr w4, ={BEFORE:#x}
    str w4, [x1]
    ldr w4, [x0, #0xb4]
    str w4, [x1, #4]
    mov w5, #0
    mov w6, #0xf
    mov w7, #2
1:
    ldr w4, [x0, #0xb4]
    lslv w8, w6, w5
    bic w4, w4, w8
    lslv w8, w7, w5
    orr w4, w4, w8
    str w4, [x0, #0xb4]
    add w5, w5, #4
    cmp w5, #24
    b.lo 1b
    ldr w4, [x0, #0xb4]
    str w4, [x1, #8]
    ldr w4, ={DONE:#x}
    str w4, [x1, #12]
2:  b 2b
'''

BAD_PF6 = f'''\
.global _start
_start:
    ldr x0, ={PIO:#x}
    ldr x1, ={RAM_MARKERS:#x}
    ldr w4, ={BEFORE:#x}
    str w4, [x1]
    ldr w4, [x0, #0xb4]
    ldr w5, =0x0f000000
    bic w4, w4, w5
    ldr w5, =0x02000000
    orr w4, w4, w5
    str w4, [x0, #0xb4]
    ldr w4, ={DONE:#x}
    str w4, [x1, #4]
1:  b 1b
'''

BAD_NEIGHBOR = f'''\
.global _start
_start:
    ldr x0, ={PIO:#x}
    ldr x1, ={RAM_MARKERS:#x}
    ldr w4, ={BEFORE:#x}
    str w4, [x1]
    ldr w4, [x0, #0xb8]
    ldr w4, ={DONE:#x}
    str w4, [x1, #4]
1:  b 1b
'''

def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def read_words(response, count):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != count:
        raise ValueError(f'expected {count} QMP words, found {len(words)}')
    return tuple(int(word, 16) for word in words)


def compile_probe(source, output, clang, objcopy):
    compile_binary(source, 0x40080000, output, clang, objcopy)


def run_one(qemu, dtb, reset, probe, out, secure, mode, timeout=5):
    out.mkdir()
    qmp_path = Path('/tmp') / f'ahv-pio-{os.getpid()}-{time.time_ns():x}.sock'
    log_path = out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-monitor', 'none', '-nic', 'none',
               '-serial', 'null', '-serial', 'null', '-serial', 'null',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-d', 'guest_errors', '-D', str(log_path),
               '-qmp', f'unix:{qmp_path},server=on,wait=off']
    binary_hash_before = sha256(qemu)
    with (out / 'stdout.txt').open('wb') as stdout, \
            (out / 'stderr.txt').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=stdout, stderr=stderr)
        try:
            deadline = time.monotonic() + timeout
            while not qmp_path.exists():
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError('PF_CFG0 QMP socket did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(qmp_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')
                    count = 4 if mode == 'control' else 2
                    marker = None
                    while True:
                        reply = qmp(
                            sock, reader, 'human-monitor-command',
                            {'command-line': f'xp /{count}wx {RAM_MARKERS:#x}'})
                        words = read_words(reply, count)
                        if words[0] == BEFORE and (
                                mode != 'control' or words[3] == DONE):
                            marker = words
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('PF_CFG0 guest probe did not reach marker')
                        time.sleep(0.01)
                    registers = ''
                    if mode != 'control':
                        time.sleep(0.03)
                        registers = qmp(sock, reader, 'human-monitor-command',
                                        {'command-line': 'info registers'})
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
            qmp_path.unlink(missing_ok=True)
    log = log_path.read_text(errors='replace')
    if mode == 'control':
        passed = (marker == (BEFORE, INITIAL, FINAL, DONE) and
                  'unsupported PIO' not in log)
    elif mode == 'bad-pf6':
        passed = (marker == (BEFORE, 0) and
                  'unsupported PIO write +0xb4' in log and
                  'PC=0000000000000200' in registers)
    else:
        passed = (marker == (BEFORE, 0) and
                  'unsupported PIO read +0xb8' in log and
                  'PC=0000000000000200' in registers)
    return {'secure': secure, 'mode': mode, 'marker_words': marker,
            'qemu_exit_code': process.returncode,
            'binary_sha256_before': binary_hash_before,
            'binary_sha256_after': sha256(qemu),
            'passed': passed, 'log_tail': log[-1500:]}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    initial_binary_hash = sha256(qemu)
    cases = []
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-pio-pf-cfg0-') as temp:
            temp = Path(temp)
            reset = temp / 'reset.bin'
            compile_probe(RESET_SOURCE, reset, clang, objcopy)
            modes = {'control': CONTROL, 'bad-pf6': BAD_PF6,
                     'bad-neighbor': BAD_NEIGHBOR}
            for secure in (True, False):
                for mode, source in modes.items():
                    probe = temp / f'{mode}-{"secure" if secure else "nonsecure"}.bin'
                    compile_probe(source, probe, clang, objcopy)
                    case_out = out / f'{mode}-{"secure" if secure else "nonsecure"}'
                    cases.append(run_one(qemu, dtb, reset, probe, case_out,
                                         secure, mode))
        final_binary_hash = sha256(qemu)
        report = {
            'schema_version': 1,
            'passed': (initial_binary_hash == final_binary_hash and
                       all(case['passed'] and
                           case['binary_sha256_before'] == initial_binary_hash and
                           case['binary_sha256_after'] == initial_binary_hash
                           for case in cases)),
            'qemu_sha256_before': initial_binary_hash,
            'qemu_sha256_after': final_binary_hash,
            'dtb_sha256': sha256(dtb),
            'tested_register': 'A64 PIO PF_CFG0 at 0x01c208b4',
            'reset_value': f'0x{INITIAL:08x}',
            'sd0_fields': 'PF0..PF5 function 2; PF6/reserved bits unchanged',
            'cases': cases,
        }
    except Exception as exc:
        report = {'schema_version': 1, 'passed': False,
                  'qemu_sha256_before': initial_binary_hash,
                  'dtb_sha256': sha256(dtb), 'error': str(exc),
                  'cases': cases}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True, type=Path)
    parser.add_argument('--dtb', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--clang', default='clang')
    parser.add_argument('--objcopy', default='llvm-objcopy')
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out, args.clang, args.objcopy)
    print(json.dumps(result, indent=2))
    sys.exit(0 if result['passed'] else 1)
