#!/usr/bin/env python3
"""Optional QEMU integration check using only synthetic inputs and a paused CPU.

Run with the local QEMU-iOS executable. No Apple artifacts are required.
This is a register/property regression check, not a guest boot test.
"""
from pathlib import Path
import argparse
import json
import socket
import subprocess
import tempfile
import time


def check(qemu, epoch):
    with tempfile.TemporaryDirectory(prefix='ahv-sysic-') as tmp:
        root = Path(tmp)
        (root / 'rom').write_bytes(bytes(0x10000))
        (root / 'entry').write_bytes(bytes(4))
        (root / 'nor').write_bytes(b'\xff' * 0x100000)
        (root / 'nand').mkdir()
        machine = (f'iPod-Touch,bootrom={root}/rom,iboot={root}/entry,'
                   f'nand={root}/nand')
        if epoch is not None:
            machine += f',sysic-epoch={epoch}'
        command = [qemu, '-M', machine, '-S', '-accel', 'tcg',
                   '-display', 'none', '-serial', 'none', '-monitor', 'none',
                   '-nic', 'none', '-qmp', f'unix:{root}/qmp,server=on,wait=off',
                   '-qtest', f'unix:{root}/qtest,server=on,wait=off',
                   '-qtest-log', '/dev/null', '-drive',
                   f'if=pflash,format=raw,file={root}/nor']
        with (root / 'stderr').open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 10
                while not (root / 'qtest').exists() or not (root / 'qmp').exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError((root / 'stderr').read_text())
                    time.sleep(0.02)
                with socket.socket(socket.AF_UNIX) as monitor, socket.socket(socket.AF_UNIX) as bus:
                    monitor.settimeout(5)
                    bus.settimeout(5)
                    monitor.connect(str(root / 'qmp'))
                    bus.connect(str(root / 'qtest'))
                    with monitor.makefile('rb') as messages, bus.makefile('rb') as replies:
                        json.loads(messages.readline())
                        events = []

                        def qmp(name, **arguments):
                            monitor.sendall((json.dumps({'execute': name, 'arguments': arguments}) + '\n').encode())
                            while True:
                                result = json.loads(messages.readline())
                                if 'return' in result or 'error' in result:
                                    return result
                                events.append(result)

                        def command_bus(command):
                            bus.sendall((command + '\n').encode())
                            result = replies.readline().decode().strip()
                            if not result.startswith('OK'):
                                raise RuntimeError(result)
                            return result.split()[1:]

                        qmp('qmp_capabilities')
                        expected = (2 if epoch is None else epoch) << 24
                        observations = []
                        for phase in ('initial', 'after-write', 'after-reset'):
                            if phase == 'after-write':
                                command_bus('writel 0x39a00044 0xffffffff')
                            elif phase == 'after-reset':
                                events.clear()
                                if 'return' not in qmp('system_reset'):
                                    raise RuntimeError('Reset failed')
                                while not any(e.get('event') == 'RESET' for e in events):
                                    events.append(json.loads(messages.readline()))
                            value = int(command_bus('readl 0x39a00044')[0], 16)
                            if value != expected:
                                raise RuntimeError(f'{phase}: got {value:#x}, expected {expected:#x}')
                            observations.append({'phase': phase, 'value': value})
                        result = qmp('qom-set', path='/machine', property='sysic-epoch', value=1)
                        if 'error' not in result or 'before machine initialization' not in result['error']['desc']:
                            raise RuntimeError('Runtime epoch mutation was not rejected')
                        if qmp('query-status')['return']['running']:
                            raise RuntimeError('CPU unexpectedly ran')
                        qmp('quit')
                        process.wait(timeout=5)
                        if process.returncode:
                            raise RuntimeError(f'QEMU exited {process.returncode}')
                        return {'selection': epoch, 'reads': observations, 'cpu_executed': False}
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    qemu = str(args.qemu.resolve(strict=True))
    results = [check(qemu, epoch) for epoch in (None, 3, 0, 255)]
    for invalid in (-1, 256):
        result = subprocess.run([qemu, '-M', f'iPod-Touch,sysic-epoch={invalid}',
                                 '-S', '-display', 'none', '-monitor', 'none',
                                 '-serial', 'none'], capture_output=True, text=True, timeout=5)
        if result.returncode != 1 or "Parameter 'sysic-epoch' expects uint8_t" not in result.stderr:
            raise RuntimeError(f'Out-of-range epoch {invalid} was not rejected cleanly')
    print(json.dumps({'passed': True, 'synthetic_inputs': True, 'cases': results,
                      'rejected_epochs': [-1, 256]}, indent=2))


if __name__ == '__main__':
    main()
