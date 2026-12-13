#!/usr/bin/env python3
"""Exercise the narrow AXP803 register path in both QEMU security views."""

import argparse
import hashlib
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from check_qemu_pinephone_rsb import parse_words
from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary, qmp


# Each successful RD8 contributes status, data. A failed RD8 contributes only
# status because RSB_DATA is undefined after a failed transaction.
OPERATIONS = (
    ('read', 0x03, None, 1, 0x51),
    ('read', 0x12, None, 1, 0x00),
    ('read', 0x15, None, 1, 0x16),
    ('read', 0x16, None, 1, 0x16),
    ('read', 0x90, None, 1, 0x07),
    ('read', 0x91, None, 1, 0x1a),
    ('write', 0x15, 0x1a, 1, None),
    ('read', 0x15, None, 1, 0x1a),
    ('write', 0x12, 0x08, 1, None),
    ('read', 0x12, None, 1, 0x08),
    ('write', 0x91, 0x1a, 1, None),
    ('write', 0x90, 0x03, 1, None),
    ('write', 0x16, 0x0b, 1, None),
    ('write', 0x12, 0x18, 1, None),
    ('read', 0x12, None, 1, 0x18),
    ('read', 0x16, None, 1, 0x0b),
    ('read', 0x90, None, 1, 0x03),
    ('read', 0x91, None, 1, 0x1a),
    ('write', 0x15, 0x1f, 2, None),  # Invalid DLDO1 encoding.
    ('read', 0x15, None, 1, 0x1a),  # Failed write left register unchanged.
    ('read', 0x99, None, 2, None),  # Unsupported PMIC register.
    ('write', 0x99, 0, 2, None),
    ('read', 0x12, None, 1, 0x18),
)
MARKER = 0x4158504d
EXPECTED = tuple(word for _, _, _, status, data in OPERATIONS
                 for word in ((status, data) if data is not None else (status,))) + (MARKER,)


def probe_source(operations=OPERATIONS):
    source = r"""
.global _start
_start:
    ldr x0, =0x01f03400
    ldr x1, =0x01f01400
    ldr x2, =0x01f02c00
    ldr x3, =0x40090000
    mov w4, #9
    str w4, [x1, #0x28]
    str w4, [x1, #0xb0]
    ldr w4, =0x77777722
    str w4, [x2]
    mov w4, #1
    str w4, [x0]
    mov w4, #0x103
    str w4, [x0, #4]
    ldr w4, =0x807c3e00
    str w4, [x0, #0x28]
    ldr w4, [x0, #0x0c]
    str w4, [x0, #0x0c]
    ldr w4, =0x2d03a3
    str w4, [x0, #0x30]
    mov w4, #0xe8
    str w4, [x0, #0x2c]
    mov w4, #0x80
    str w4, [x0]
    ldr w4, [x0, #0x0c]
    str w4, [x0, #0x0c]
"""
    for operation, register, value, status, data in operations:
        source += f'    mov w8, #{register}\n'
        if operation == 'write':
            source += f'    mov w9, #{value}\n'
        source += f'    bl rsb_{operation}\n    str w10, [x3], #4\n'
        if data is not None:
            source += '    str w11, [x3], #4\n'
    source += f'    ldr w4, ={MARKER}\n    str w4, [x3]\n1:  b 1b\n'
    source += r"""
rsb_read:
    mov w4, #0x8b
    str w4, [x0, #0x2c]
    ldr w4, =0x2d0000
    str w4, [x0, #0x30]
    str w8, [x0, #0x10]
    mov w4, #0x80
    str w4, [x0]
    ldr w10, [x0, #0x0c]
    ldr w11, [x0, #0x1c]
    str w10, [x0, #0x0c]
    ret
rsb_write:
    mov w4, #0x4e
    str w4, [x0, #0x2c]
    ldr w4, =0x2d0000
    str w4, [x0, #0x30]
    str w8, [x0, #0x10]
    str w9, [x0, #0x1c]
    mov w4, #0x80
    str w4, [x0]
    ldr w10, [x0, #0x0c]
    str w10, [x0, #0x0c]
    ret
"""
    return source


def run_one(qemu, dtb, reset, probe, out, secure, timeout=6,
            expected=EXPECTED, machine_extra='', negative_patterns=None):
    out.mkdir()
    qmp_path = out / 'qmp'
    log_path = out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2{machine_extra}',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null',
               '-serial', 'null', '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-d', 'guest_errors', '-D', str(log_path),
               '-qmp', f'unix:{qmp_path},server=on,wait=off']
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
                    while True:
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': f'xp /{len(expected)}wx 0x40090000'})
                        words = parse_words(response, len(expected))
                        if words[-1] == MARKER:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('AXP803 probe did not finish')
                        time.sleep(0.01)
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    log = log_path.read_text()
    if negative_patterns is None:
        negative_patterns = ('unsupported AXP803 write reg 0x15 data 0x1f',
                             'unsupported AXP803 read reg 0x99',
                             'unsupported AXP803 write reg 0x99 data 0x0')
    rejected = all(pattern in log for pattern in negative_patterns)
    return {'secure': secure, 'words': words, 'negative_logged': rejected,
            'passed': words == expected and rejected and process.returncode == 0,
            'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'panel_model': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-axp803-') as temporary:
            temporary = Path(temporary)
            reset, probe = temporary / 'reset.bin', temporary / 'probe.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            compile_binary(probe_source(), 0x40080000, probe, clang, objcopy)
            report['modes'] = [run_one(qemu, dtb, reset, probe, out / name, secure)
                               for name, secure in (('nonsecure', False), ('secure', True))]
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
    sys.exit(0 if result['passed'] else 1)
