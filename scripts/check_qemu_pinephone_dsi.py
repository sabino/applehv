#!/usr/bin/env python3
"""Probe the exercised A64 DSI register slice without a panel backend."""

import argparse
import hashlib
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary, qmp
from check_qemu_pinephone_rsb import parse_words


GATE = """
    ldr x2, =0x01c20000
    ldr w5, [x2, #0x60]
    orr w5, w5, #2
    str w5, [x2, #0x60]
    ldr w5, [x2, #0x2c0]
    orr w5, w5, #2
    str w5, [x2, #0x2c0]
"""

PROBE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01ca0000
    ldr x1, =0x40090000
""" + GATE + """
    ldr w4, [x0]
    str w4, [x1], #4
    ldr w4, [x0, #0x10]
    str w4, [x1], #4
    mov w4, #1
    str w4, [x0]
    ldr w4, [x0]
    str w4, [x1], #4
    ldr w4, =0x30000
    str w4, [x0, #0x10]
    ldr w4, [x0, #0x10]
    str w4, [x1], #4
    mov w4, #10
    str w4, [x0, #0x60]
    ldr w4, [x0, #0x60]
    str w4, [x1], #4
    mov w4, #0x1f
    str w4, [x0, #0x20]
    ldr w4, [x0, #0x20]
    str w4, [x1], #4
    ldr w4, =0x560001
    str w4, [x0, #0x4c]
    ldr w4, [x0, #0x4c]
    str w4, [x1], #4
    mov w4, #0x5bc7
    str w4, [x0, #0x14]
    ldr w4, [x0, #0x14]
    str w4, [x1], #4
    ldr w4, =0x10000007
    str w4, [x0, #0x7c]
    ldr w4, [x0, #0x7c]
    str w4, [x1], #4
    ldr w4, =0x1308703e
    str w4, [x0, #0x90]
    ldr w4, [x0, #0x90]
    str w4, [x1], #4
    ldr w4, =0x30001
    str w4, [x0, #0x10]
    ldr w4, [x0, #0x10]
    str w4, [x1], #4
    ldr w4, =0x06000200
    str w4, [x0, #0x200]
    ldr w4, [x0, #0x200]
    str w4, [x1], #4
    ldr w4, =0xabcdef12
    str w4, [x0, #0x300]
    ldr w4, [x0, #0x300]
    str w4, [x1], #4
    mov w4, #3
    str w4, [x0, #0x200]
    ldr w4, [x0, #0x200]
    str w4, [x1], #4
    ldr w4, =0x44495349
    str w4, [x1]
1:  b 1b
"""

NEGATIVE = {
    'read': ('ldr w4, [x0, #8]', 'read +0x8'),
    'write': ('str w4, [x0, #8]', 'write +0x8'),
    'reserved': ('mov w4, #2\n    str w4, [x0]', 'write +0x0'),
    'gated': ('mov w4, #1\n    str w4, [x0]', 'write +0x0'),
}
MARKERS = {'read': 0x42454652, 'write': 0x42454657,
           'reserved': 0x42454642, 'gated': 0x42454647}
EXPECTED = (0, 0, 1, 0x30000, 10, 0x1f, 0x560001, 0x5bc7,
            0x10000007, 0x1308703e, 0x30001, 0,
            0xabcdef12, 3, 0x44495349)


def negative_source(mode):
    operation, _ = NEGATIVE[mode]
    marker = MARKERS[mode]
    return ('.global _start\n_start:\n'
            '    ldr x0, =0x01ca0000\n'
            '    ldr x1, =0x40090000\n' +
            ('' if mode == 'gated' else GATE) +
            f'    ldr w4, ={marker}\n    str w4, [x1]\n' +
            '    mov w4, #1\n' +
            f'    {operation}\n' +
            '    ldr w4, =0x41465452\n    str w4, [x1, #8]\n1:  b 1b\n')


def run_one(qemu, dtb, reset, probe, out, secure, negative=None, timeout=5):
    out.mkdir()
    qmp_path, log_path = out / 'qmp', out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null',
               '-serial', 'null', '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-bios', str(reset), '-dtb', str(dtb),
               '-device', f'loader,file={probe},addr=0x40080000,force-raw=on',
               '-d', 'guest_errors', '-D', str(log_path),
               '-qmp', f'unix:{qmp_path},server=on,wait=off']
    marker = MARKERS[negative] if negative else EXPECTED[-1]
    count = 3 if negative else len(EXPECTED)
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
                            raise RuntimeError('DSI probe did not finish')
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
    passed = (words == ((marker, 0, 0) if negative else EXPECTED)
              and (not negative or
                   (f'unsupported or gated DSI {NEGATIVE[negative][1]}' in log
                    and 'PC=0000000000000200' in registers))
              and process.returncode == 0)
    return {'secure': secure, 'negative': negative, 'words': words,
            'passed': passed, 'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'dsi_packet_transmission': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-dsi-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            sources = {None: PROBE_SOURCE}
            sources.update({name: negative_source(name) for name in NEGATIVE})
            binaries = {}
            for name, source in sources.items():
                binary = temporary / f'{name or "probe"}.bin'
                compile_binary(source, 0x40080000, binary, clang, objcopy)
                binaries[name] = binary
            report['modes'] = [run_one(qemu, dtb, reset, binaries[name],
                                       out / (('secure' if secure else 'nonsecure') +
                                              (f'-negative-{name}' if name else '')),
                                       secure, name)
                               for secure in (False, True) for name in sources]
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
