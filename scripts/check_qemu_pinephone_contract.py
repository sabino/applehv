#!/usr/bin/env python3
"""Exercise the incomplete A64 UART/LED contract machine with synthetic MMIO.

This is a QTest peripheral test, not an iPhone OS or full PinePhone boot.
"""
import argparse
import json
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time


SYNTHETIC_DTS = '''/dts-v1/;
/ {
    compatible = "pine64,pinephone-1.2", "pine64,pinephone";
    #address-cells = <2>;
    #size-cells = <2>;
    chosen {};
    memory@40000000 {
        device_type = "memory";
        reg = <0 0x40000000 0 0x08000000>;
    };
};
'''


def check_phone_framebuffer(qemu, fdt, root):
    """Check the phone-sized RAM scanout separately from the legacy profile."""
    bus_path = root / 'panel-bus'
    qmp_path = root / 'panel-qmp'
    capture = root / 'panel.ppm'
    argv = [str(qemu), '-M',
            'applehv-pinephone-contract,virtualization=on,secure=off,'
            'gic-version=2,framebuffer=on,framebuffer-pinephone=on',
            '-cpu', 'cortex-a53', '-accel', 'qtest', '-smp', '1', '-m', '128M',
            '-display', 'none', '-serial', 'null', '-serial', 'null',
            '-monitor', 'none', '-nic', 'none', '-dtb', str(fdt),
            '-qtest', f'unix:{bus_path},server=on,wait=off',
            '-qtest-log', '/dev/null',
            '-qmp', f'unix:{qmp_path},server=on,wait=off']
    with (root / 'panel-stderr').open('wb') as stderr:
        process = subprocess.Popen(argv, stdout=subprocess.DEVNULL,
                                   stderr=stderr)
        try:
            deadline = time.monotonic() + 10
            while not bus_path.exists() or not qmp_path.exists():
                if process.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError((root / 'panel-stderr').read_text())
                time.sleep(.02)
            with socket.socket(socket.AF_UNIX) as bus, \
                    socket.socket(socket.AF_UNIX) as monitor:
                bus.settimeout(5)
                monitor.settimeout(5)
                bus.connect(str(bus_path))
                monitor.connect(str(qmp_path))
                with bus.makefile('rb') as replies, \
                        monitor.makefile('rb') as messages:
                    json.loads(messages.readline())

                    def qmp(name, arguments=None):
                        request = {'execute': name}
                        if arguments is not None:
                            request['arguments'] = arguments
                        monitor.sendall((json.dumps(request) + '\n').encode())
                        while True:
                            response = json.loads(messages.readline())
                            if 'error' in response:
                                raise RuntimeError(response['error'])
                            if 'return' in response:
                                return response['return']

                    qmp('qmp_capabilities')
                    if qmp('qom-get', {'path': '/machine',
                                      'property': 'framebuffer-pinephone'}) is not True:
                        raise RuntimeError('phone framebuffer profile was not selected')
                    bus.sendall(b'writel 0x47c00000 0x00ff0000\n')
                    if replies.readline().strip() != b'OK':
                        raise RuntimeError('phone scanout RAM write failed')
                    bus.sendall(b'readl 0x47c00000\n')
                    readback = replies.readline().strip().split()
                    if (len(readback) != 2 or readback[0] != b'OK' or
                            int(readback[1], 16) != 0xff0000):
                        raise RuntimeError(f'phone scanout RAM readback failed: {readback!r}')
                    qmp('screendump', {'filename': str(capture)})
                    if not capture.read_bytes().startswith(b'P6\n720 1440\n255\n'):
                        raise RuntimeError('phone scanout resolution differs')
                    qmp('quit')
            process.wait(timeout=5)
            if process.returncode:
                raise RuntimeError(f'phone framebuffer QEMU exited {process.returncode}')
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


def check(qemu):
    dtc = shutil.which('dtc')
    if not dtc:
        raise RuntimeError('dtc is required for the synthetic FDT')
    with tempfile.TemporaryDirectory(prefix='ahv-pinephone-contract-') as tmp:
        root = Path(tmp)
        (root / 'synthetic.dts').write_text(SYNTHETIC_DTS)
        card = root / 'synthetic-sd.img'
        with card.open('wb') as handle:
            handle.truncate(64 * 1024 * 1024)
        fdt = root / 'synthetic.dtb'
        subprocess.run([dtc, '-I', 'dts', '-O', 'dtb', '-o', fdt,
                        root / 'synthetic.dts'], check=True, capture_output=True)
        argv = [str(qemu), '-M', 'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'qtest', '-smp', '1', '-m', '128M',
                '-display', 'none', '-serial', 'null', '-serial', 'null',
                '-monitor', 'none', '-nic', 'none', '-dtb', str(fdt),
                '-drive', f'if=sd,format=raw,file={card}',
                '-qtest', f'unix:{root / "bus"},server=on,wait=off',
                '-qtest-log', '/dev/null',
                '-qmp', f'unix:{root / "qmp"},server=on,wait=off']
        with (root / 'stderr').open('wb') as stderr:
            process = subprocess.Popen(argv, stdout=subprocess.DEVNULL,
                                       stderr=stderr)
            try:
                deadline = time.monotonic() + 10
                while not (root / 'bus').exists() or not (root / 'qmp').exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError((root / 'stderr').read_text())
                    time.sleep(.02)
                with socket.socket(socket.AF_UNIX) as bus, socket.socket(socket.AF_UNIX) as monitor:
                    bus.settimeout(5)
                    monitor.settimeout(5)
                    bus.connect(str(root / 'bus'))
                    monitor.connect(str(root / 'qmp'))
                    with bus.makefile('rb') as replies, monitor.makefile('rb') as messages:
                        json.loads(messages.readline())

                        def qmp(name, arguments=None):
                            request = {'execute': name}
                            if arguments is not None:
                                request['arguments'] = arguments
                            monitor.sendall((json.dumps(request) + '\n').encode())
                            while True:
                                response = json.loads(messages.readline())
                                if 'error' in response:
                                    raise RuntimeError(response['error'])
                                if 'return' in response:
                                    return response['return']

                        def command(value):
                            bus.sendall((value + '\n').encode())
                            response = replies.readline().decode().strip()
                            if not response.startswith('OK'):
                                raise RuntimeError(response)
                            return response.split()[1:]

                        def read(address):
                            return int(command(f'readl {address:#x}')[0], 16)

                        def write(address, value):
                            command(f'writel {address:#x} {value:#x}')

                        qmp('qmp_capabilities')
                        def led(name):
                            return qmp('qom-get', {'path': '/machine', 'property': name})

                        cfg, data = 0x01c20874, 0x01c2087c
                        observations = []

                        def expect(phase, config, bits, blue, green):
                            actual = (read(cfg), read(data), led('blue-led'),
                                      led('green-led'))
                            expected = (config, bits, blue, green)
                            if actual != expected:
                                raise RuntimeError(f'{phase}: {actual} != {expected}')
                            observations.append({'phase': phase, 'blue': blue,
                                                 'green': green})

                        expect('reset', 0, 0, False, False)
                        write(data, 1 << 20)
                        expect('blue-data-without-output-mode', 0, 1 << 20,
                               False, False)
                        write(cfg, (1 << 8) | (1 << 16))
                        expect('blue-output', (1 << 8) | (1 << 16), 1 << 20,
                               True, False)
                        write(data, (1 << 20) | (1 << 18))
                        expect('both-outputs', (1 << 8) | (1 << 16),
                               (1 << 20) | (1 << 18), True, True)
                        write(cfg, 1 << 8)
                        expect('blue-input', 1 << 8, (1 << 20) | (1 << 18),
                               False, True)
                        bridge = 0x0b000000
                        if (read(bridge), read(bridge + 4)) != (0, 0):
                            raise RuntimeError('diagnostic input bridge reset differs')
                        qmp('qom-set', {'path': '/machine',
                                        'property': 'button-mask', 'value': 3})
                        if (read(bridge), read(bridge + 4)) != (3, 1):
                            raise RuntimeError('diagnostic input press was not visible')
                        qmp('qom-set', {'path': '/machine',
                                        'property': 'button-mask', 'value': 3})
                        if read(bridge + 4) != 1:
                            raise RuntimeError('repeated button state emitted an edge')
                        try:
                            qmp('qom-set', {'path': '/machine',
                                            'property': 'button-mask', 'value': 8})
                        except RuntimeError:
                            pass
                        else:
                            raise RuntimeError('unsupported button mask was accepted')
                        if (read(bridge), read(bridge + 4)) != (3, 1):
                            raise RuntimeError('invalid button mask changed the state')
                        qmp('qom-set', {'path': '/machine',
                                        'property': 'button-mask', 'value': 0})
                        if (read(bridge), read(bridge + 4)) != (0, 2):
                            raise RuntimeError('diagnostic input release was not visible')
                        observations.append({'phase': 'diagnostic-input-press-release'})
                        for code, bit in (('p', 1), ('h', 2)):
                            for down in (True, False):
                                qmp('input-send-event', {'events': [{
                                    'type': 'key', 'data': {
                                        'down': down,
                                        'key': {'type': 'qcode', 'data': code}
                                    }}]})
                                if read(bridge) != (bit if down else 0):
                                    raise RuntimeError(
                                        f'{code} keyboard edge did not reach bridge')
                        if read(bridge + 4) != 6:
                            raise RuntimeError('keyboard event sequence differs')
                        observations.append({'phase': 'diagnostic-input-keyboard'})
                        gic_dist, virt_dist = 0x01c81000, 0x08000000
                        gic_cpu, virt_cpu = 0x01c82000, 0x08010000
                        if read(gic_dist + 4) != read(virt_dist + 4):
                            raise RuntimeError('GIC distributor type alias differs')
                        write(gic_dist, 1)
                        if read(virt_dist) != 1:
                            raise RuntimeError('A64 distributor control did not reach GICv2')
                        write(virt_dist, 0)
                        if read(gic_dist) != 0:
                            raise RuntimeError('Virt distributor control did not reach A64 alias')
                        observations.append({'phase': 'gic-distributor-alias'})
                        write(gic_cpu + 4, 0xe0)
                        if read(gic_cpu + 4) != 0xe0 or read(virt_cpu + 4) != 0xe0:
                            raise RuntimeError('GIC CPU priority alias differs')
                        observations.append({'phase': 'gic-cpu-alias'})
                        mmc0 = 0x01c0f000
                        if read(mmc0) != 0x300 or not (read(mmc0 + 0x3c) & 0x100):
                            raise RuntimeError('A64 MMC0 reset or synthetic card-present state differs')
                        observations.append({'phase': 'mmc0-synthetic-card-present'})
                        write(mmc0 + 0x38, 0xffffffff)
                        write(mmc0 + 0x30, 1 << 2)
                        write(mmc0, 1 << 4)
                        write(mmc0 + 0x18, 1 << 31)  # CMD0, no response
                        if not (read(mmc0 + 0x38) & (1 << 2)) or read(mmc0 + 0x34) != (1 << 2):
                            raise RuntimeError('A64 MMC0 did not complete synthetic CMD0')
                        observations.append({'phase': 'mmc0-cmd0-complete'})
                        if not (read(gic_dist + 0x208) & (1 << 28)):
                            raise RuntimeError('MMC0 SPI 60 did not reach the GIC')
                        observations.append({'phase': 'mmc0-spi60-pending'})
                        write(mmc0 + 0x38, 1 << 2)
                        if read(mmc0 + 0x34) != 0:
                            raise RuntimeError('MMC0 command interrupt did not clear')
                        observations.append({'phase': 'mmc0-irq-cleared'})
                        qmp('system_reset')
                        expect('system-reset', 0, 0, False, False)
                        if (read(bridge), read(bridge + 4)) != (0, 0):
                            raise RuntimeError('diagnostic input did not reset')
                        qmp('quit')
                        process.wait(timeout=5)
                        if process.returncode:
                            raise RuntimeError(f'QEMU exited {process.returncode}')
                        rejected = subprocess.run(
                            [arg.replace('gic-version=2', 'gic-version=3')
                             for arg in argv], capture_output=True, text=True,
                            timeout=5)
                        if (rejected.returncode == 0 or
                                'requires gic-version=2' not in rejected.stderr):
                            raise RuntimeError('GICv3 override was not rejected')
                        observations.append({'phase': 'reject-gicv3'})
                        check_phone_framebuffer(qemu, fdt, root)
                        observations.append({'phase': 'phone-scanout',
                                             'base': '0x47c00000',
                                             'width': 720, 'height': 1440})
                        return {'passed': True, 'synthetic_inputs': True,
                                'cpu_executed': False,
                                'pinephone_machine_emulated': False,
                                'observations': observations}
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True)), indent=2))
