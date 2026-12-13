#!/usr/bin/env python3
"""Bounded A64 RSB/AXP803 identity probe with fail-closed controls."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time

from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary, qmp


PROBE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f03400
    ldr x1, =0x01f01400
    ldr x2, =0x01f02c00
    ldr x3, =0x40090000
    ldr w4, [x0, #0x0c]
    str w4, [x3]
    ldr w4, [x0]
    str w4, [x3, #4]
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
    ldr w4, [x0, #0x28]
    str w4, [x3, #8]
    ldr w4, [x0, #0x0c]
    str w4, [x3, #12]
    str w4, [x0, #0x0c]
    ldr w4, =0x2d03a3
    str w4, [x0, #0x30]
    mov w4, #0xe8
    str w4, [x0, #0x2c]
    mov w4, #0x80
    str w4, [x0]
    ldr w4, [x0, #0x0c]
    str w4, [x3, #16]
    str w4, [x0, #0x0c]
    mov w4, #0x8b
    str w4, [x0, #0x2c]
    ldr w4, =0x2d0000
    str w4, [x0, #0x30]
    mov w4, #3
    str w4, [x0, #0x10]
    mov w4, #0x80
    str w4, [x0]
    ldr w4, [x0, #0x0c]
    str w4, [x3, #20]
    str w4, [x0, #0x0c]
    ldrb w4, [x0, #0x1c]
    str w4, [x3, #24]
    mov w4, #0x4e
    str w4, [x0, #0x2c]
    mov w4, #0x15
    str w4, [x0, #0x10]
    mov w4, #0x1a
    str w4, [x0, #0x1c]
    mov w4, #0x80
    str w4, [x0]
    ldr w4, [x0, #0x0c]
    str w4, [x3, #28]
    ldr w4, [x0]
    str w4, [x3, #32]
    ldr w4, =0x5253424f
    str w4, [x3, #36]
1:  b 1b
"""

NEGATIVE_READ_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f03400
    ldr x1, =0x40090000
    ldr w2, =0x42454652
    str w2, [x1]
    ldr w2, [x0, #0x14]
    str w2, [x1, #4]
    ldr w2, =0x41465452
    str w2, [x1, #8]
1:  b 1b
"""

NEGATIVE_WRITE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f03400
    ldr x1, =0x40090000
    ldr x3, =0x01f01400
    ldr x4, =0x01f02c00
    mov w5, #9
    str w5, [x3, #0x28]
    str w5, [x3, #0xb0]
    ldr w5, =0x77777722
    str w5, [x4]
    ldr w2, =0x42454657
    str w2, [x1]
    str w2, [x0, #0x14]
    ldr w2, =0x41465457
    str w2, [x1, #8]
1:  b 1b
"""

NEGATIVE_GATED_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f03400
    ldr x1, =0x40090000
    ldr w2, =0x42454647
    str w2, [x1]
    mov w2, #1
    str w2, [x0]
    ldr w2, =0x41465447
    str w2, [x1, #8]
1:  b 1b
"""

EXPECTED = (0, 0, 0x7c3e00, 1, 1, 1, 0x51, 1, 0, 0x5253424f)
NEGATIVE_MARKERS = {'read': 0x42454652, 'write': 0x42454657,
                    'gated': 0x42454647}


def parse_words(response, count):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != count:
        raise ValueError(f'expected {count} words, got {len(words)}')
    return tuple(int(word, 16) for word in words)


def run_one(qemu, dtb, reset, probe, out, secure, negative=None, timeout=5):
    qmp_path = out / 'qmp'
    log_path = out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null',
               '-serial', 'null', '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-d', 'guest_errors', '-D', str(log_path),
               '-qmp', f'unix:{qmp_path},server=on,wait=off']
    count = 3 if negative else len(EXPECTED)
    marker = NEGATIVE_MARKERS[negative] if negative else EXPECTED[-1]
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
                                       {'command-line': f'xp /{count}wx 0x40090000'})
                        words = parse_words(response, count)
                        if words[0 if negative else -1] == marker:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('RSB probe did not finish')
                        time.sleep(0.01)
                    if negative:
                        time.sleep(0.03)
                    registers = (qmp(sock, reader, 'human-monitor-command',
                                     {'command-line': 'info registers'})
                                 if negative else '')
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    log = log_path.read_text()
    if negative in ('read', 'write'):
        fault = f'unsupported RSB {negative} +0x14'
    else:
        fault = 'RSB write while gated or invalid size +0x0'
    passed = (words == ((marker, 0, 0) if negative else EXPECTED)
              and (not negative or (fault in log and
                                    'PC=0000000000000200' in registers))
              and (negative or 'unsupported AXP803 write reg 0x15 data 0x1a' not in log))
    return {'secure': secure, 'negative': negative, 'words': words,
            'passed': passed and process.returncode == 0,
            'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'axp803_analog_rail_emulation': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-rsb-') as temporary:
            temporary = Path(temporary)
            sources = ((None, PROBE_SOURCE), ('read', NEGATIVE_READ_SOURCE),
                       ('write', NEGATIVE_WRITE_SOURCE),
                       ('gated', NEGATIVE_GATED_SOURCE))
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            binaries = {}
            for name, source in sources:
                binary = temporary / f'{name or "probe"}.bin'
                compile_binary(source, 0x40080000, binary, clang, objcopy)
                binaries[name] = binary
            report['modes'] = []
            for secure in (False, True):
                for negative, _ in sources:
                    mode_out = out / (('secure' if secure else 'nonsecure') +
                                      (f'-negative-{negative}' if negative else ''))
                    mode_out.mkdir()
                    report['modes'].append(run_one(qemu, dtb, reset,
                        binaries[negative], mode_out, secure, negative))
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
