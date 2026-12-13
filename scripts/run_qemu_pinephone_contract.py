#!/usr/bin/env python3
"""Run an original AArch64 Image on the partial PinePhone QEMU contract machine."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def serial_valid(value):
    lines = value.splitlines()
    return (lines.count('APPLEHV_ARM64_BOOT_PROBE v1') == 1 and
            lines.count('BOARD=PINEPHONE') == 1 and
            len([line for line in lines if line.startswith('BOARD=')]) == 1 and
            lines.count('BOOT_PROBE_PASS') == 1 and
            lines.count('CURRENT_EL=0x0000000000000008') == 1 and
            len([line for line in lines if line.startswith('CURRENT_EL=')]) == 1 and
            len([line for line in lines if line.startswith('MIDR=')]) == 1 and
            len([line for line in lines if line.startswith('MPIDR=')]) == 1 and
            len([line for line in lines if line.startswith('FDT=')]) == 1)


def run(qemu, image, dtb, out, timeout=10):
    qemu, image, dtb = (path.resolve(strict=True) for path in (qemu, image, dtb))
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    qmp_dir = Path(tempfile.mkdtemp(prefix='ahv-contract-qmp-'))
    qmp_path = qmp_dir / 'qmp'
    argv = [str(qemu), '-M', 'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
            '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
            '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
            '-monitor', 'none', '-nic', 'none', '-no-reboot', '-kernel', str(image),
            '-dtb', str(dtb), '-qmp', f'unix:{qmp_path},server=on,wait=off']
    report = {'schema_version': 1, 'passed': False, 'cpu_executed': False,
              'complete_pinephone_machine': False, 'apple_executed': False,
              'qemu_sha256': digest(qemu), 'image_sha256': digest(image),
              'dtb_sha256': digest(dtb), 'command': argv}
    try:
        with (out / 'stdout.txt').open('wb') as stdout, (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + timeout
                while not qmp_path.exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError('QMP did not open: ' + (out / 'stderr.txt').read_text())
                    time.sleep(.02)
                with socket.socket(socket.AF_UNIX) as monitor:
                    monitor.settimeout(5)
                    monitor.connect(str(qmp_path))
                    with monitor.makefile('rb') as replies:
                        json.loads(replies.readline())

                        def qmp(name, arguments=None):
                            request = {'execute': name}
                            if arguments is not None:
                                request['arguments'] = arguments
                            monitor.sendall((json.dumps(request) + '\n').encode())
                            while True:
                                response = json.loads(replies.readline())
                                if 'error' in response:
                                    raise RuntimeError(response['error'])
                                if 'return' in response:
                                    return response['return']

                        qmp('qmp_capabilities')
                        while 'BOOT_PROBE_PASS' not in ((out / 'uart0.txt').read_text()
                                                         if (out / 'uart0.txt').exists() else ''):
                            if process.poll() is not None or time.monotonic() > deadline:
                                raise RuntimeError('Probe did not complete: ' +
                                                   (out / 'stderr.txt').read_text())
                            time.sleep(.05)
                        report['blue_led'] = qmp('qom-get', {'path': '/machine',
                                                            'property': 'blue-led'})
                        report['green_led'] = qmp('qom-get', {'path': '/machine',
                                                             'property': 'green-led'})
                        qmp('quit')
                process.wait(timeout=5)
                report['exit_code'] = process.returncode
                report['serial'] = (out / 'uart0.txt').read_text()
                report['cpu_executed'] = serial_valid(report['serial'])
                report['passed'] = (report['cpu_executed'] and report['blue_led'] and
                                    not report['green_led'] and process.returncode == 0)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait()
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
        shutil.rmtree(qmp_dir)
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--image', type=Path, required=True)
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.qemu, args.image, args.dtb, args.out)
    print(json.dumps({key: value for key, value in result.items() if key != 'command'},
                     indent=2))
    sys.exit(0 if result['passed'] else 1)
