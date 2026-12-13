#!/usr/bin/env python3
"""Guest-check the bounded PinePhone DSI DCS transmit event, not a panel."""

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

BEFORE = 0x42454652
AFTER = 0x41465452
DONE = 0x44534954

SETUP = '''    ldr x0, =0x01ca0000
    ldr x2, =0x01c20000
    ldr w4, [x2, #0x60]
    orr w4, w4, #2
    str w4, [x2, #0x60]
    ldr w4, [x2, #0x2c0]
    orr w4, w4, #2
    str w4, [x2, #0x2c0]
    ldr w4, =0x8203
    str w4, [x2, #0x168]
    ldr x3, =0x01ca1000
    mov w4, #0x31
    str w4, [x3]
    ldr w4, =0xff040000
    str w4, [x3, #0x58]
    mov w4, #1
    str w4, [x0]
    ldr w4, =0x30000
    str w4, [x0, #0x10]
    mov w4, #0x1f
    str w4, [x0, #0x20]
    ldr w4, =0x30100001
    str w4, [x0, #0x30]
    ldr w4, =0x000f0004
    str w4, [x0, #0x48]
    mov w4, #9
    str w4, [x0, #0x200]
    ldr w4, =0x2c000439
    str w4, [x0, #0x300]
    ldr w4, =0x8312f1b9
    str w4, [x0, #0x304]
    ldr w4, =0x00005d84
    str w4, [x0, #0x308]
'''


def source(mode):
    setup = SETUP
    if mode == 'control-short':
        setup = setup.replace('mov w4, #9\n    str w4, [x0, #0x200]',
                              'mov w4, #3\n    str w4, [x0, #0x200]')
        setup = setup.replace('0x2c000439', '0x36001105')
    if mode == 'bad-ecc':
        setup = setup.replace('0x2c000439', '0x2d000439')
    if mode == 'bad-crc':
        setup = setup.replace('0x00005d84', '0x00005d85')
    if mode == 'no-dphy':
        setup = setup.replace('mov w4, #0x31\n    str w4, [x3]',
                              'mov w4, #0\n    str w4, [x3]')
    if mode == 'wrong-chain':
        setup = setup.replace('0x000f0004', '0x000f0005')
    if mode in ('bad-ecc', 'bad-crc', 'no-dphy', 'status-write'):
        suffix = '''    ldr w4, =0x30001
    str w4, [x0, #0x10]
    ldr w4, ={after:#x}
    str w4, [x1, #8]
1:  b 1b
'''.format(after=AFTER)
        if mode == 'status-write':
            suffix = suffix.replace('ldr w4, =0x30001\n    str w4, [x0, #0x10]',
                                    'mov w4, #0x100\n    str w4, [x0, #0x200]')
    else:
        suffix = '''    ldr w4, =0x30001
    str w4, [x0, #0x10]
    ldr w4, [x0, #0x200]
    str w4, [x1, #16]
    ldr w4, [x0, #0x10]
    str w4, [x1, #20]
'''
        if mode == 'abort':
            suffix += '''    ldr w4, =0x30000
    str w4, [x0, #0x10]
'''
        if mode == 'clock-change':
            suffix += '''    ldr w4, [x2, #0x60]
    bic w4, w4, #2
    str w4, [x2, #0x60]
    orr w4, w4, #2
    str w4, [x2, #0x60]
'''
        suffix += '''    ldr x6, =2000000
2:  subs x6, x6, #1
    b.ne 2b
    ldr w4, [x0, #0x10]
    str w4, [x1, #4]
    ldr w4, [x0, #0x200]
    str w4, [x1, #8]
    ldr w4, ={done:#x}
    str w4, [x1, #12]
1:  b 1b
'''.format(done=DONE)
    return ('.global _start\n_start:\n'
            '    ldr x1, =0x40090000\n'
            f'    ldr w4, ={BEFORE:#x}\n'
            '    str w4, [x1]\n' + setup + suffix)


def run_one(qemu, dtb, reset, probe, out, secure, mode, timeout=5):
    out.mkdir()
    socket_path = out / 'qmp'
    log_path = out / 'qemu.log'
    command = [str(qemu), '-M',
               f'applehv-pinephone-contract,virtualization=on,secure={"on" if secure else "off"},gic-version=2',
               '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-icount', 'shift=0,align=off,sleep=off',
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
                    raise RuntimeError('DSI TX QMP socket did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(socket_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')
                    while True:
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': 'xp /6wx 0x40090000'})
                        words = parse_words(response, 6)
                        if words[0] == BEFORE and (words[3] == DONE or
                                                  mode in ('bad-ecc', 'bad-crc',
                                                           'no-dphy', 'status-write')):
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('DSI TX probe did not reach marker')
                        time.sleep(0.01)
                    registers = ''
                    if mode in ('bad-ecc', 'bad-crc', 'no-dphy', 'status-write'):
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
    if mode in ('control', 'control-short'):
        expected = (BEFORE, 0x30000,
                    0x203 if mode == 'control-short' else 0x209,
                    DONE,
                    0x103 if mode == 'control-short' else 0x109,
                    0x30001)
        passed = words == expected and 'invalid or unready DSI' not in log
    elif mode in ('bad-ecc', 'bad-crc', 'no-dphy', 'status-write'):
        reason = ('unsupported or gated DSI write +0x200' if
                  mode == 'status-write' else
                  'invalid or unready DSI LP packet start')
        passed = (words[0] == BEFORE and words[2] == 0 and
                  reason in log and
                  'PC=0000000000000200' in registers)
    elif mode == 'wrong-chain':
        passed = words[:4] == (BEFORE, 0x30001, 9, DONE)
    elif mode == 'abort':
        passed = words[:4] == (BEFORE, 0x30000, 9, DONE)
    else:
        passed = words[:4] == (BEFORE, 0x30001, 9, DONE)
    return {'secure': secure, 'mode': mode, 'words': words,
            'passed': passed, 'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'panel_response_modeled': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-dsi-tx-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            modes = ('control', 'control-short', 'bad-ecc', 'bad-crc', 'no-dphy',
                     'status-write', 'wrong-chain', 'abort', 'clock-change')
            binaries = {}
            for mode in modes:
                binary = temporary / f'{mode}.bin'
                compile_binary(source(mode), 0x40080000,
                               binary, clang, objcopy)
                binaries[mode] = binary
            report['modes'] = [run_one(qemu, dtb, reset, binaries[mode],
                                       out / (('secure' if secure else 'nonsecure') +
                                              '-' + mode), secure, mode)
                               for secure in (False, True) for mode in modes]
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
