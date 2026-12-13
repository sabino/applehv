#!/usr/bin/env python3
"""Guest-check the bounded A64 SRAM C CPU/DE2 ownership selector."""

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
DONE = 0x5352414d
CPU_OWNER = 0x01000000
SYSCTL = 0x01c00000
RAM_MARKERS = 0x40090000

CONTROL = f'''.global _start
_start:
    ldr x0, ={SYSCTL:#x}
    ldr x1, ={RAM_MARKERS:#x}
    ldr w4, ={BEFORE:#x}
    str w4, [x1]
    ldr w4, [x0, #4]
    str w4, [x1, #4]
    str wzr, [x0, #4]
    ldr w4, [x0, #4]
    str w4, [x1, #8]
    ldr w4, ={CPU_OWNER:#x}
    str w4, [x0, #4]
    ldr w4, [x0, #4]
    str w4, [x1, #12]
    ldr w4, ={DONE:#x}
    str w4, [x1, #16]
1:  b 1b
'''

NEGATIVE = {
    'unknown-read': 'ldr w4, [x0]',
    'unknown-write': 'str wzr, [x0, #8]',
    'unknown-bit31': 'ldr w4, =0x80000000\n    str w4, [x0, #4]',
    'byte-write': 'strb wzr, [x0, #4]',
    'wide-read': 'ldr x4, [x0, #4]',
}


def source(mode):
    if mode == 'control':
        return CONTROL
    return f'''.global _start
_start:
    ldr x0, ={SYSCTL:#x}
    ldr x1, ={RAM_MARKERS:#x}
    ldr w4, ={BEFORE:#x}
    str w4, [x1]
    ldr w4, [x0, #4]
    str w4, [x1, #4]
    {NEGATIVE[mode]}
    ldr w4, ={DONE:#x}
    str w4, [x1, #16]
1:  b 1b
'''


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
                    raise RuntimeError('SRAM control QMP socket did not open')
                time.sleep(0.01)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(timeout)
                sock.connect(str(socket_path))
                with sock.makefile('r') as reader:
                    json.loads(reader.readline())
                    qmp(sock, reader, 'qmp_capabilities')
                    while True:
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': f'xp /5wx {RAM_MARKERS:#x}'})
                        words = parse_words(response, 5)
                        if words[0] == BEFORE and (mode != 'control' or
                                                   words[4] == DONE):
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('SRAM control probe did not reach marker')
                        time.sleep(0.01)
                    registers = ''
                    if mode != 'control':
                        time.sleep(0.03)
                        response = qmp(sock, reader, 'human-monitor-command',
                                       {'command-line': f'xp /5wx {RAM_MARKERS:#x}'})
                        words = parse_words(response, 5)
                        registers = qmp(sock, reader, 'human-monitor-command',
                                        {'command-line': 'info registers'})
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    log = log_path.read_text()
    if mode == 'control':
        passed = (words == (BEFORE, CPU_OWNER, 0, CPU_OWNER, DONE)
                  and 'unsupported SYSCTL' not in log)
    else:
        expected_kind = 'read' if mode.endswith('read') else 'write'
        passed = (words[:2] == (BEFORE, CPU_OWNER) and words[4] == 0 and
                  f'unsupported SYSCTL {expected_kind}' in log and
                  'PC=0000000000000200' in registers)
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
              'sram_memory_remapping_modeled': False,
              'de_scanout_modeled': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-sram-ctrl-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            binaries = {}
            for mode in ('control', *NEGATIVE):
                binary = temporary / f'{mode}.bin'
                compile_binary(source(mode), 0x40080000,
                               binary, clang, objcopy)
                binaries[mode] = binary
            report['modes'] = [run_one(qemu, dtb, reset, binaries[mode],
                                       out / (('secure' if secure else 'nonsecure') +
                                              '-' + mode), secure, mode)
                               for secure in (False, True) for mode in binaries]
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
