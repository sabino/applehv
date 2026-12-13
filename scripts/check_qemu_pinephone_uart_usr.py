#!/usr/bin/env python3
"""Guest check of the A64 UART0 status extension on the partial QEMU board."""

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
    ldr x0, =0x01c28000
    ldr x1, =0x40090000
    ldr w2, [x0, #0x7c]
    str w2, [x1, #0]
    mov w2, #-1
    str w2, [x0, #0x7c]
    ldr w2, [x0, #0x7c]
    str w2, [x1, #4]
    ldr w2, [x0, #0x14]
    str w2, [x1, #8]
    mov w2, #'U'
    str w2, [x0]
    ldr w2, [x0, #0x7c]
    str w2, [x1, #12]
    ldr w2, [x0, #0x14]
    str w2, [x1, #16]
    ldr w2, =0x55535230
    str w2, [x1, #20]
1:  b 1b
"""

MARKER = 0x55535230


def parse_words(response):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != 6:
        raise ValueError(f'expected six UART probe words, got {len(words)}')
    return tuple(int(word, 16) for word in words)


def validate(words, serial):
    if len(words) != 6:
        return False
    before, after_write, lsr_before, after_tx, lsr_after, marker = words
    return (before == after_write == after_tx == 0x6 and
            lsr_before & 0x60 == 0x60 and
            lsr_after & 0x60 == 0x60 and
            marker == MARKER and serial == b'U')


def run_one(qemu, dtb, reset, probe, out, secure, timeout=5):
    socket_path = out / 'qmp'
    serial_path = out / 'uart0.txt'
    serials = ['-serial', 'null']
    if secure:
        serials += ['-serial', 'null']
    serials += ['-serial', f'file:{serial_path}']
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', *serials, '-monitor', 'none', '-nic', 'none',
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
                                   {'command-line': 'xp /6wx 0x40090000'})
                        words = parse_words(text)
                        if words[-1] == MARKER:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('UART probe did not finish')
                        time.sleep(0.01)
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    serial = serial_path.read_bytes()
    return {'secure': secure, 'command': command, 'words': words,
            'serial': serial.decode('ascii', errors='replace'),
            'passed': validate(words, serial) and process.returncode == 0,
            'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'complete_uart_emulation': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-uart-usr-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            probe = temporary / 'probe.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            compile_binary(PROBE_SOURCE, 0x40080000, probe, clang, objcopy)
            report['probe_sha256'] = hashlib.sha256(probe.read_bytes()).hexdigest()
            report['modes'] = []
            for secure in (False, True):
                mode_out = out / ('secure' if secure else 'nonsecure')
                mode_out.mkdir()
                report['modes'].append(run_one(qemu, dtb, reset, probe,
                                               mode_out, secure))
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
