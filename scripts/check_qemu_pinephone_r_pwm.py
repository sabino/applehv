#!/usr/bin/env python3
"""Bounded A64 R_PWM channel-zero register probe in both security views."""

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
    ldr x0, =0x01f03800
    ldr x1, =0x40090000
    ldr w2, [x0]
    str w2, [x1]
    ldr w2, [x0, #4]
    str w2, [x1, #4]
    ldr w2, =0x04af0437
    str w2, [x0, #4]
    ldr w2, =0x1000005f
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #8]
    ldr w2, [x0, #4]
    str w2, [x1, #12]
    mov w2, #0
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #16]
    ldr w2, =0x504d5752
    str w2, [x1, #20]
1:  b 1b
"""

NEGATIVE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f03800
    ldr x1, =0x40090000
    ldr w2, =0x42454652
    str w2, [x1]
    ldr w2, [x0, #8]
    str w2, [x1, #4]
    ldr w2, =0x41465452
    str w2, [x1, #8]
1:  b 1b
"""

NEGATIVE_WRITE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f03800
    ldr x1, =0x40090000
    ldr w2, =0x42454657
    str w2, [x1]
    str w2, [x0, #8]
    ldr w2, =0x41465457
    str w2, [x1, #8]
1:  b 1b
"""

EXPECTED = (0, 0, 0x5f, 0x04af0437, 0, 0x504d5752)


def parse_words(response, count):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != count:
        raise ValueError(f'expected {count} words, got {len(words)}')
    return tuple(int(word, 16) for word in words)


def run_one(qemu, dtb, reset, probe, out, secure, negative=None, timeout=5):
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
    count = 3 if negative else len(EXPECTED)
    marker = (0x42454657 if negative == 'write' else 0x42454652) \
        if negative else EXPECTED[-1]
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
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': f'xp /{count}wx 0x40090000'})
                        words = parse_words(response, count)
                        if words[0 if negative else -1] == marker:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('R_PWM probe did not finish')
                        time.sleep(0.01)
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
    passed = (words == ((marker, 0, 0) if negative else EXPECTED)
              and (not negative or (f'unsupported R_PWM {negative} +0x8' in log and
                                    'PC=0000000000000200' in registers)))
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
              'complete_r_pwm_emulation': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-r-pwm-') as temporary:
            temporary = Path(temporary)
            reset, probe, negative, negative_write = (temporary / name for name in
                ('reset.bin', 'probe.bin', 'negative.bin', 'negative-write.bin'))
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            compile_binary(PROBE_SOURCE, 0x40080000, probe, clang, objcopy)
            compile_binary(NEGATIVE_SOURCE, 0x40080000, negative, clang, objcopy)
            compile_binary(NEGATIVE_WRITE_SOURCE, 0x40080000, negative_write,
                           clang, objcopy)
            report['modes'] = []
            for secure in (False, True):
                for is_negative, binary in ((None, probe), ('read', negative),
                                            ('write', negative_write)):
                    mode_out = out / (('secure' if secure else 'nonsecure') +
                                      (f'-negative-{is_negative}' if is_negative else ''))
                    mode_out.mkdir()
                    report['modes'].append(run_one(qemu, dtb, reset, binary,
                                                   mode_out, secure, is_negative))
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
