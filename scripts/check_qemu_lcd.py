#!/usr/bin/env python3
"""Synthetic CLCD IRQ regression for the external QEMU build; executes no CPU."""
import argparse
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import time


def check(qemu, extra_checks=None, machine_options=''):
    with tempfile.TemporaryDirectory(prefix='ahv-lcd-') as temp:
        root = Path(temp)
        (root/'rom').write_bytes(bytes(65536))
        (root/'entry').write_bytes(bytes(4))
        (root/'nor').write_bytes(b'\xff' * 1048576)
        (root/'nand').mkdir()
        argv = [str(qemu), '-M', f'iPod-Touch,bootrom={root}/rom,iboot={root}/entry,nand={root}/nand{machine_options}',
                '-accel', 'qtest', '-display', 'none', '-serial', 'none', '-monitor', 'none',
                '-nic', 'none', '-qtest', f'unix:{root}/bus,server=on,wait=off',
                '-qtest-log', '/dev/null', '-qmp', f'unix:{root}/qmp,server=on,wait=off',
                '-drive', f'if=pflash,format=raw,file={root}/nor']
        with (root/'stderr').open('wb') as log:
            process = subprocess.Popen(argv, stdout=subprocess.DEVNULL, stderr=log)
            try:
                deadline = time.monotonic() + 10
                while not (root/'bus').exists() or not (root/'qmp').exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError((root/'stderr').read_text())
                    time.sleep(.02)
                with socket.socket(socket.AF_UNIX) as bus, socket.socket(socket.AF_UNIX) as monitor:
                    bus.settimeout(5); monitor.settimeout(5)
                    bus.connect(str(root/'bus')); monitor.connect(str(root/'qmp'))
                    with bus.makefile('rb') as replies, monitor.makefile('rb') as messages:
                        json.loads(messages.readline())
                        def qmp(name, arguments=None):
                            request = {'execute':name}
                            if arguments is not None:
                                request['arguments'] = arguments
                            monitor.sendall((json.dumps(request)+'\n').encode())
                            while True:
                                response = json.loads(messages.readline())
                                if 'return' in response or 'error' in response: return response
                        def command(value):
                            bus.sendall((value+'\n').encode())
                            response = replies.readline().decode().strip()
                            if not response.startswith('OK'): raise RuntimeError(response)
                            return response.split()[1:]
                        def read(address): return int(command(f'readl {address:#x}')[0], 16)
                        def write(address, value): command(f'writel {address:#x} {value:#x}')
                        observed = []
                        def expect(phase, mask, status, irq):
                            actual = [read(0x38900014), read(0x38900018), bool(read(0x38e00008) & (1 << 13))]
                            expected = [mask, status, irq]
                            if actual != expected:
                                raise RuntimeError(f'{phase}: {actual} != {expected}')
                            observed.append({'phase':phase, 'mask':actual[0], 'status':actual[1], 'irq':actual[2]})
                        qmp('qmp_capabilities')
                        expect('reset', 0, 0, False)
                        command('clock_step 100000000')
                        expect('masked-frame', 0, 1, False)
                        write(0x38900014, 1)
                        expect('unmask-pending', 1, 1, True)
                        write(0x38900018, 0)
                        expect('zero-ack-preserves', 1, 1, True)
                        write(0x38900018, 0x3f00)
                        expect('unrelated-ack-preserves', 1, 1, True)
                        write(0x38900018, 1)
                        expect('frame-ack', 1, 0, False)
                        command('clock_step 100000000')
                        expect('next-frame', 1, 1, True)
                        write(0x38900014, 0)
                        expect('mask-pending', 0, 1, False)
                        write(0x38900018, 0xff)
                        expect('clear-all-low', 0, 0, False)
                        if extra_checks:
                            observed.extend(extra_checks(command, read, write, qmp))
                        qmp('quit'); process.wait(timeout=5)
                        if process.returncode: raise RuntimeError(f'QEMU exited {process.returncode}')
                        return {'passed':True, 'synthetic_inputs':True, 'cpu_executed':False, 'observations':observed}
            finally:
                if process.poll() is None: process.kill(); process.wait()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True)), indent=2))
