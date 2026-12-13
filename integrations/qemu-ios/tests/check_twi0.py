#!/usr/bin/env python3
"""Guest-check the bounded A64 TWI0 empty-bus register model."""

import argparse
import hashlib
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'scripts'))
from check_qemu_pinephone_de_pll import RESET_SOURCE, compile_binary, qmp  # noqa: E402
from check_qemu_pinephone_rsb import parse_words  # noqa: E402

TWI = 0x01c2ac00
PIO = 0x01c20800
CCU = 0x01c20000
DONE = 0x5457494f
BEFORE = 0x42454652
AFTER = 0x41465452
EXPECTED = (0xf8, 0x08, 0x48, 0x20, 0xba, 0xf8, 0x48, DONE)

SETUP = f'''    ldr x0, ={TWI:#x}
    ldr x2, ={CCU:#x}
    ldr w4, [x2, #0x6c]
    orr w4, w4, #1
    str w4, [x2, #0x6c]
    ldr w4, [x2, #0x2d8]
    orr w4, w4, #1
    str w4, [x2, #0x2d8]
'''
PINS = f'''    ldr x2, ={PIO:#x}
    ldr w4, [x2, #0xfc]
    bic w4, w4, #0xff
    mov w5, #0x22
    orr w4, w4, w5
    str w4, [x2, #0xfc]
'''

CONTROL = f'''.global _start
_start:
{SETUP}{PINS}
    ldr x1, =0x40090000
    ldr w4, [x0, #0x10]
    str w4, [x1, #0]
    mov w4, #0x33
    str w4, [x0, #0x14]
    mov w4, #0x40
    str w4, [x0, #0x0c]
    mov w4, #0x60
    str w4, [x0, #0x0c]
    ldr w4, [x0, #0x10]
    str w4, [x1, #4]
    ldr w4, [x0, #0x0c]
    str w4, [x1, #8]
    mov w4, #0xba
    str w4, [x0, #8]
    mov w4, #0x48
    str w4, [x0, #0x0c]
    ldr w4, [x0, #0x10]
    str w4, [x1, #12]
    ldr w4, [x0, #8]
    str w4, [x1, #16]
    mov w4, #0x50
    str w4, [x0, #0x0c]
    ldr w4, [x0, #0x10]
    str w4, [x1, #20]
    mov w4, #0x60
    str w4, [x0, #0x0c]
    mov w4, #0xbb
    str w4, [x0, #8]
    mov w4, #0x48
    str w4, [x0, #0x0c]
    ldr w4, [x0, #0x10]
    str w4, [x1, #24]
    mov w4, #0x50
    str w4, [x0, #0x0c]
    ldr w4, ={DONE:#x}
    str w4, [x1, #28]
1:  b 1b
'''

NEGATIVE = {
    'gated': ('', 'ldr w4, [x0, #0x10]', 'read +0x10'),
    'no-pin-mux': (SETUP,
                   'mov w4, #0x60\n    str w4, [x0, #0x0c]',
                   'write +0xc'),
    'unknown-read': (SETUP + PINS, 'ldr w4, [x0, #0x24]',
                     'read +0x24'),
    'unknown-write': (SETUP + PINS,
                      'mov w4, #1\n    str w4, [x0, #0x24]',
                      'write +0x24'),
    'irq-mode': (SETUP + PINS,
                 'mov w4, #0xc0\n    str w4, [x0, #0x0c]',
                 'write +0xc'),
    'data-without-start': (SETUP + PINS,
                           'mov w4, #0xba\n    str w4, [x0, #8]',
                           'write +0x8'),
    'stop-without-start': (SETUP + PINS,
                           'mov w4, #0x50\n    str w4, [x0, #0x0c]',
                           'write +0xc'),
    'status-write': (SETUP + PINS,
                     'mov w4, #0x18\n    str w4, [x0, #0x10]',
                     'write +0x10'),
}


def negative_source(mode):
    setup, operation, _ = NEGATIVE[mode]
    return ('.global _start\n_start:\n'
            f'    ldr x0, ={TWI:#x}\n'
            '    ldr x1, =0x40090000\n'
            f'    ldr w4, ={BEFORE:#x}\n'
            '    str w4, [x1]\n' + setup +
            f'    {operation}\n' +
            f'    ldr w4, ={AFTER:#x}\n'
            '    str w4, [x1, #8]\n'
            '1:  b 1b\n')


def run_one(qemu, dtb, reset, probe, out, secure, mode, timeout=5):
    out.mkdir()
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
                    raise RuntimeError('TWI0 QMP socket did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(socket_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')

                    def words_now():
                        count = len(EXPECTED) if mode is None else 3
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': f'xp /{count}wx 0x40090000'})
                        return parse_words(response, count)

                    while True:
                        words = words_now()
                        if (mode is None and words[-1] == DONE) or \
                           (mode is not None and words[0] == BEFORE):
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('TWI0 guest probe did not reach marker')
                        time.sleep(0.01)
                    registers = ''
                    if mode is not None:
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
        passed = words == EXPECTED and 'TWI0' not in log
    else:
        passed = (words == (BEFORE, 0, 0) and
                  f'unsupported or gated TWI0 {NEGATIVE[mode][2]}' in log and
                  'PC=0000000000000200' in registers)
    return {'secure': secure, 'mode': mode or 'control', 'words': words,
            'passed': passed, 'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'no_goodix_target': True, 'twi0_irq_mode_supported': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-twi0-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            binaries = {}
            for mode in (None, *NEGATIVE):
                binary = temporary / f'{mode or "control"}.bin'
                compile_binary(CONTROL if mode is None else
                               negative_source(mode), 0x40080000,
                               binary, clang, objcopy)
                binaries[mode] = binary
            report['modes'] = [run_one(qemu, dtb, reset, binaries[mode],
                                       out / (('secure' if secure else 'nonsecure') +
                                              '-' + (mode or 'control')),
                                       secure, mode)
                               for secure in (False, True)
                               for mode in binaries]
        report['passed'] = all(m['passed'] for m in report['modes'])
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
