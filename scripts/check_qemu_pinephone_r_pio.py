#!/usr/bin/env python3
"""Guest checks for the A64 R_PIO PL register slice and its APB0 gate."""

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
    ldr x0, =0x01f02c00
    ldr x1, =0x01f01400
    ldr x2, =0x40090000
    ldr w3, [x0, #4]
    str w3, [x2, #0]
    ldr w3, =0x00077277
    str w3, [x0, #4]
    ldr w3, [x0, #4]
    str w3, [x2, #4]
    ldr w3, [x0, #0x14]
    str w3, [x2, #8]
    ldr w3, [x0, #0x1c]
    str w3, [x2, #12]
    mov w3, #1
    str w3, [x1, #0x28]
    str w3, [x1, #0xb0]
    ldr w3, =0x00077277
    str w3, [x0, #4]
    ldr w3, [x0, #4]
    str w3, [x2, #16]
    mov w3, #0
    str w3, [x0, #0x1c]
    ldr w3, [x0, #0x1c]
    str w3, [x2, #20]
    mov w3, #0x400
    str w3, [x0, #0x10]
    ldr w3, [x0, #0x10]
    str w3, [x2, #24]
    ldr w3, [x0, #0x08]
    str w3, [x2, #28]
    ldr w3, [x0, #0x0c]
    str w3, [x2, #32]
    ldr w3, =0x50494f4c
    str w3, [x2, #36]
1:  b 1b
"""

NEGATIVE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01f02c00
    ldr x1, =0x40090000
    ldr w2, =0x42454652
    str w2, [x1]
    ldr w2, [x0, #0x24]
    str w2, [x1, #4]
    ldr w2, =0x41465452
    str w2, [x1, #8]
1:  b 1b
"""

EXPECTED = (0x00077777, 0x00077777, 0x01555555, 5,
            0x00077277, 0, 0x400, 0, 0, 0x50494f4c)


def parse_words(response, count):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != count:
        raise ValueError(f'expected {count} words, got {len(words)}')
    return tuple(int(word, 16) for word in words)


def run_one(qemu, dtb, reset, probe, out, secure, negative=False, timeout=5):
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
    marker = 0x42454652 if negative else EXPECTED[-1]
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
                                   {'command-line': f'xp /{count}wx 0x40090000'})
                        words = parse_words(text, count)
                        if words[0 if negative else -1] == marker:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('R_PIO probe did not finish')
                        time.sleep(0.01)
                    if negative:
                        time.sleep(0.03)
                        registers = qmp(sock, reader, 'human-monitor-command',
                                        {'command-line': 'info registers'})
                    else:
                        registers = ''
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    log = log_path.read_text()
    if negative:
        passed = (words == (0x42454652, 0, 0) and
                  'unsupported R_PIO read +0x24' in log and
                  'PC=0000000000000200' in registers)
    else:
        passed = words == EXPECTED
    return {'secure': secure, 'negative': negative, 'command': command,
            'words': words, 'registers': registers.splitlines()[0] if registers else '',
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
              'complete_r_pio_emulation': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-r-pio-') as temporary:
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
            for secure in (False, True):
                for is_negative, binary in ((False, probe), (True, negative)):
                    mode_out = out / (('secure' if secure else 'nonsecure') +
                                      ('-negative' if is_negative else ''))
                    mode_out.mkdir()
                    report['modes'].append(run_one(qemu, dtb, reset, binary,
                                                   mode_out, secure,
                                                   negative=is_negative))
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
    print(json.dumps({'passed': result['passed'],
                      'modes': result.get('modes'),
                      'error': result.get('error')}, indent=2))
    sys.exit(0 if result['passed'] else 1)
