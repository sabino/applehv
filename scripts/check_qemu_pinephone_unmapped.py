#!/usr/bin/env python3
"""Check the PinePhone A64 physical hole against pflash and GIC controls."""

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


MARKER = 0x484f4c45
NEGATIVE = {
    'lower': (0x02000000, 'read'),
    'vic': (0x02a00000, 'write'),
    'edgeic': (0x02a02000, 'write'),
    'upper': (0x03fffffc, 'read'),
}


def source_for(mode):
    start = ('.global _start\n_start:\n'
             '    ldr x1, =0x40090000\n'
             f'    ldr w4, ={MARKER}\n'
             '    str w4, [x1]\n')
    if mode is None:
        return (start +
                '    ldr x0, =0x01fffffc\n    ldr w4, [x0]\n'
                '    str w4, [x1, #4]\n'
                '    ldr x0, =0x04000000\n    ldr w4, [x0]\n'
                '    str w4, [x1, #8]\n'
                '    ldr x0, =0x01c81004\n    ldr w4, [x0]\n'
                '    str w4, [x1, #12]\n'
                '    ldr w4, =0x444f4e45\n    str w4, [x1, #16]\n'
                '1:  b 1b\n')
    address, operation = NEGATIVE[mode]
    instruction = 'ldr w4, [x0]' if operation == 'read' else 'str w4, [x0]'
    return (start + f'    ldr x0, =0x{address:08x}\n'
            '    mov w4, #1\n' + f'    {instruction}\n'
            '    ldr w4, =0x41465452\n    str w4, [x1, #8]\n'
            '1:  b 1b\n')


def run_one(qemu, dtb, reset, probe, out, secure, mode, timeout=5):
    out.mkdir()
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
    count = 5 if mode is None else 3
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
                        if words[0] == MARKER and (mode is not None or
                                                   words[-1] == 0x444f4e45):
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('probe did not finish')
                        time.sleep(0.01)
                    if mode is not None:
                        time.sleep(0.03)
                    registers = (qmp(sock, reader, 'human-monitor-command',
                                     {'command-line': 'info registers'})
                                 if mode is not None else '')
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    log = log_path.read_text()
    if mode is None:
        passed = (words[0] == MARKER and words[-1] == 0x444f4e45 and
                  words[3] != 0xffffffff and process.returncode == 0)
    else:
        address, operation = NEGATIVE[mode]
        passed = (words == (MARKER, 0, 0) and
                  f'unmapped A64 physical {operation} 0x{address:x}' in log and
                  'PC=0000000000000200' in registers and
                  process.returncode == 0)
    return {'secure': secure, 'mode': mode or 'control', 'words': words,
            'passed': passed, 'exit_code': process.returncode,
            'logged_failure': 'unmapped A64 physical' in log}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest()}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-unmapped-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            binaries = {}
            for mode in (None, *NEGATIVE):
                binary = temporary / f'{mode or "control"}.bin'
                compile_binary(source_for(mode), 0x40080000, binary,
                               clang, objcopy)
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
