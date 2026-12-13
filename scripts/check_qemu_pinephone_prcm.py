#!/usr/bin/env python3
"""Guest check of the partial A64 R_PRCM APB0 gate and reset registers."""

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
    ldr x0, =0x01f01400
    ldr x1, =0x40090000
    ldr w2, [x0, #0x28]
    str w2, [x1, #0]
    ldr w2, [x0, #0xb0]
    str w2, [x1, #4]
    mov w2, #9
    str w2, [x0, #0x28]
    str w2, [x0, #0xb0]
    ldr w2, [x0, #0x28]
    str w2, [x1, #8]
    ldr w2, [x0, #0xb0]
    str w2, [x1, #12]
    mov w2, #8
    str w2, [x0, #0x28]
    mov w2, #1
    str w2, [x0, #0xb0]
    ldr w2, [x0, #0x28]
    str w2, [x1, #16]
    ldr w2, [x0, #0xb0]
    str w2, [x1, #20]
    ldr w2, [x0, #0x28]
    str w2, [x1, #24]
    ldr w2, =0x5052434d
    str w2, [x1, #28]
1:  b 1b
"""

EXPECTED = (0, 0, 9, 9, 8, 1, 8, 0x5052434d)

NEGATIVE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f01400
    ldr x1, =0x40090000
    ldr w2, =0x42454652
    str w2, [x1]
    ldr w2, [x0, #0x2c]
    str w2, [x1, #4]
    ldr w2, =0x41465452
    str w2, [x1, #8]
1:  b 1b
"""


def parse_words(response):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != len(EXPECTED):
        raise ValueError(f'expected {len(EXPECTED)} words, got {len(words)}')
    return tuple(int(word, 16) for word in words)


def run_one(qemu, dtb, reset, probe, out, secure, timeout=5):
    socket_path = out / 'qmp'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null',
               '-serial', 'null', '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-qmp', f'unix:{socket_path},server=on,wait=off']
    with (out / 'stdout.txt').open('wb') as stdout, \
            (out / 'stderr.txt').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=stdout, stderr=stderr)
        try:
            deadline = time.monotonic() + timeout
            while not socket_path.exists():
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError('QMP did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(socket_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')
                    while True:
                        text = qmp(sock, reader, 'human-monitor-command',
                                   {'command-line': 'xp /8wx 0x40090000'})
                        words = parse_words(text)
                        if words[-1] == EXPECTED[-1]:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('R_PRCM probe did not finish')
                        time.sleep(0.01)
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    return {'secure': secure, 'command': command, 'words': words,
            'passed': words == EXPECTED and process.returncode == 0,
            'exit_code': process.returncode}


def run_negative(qemu, dtb, reset, probe, out, secure, timeout=5):
    socket_path = out / 'qmp'
    log_path = out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null',
               '-serial', 'null', '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-d', 'guest_errors', '-D', str(log_path),
               '-qmp', f'unix:{socket_path},server=on,wait=off']
    with (out / 'stdout.txt').open('wb') as stdout, \
            (out / 'stderr.txt').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=stdout, stderr=stderr)
        try:
            deadline = time.monotonic() + timeout
            while not socket_path.exists():
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError('negative QMP did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(socket_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')
                    while True:
                        text = qmp(sock, reader, 'human-monitor-command',
                                   {'command-line': 'xp /3wx 0x40090000'})
                        words = tuple(int(value, 16) for value in
                                      re.findall(r'0x[0-9a-fA-F]{8}\b', text))
                        if words[0] == 0x42454652:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('negative guest did not reach probe')
                        time.sleep(0.01)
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
    passed = (words == (0x42454652, 0, 0) and
              'unsupported R_PRCM read +0x2c' in log and
              'PC=0000000000000200' in registers and
              process.returncode == 0)
    return {'secure': secure, 'command': command, 'words': words,
            'registers': registers.splitlines()[0],
            'unsupported_logged': 'unsupported R_PRCM read +0x2c' in log,
            'passed': passed, 'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'complete_r_prcm_emulation': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-prcm-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            probe = temporary / 'probe.bin'
            negative = temporary / 'negative.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            compile_binary(PROBE_SOURCE, 0x40080000, probe, clang, objcopy)
            compile_binary(NEGATIVE_SOURCE, 0x40080000, negative,
                           clang, objcopy)
            report['probe_sha256'] = hashlib.sha256(probe.read_bytes()).hexdigest()
            report['negative_sha256'] = hashlib.sha256(negative.read_bytes()).hexdigest()
            report['modes'] = []
            report['negative_modes'] = []
            for secure in (False, True):
                mode_out = out / ('secure' if secure else 'nonsecure')
                mode_out.mkdir()
                report['modes'].append(run_one(qemu, dtb, reset, probe,
                                               mode_out, secure))
                negative_out = out / ('secure-negative' if secure else
                                      'nonsecure-negative')
                negative_out.mkdir()
                report['negative_modes'].append(run_negative(
                    qemu, dtb, reset, negative, negative_out, secure))
        report['passed'] = (all(mode['passed'] for mode in report['modes']) and
                            all(mode['passed'] for mode in report['negative_modes']))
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
    print(json.dumps({'passed': result['passed'],
                      'modes': result.get('modes'),
                      'negative_modes': result.get('negative_modes'),
                      'error': result.get('error')}, indent=2))
    sys.exit(0 if result['passed'] else 1)
