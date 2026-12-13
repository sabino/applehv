#!/usr/bin/env python3
"""Probe exercised A64 TCON0 words and fail-closed unknown FIFO behavior."""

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
    ldr x0, =0x01c0c000
    ldr x1, =0x40090000
    ldr w2, [x0]
    str w2, [x1]
    ldr w2, [x0, #4]
    str w2, [x1, #4]
    ldr w2, [x0, #8]
    str w2, [x1, #8]
    ldr w2, [x0, #0x8c]
    str w2, [x1, #12]
    mov w2, #-1
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #16]
    mov w2, #-1
    str w2, [x0, #8]
    ldr w2, [x0, #8]
    str w2, [x1, #20]
    mov w2, #-1
    str w2, [x0, #0x8c]
    ldr w2, [x0, #0x8c]
    str w2, [x1, #24]
    mov w2, #0
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #28]
    mov w2, #-1
    str w2, [x0, #0xf4]
    ldr w2, [x0, #0xf4]
    str w2, [x1, #32]
    mov w2, #8
    str w2, [x0, #0xf8]
    ldr w2, =0x80000006
    str w2, [x0, #0x44]
    ldr w2, [x0, #0x44]
    str w2, [x1, #36]
    ldr w2, =0x81000000
    str w2, [x0, #0x40]
    ldr w2, [x0, #0x40]
    str w2, [x1, #40]
    ldr w2, =0x02cf059f
    str w2, [x0, #0x48]
    ldr w2, [x0, #0x48]
    str w2, [x1, #44]
    ldr w2, =0x10010005
    str w2, [x0, #0x60]
    ldr w2, [x0, #0x60]
    str w2, [x1, #48]
    ldr w2, =0x002f02cf
    str w2, [x0, #0x160]
    ldr w2, [x0, #0x160]
    str w2, [x1, #52]
    ldr w2, =0xffff059f
    str w2, [x0, #0x164]
    ldr w2, [x0, #0x164]
    str w2, [x1, #56]
    ldr w2, =0x1bc2000a
    str w2, [x0, #0x168]
    ldr w2, [x0, #0x168]
    str w2, [x1, #60]
    ldr w2, =0x0bb80003
    str w2, [x0, #0x1f0]
    ldr w2, [x0, #0x1f0]
    str w2, [x1, #64]
    mov w2, #0x80000000
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #68]
    ldr w2, =0x304e4354
    str w2, [x1, #72]
1:  b 1b
"""

NEGATIVE_READ_SOURCE = """
.global _start
_start:
    ldr x0, =0x01c0c000
    ldr x1, =0x40090000
    ldr w2, =0x42454652
    str w2, [x1]
    ldr w2, [x0, #0xf8]
    str w2, [x1, #4]
    ldr w2, =0x41465452
    str w2, [x1, #8]
1:  b 1b
"""

NEGATIVE_WRITE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01c0c000
    ldr x1, =0x40090000
    ldr w2, =0x42454657
    str w2, [x1]
    mov w2, #9
    str w2, [x0, #0xf8]
    ldr w2, =0x41465457
    str w2, [x1, #8]
1:  b 1b
"""

NEGATIVE_F4_SOURCE = """
.global _start
_start:
    ldr x0, =0x01c0c000
    ldr x1, =0x40090000
    ldr w2, =0x42454634
    str w2, [x1]
    mov w2, #0
    str w2, [x0, #0xf4]
    ldr w2, =0x41465434
    str w2, [x1, #8]
1:  b 1b
"""

EXPECTED = (0, 0, 0, 0, 0xc0000001, 0x0fff0fff,
            0x0fffffff, 0, 0xffffffff, 0x80000006, 0x81000000,
            0x02cf059f, 0x10010005, 0x002f02cf, 0x0000059f,
            0x1bc2000a, 0x0bb80003, 0x80000000, 0x304e4354)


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
    marker = ({'write': 0x42454657, 'read': 0x42454652,
               'f4': 0x42454634}[negative]) \
        if negative else EXPECTED[-1]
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
                            raise RuntimeError('TCON0 probe did not finish')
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
    fault_marker = ('unsupported TCON0 write +0xf4' if negative == 'f4'
                    else f'unsupported TCON0 {negative} +0xf8')
    passed = (words == ((marker, 0, 0) if negative else EXPECTED)
              and (not negative or (fault_marker in log
                                    and 'PC=0000000000000200' in registers)))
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
              'complete_tcon0_emulation': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-tcon0-') as temporary:
            temporary = Path(temporary)
            reset, probe, negative_read, negative_write, negative_f4 = (
                temporary / name for name in ('reset.bin', 'probe.bin',
                    'negative-read.bin', 'negative-write.bin', 'negative-f4.bin'))
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            for source, target in ((PROBE_SOURCE, probe),
                                   (NEGATIVE_READ_SOURCE, negative_read),
                                   (NEGATIVE_WRITE_SOURCE, negative_write),
                                   (NEGATIVE_F4_SOURCE, negative_f4)):
                compile_binary(source, 0x40080000, target, clang, objcopy)
            report['modes'] = []
            for secure in (False, True):
                for negative, binary in ((None, probe), ('read', negative_read),
                                         ('write', negative_write),
                                         ('f4', negative_f4)):
                    mode_out = out / (('secure' if secure else 'nonsecure') +
                                      (f'-negative-{negative}' if negative else ''))
                    mode_out.mkdir()
                    report['modes'].append(run_one(qemu, dtb, reset, binary,
                                                   mode_out, secure, negative))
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
