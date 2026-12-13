#!/usr/bin/env python3
"""Exercise the A64 PLL_DE register from both QEMU security views.

This is a narrow CCU test. It makes no panel, DSI, TCON, or fb_register claim.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time


RESET_SOURCE = """
.global _start
_start:
    ldr x0, =0x40080000
    br x0
"""

PROBE_SOURCE = """
.global _start
_start:
    ldr x0, =0x01c20048
    ldr x1, =0x40090000
    ldr w2, [x0]
    str w2, [x1, #0]
    ldr w2, =0x81001701
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #4]
    ldr w3, =2000000
1:  subs w3, w3, #1
    b.ne 1b
    ldr w2, [x0]
    str w2, [x1, #8]
    ldr w2, =0x11001701
    str w2, [x0]
    ldr w2, [x0]
    str w2, [x1, #12]
    ldr w2, =0x8100000f
    str w2, [x0]
    ldr w3, =2000000
2:  subs w3, w3, #1
    b.ne 2b
    ldr w2, [x0]
    str w2, [x1, #16]
    ldr w2, =0x504c4c44
    str w2, [x1, #20]
3:  b 3b
"""

EXPECTED = (0x03006207, 0x81001701, 0x91001701,
            0x01001701, 0x8100000f, 0x504c4c44)


def compile_binary(source, address, output, clang, objcopy):
    assembly = output.with_suffix('.S')
    executable = output.with_suffix('.elf')
    assembly.write_text(source)
    subprocess.run([clang, '--target=aarch64-none-elf', '-fuse-ld=lld',
                    '-nostdlib', f'-Wl,-Ttext=0x{address:x}',
                    '-Wl,--image-base=0',
                    '-o', str(executable), str(assembly)], check=True,
                   capture_output=True, text=True)
    subprocess.run([objcopy, '-O', 'binary', str(executable), str(output)],
                   check=True, capture_output=True, text=True)


def parse_words(response):
    words = re.findall(r'0x[0-9a-fA-F]{8}\b', response)
    if len(words) != 6:
        raise ValueError(f'expected six probe words, got {len(words)}')
    return tuple(int(word, 16) for word in words)


def qmp(sock, reader, command, arguments=None):
    message = {'execute': command}
    if arguments is not None:
        message['arguments'] = arguments
    sock.sendall((json.dumps(message) + '\n').encode())
    while True:
        response = json.loads(reader.readline())
        if 'error' in response:
            raise RuntimeError(str(response['error']))
        if 'return' in response:
            return response['return']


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
                                   {'command-line': 'xp /6wx 0x40090000'})
                        values = parse_words(text)
                        if values[-1] == EXPECTED[-1]:
                            break
                        if process.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('guest probe did not finish')
                        time.sleep(0.01)
                    qmp(sock, reader, 'quit')
            process.wait(timeout=timeout)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    return {'secure': secure, 'command': command, 'words': values,
            'passed': values == EXPECTED and process.returncode == 0,
            'exit_code': process.returncode}


def run(qemu, dtb, out, clang='clang', objcopy='llvm-objcopy'):
    qemu = Path(qemu).resolve(strict=True)
    dtb = Path(dtb).resolve(strict=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'qemu_sha256': hashlib.sha256(qemu.read_bytes()).hexdigest(),
              'dtb_sha256': hashlib.sha256(dtb.read_bytes()).hexdigest(),
              'complete_pinephone_display': False}
    try:
        with tempfile.TemporaryDirectory(prefix='ahv-de-pll-') as temporary:
            temporary = Path(temporary)
            reset = temporary / 'reset.bin'
            probe = temporary / 'probe.bin'
            compile_binary(RESET_SOURCE, 0, reset, clang, objcopy)
            compile_binary(PROBE_SOURCE, 0x40080000, probe, clang, objcopy)
            report['reset_sha256'] = hashlib.sha256(reset.read_bytes()).hexdigest()
            report['probe_sha256'] = hashlib.sha256(probe.read_bytes()).hexdigest()
            report['modes'] = []
            for secure in (False, True):
                mode_out = out / ('secure' if secure else 'nonsecure')
                mode_out.mkdir()
                report['modes'].append(run_one(qemu, dtb, reset, probe, mode_out,
                                               secure))
        report['passed'] = all(mode['passed'] for mode in report['modes'])
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        report['error'] = str(error)
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--dtb', type=Path, required=True,
                        help='reviewed PinePhone DTB used by the contract machine')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.qemu, args.dtb, args.out)
    print(json.dumps({'passed': result['passed'],
                      'modes': result.get('modes'),
                      'error': result.get('error')}, indent=2))
    sys.exit(0 if result['passed'] else 1)
