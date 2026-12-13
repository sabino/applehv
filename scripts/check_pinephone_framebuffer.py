#!/usr/bin/env python3
"""QTest fixed guest-RAM scanout on the partial PinePhone QEMU machine."""

import argparse
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time


FB_BASE = 0x57E00000
WIDTH = 320
HEIGHT = 480
PITCH = WIDTH * 4


def ppm_pixel(path, x, y):
    data = path.read_bytes()
    match = re.match(rb'P6\s+320\s+480\s+255\s', data)
    if not match:
        raise RuntimeError(f'unexpected screenshot header: {data[:80]!r}')
    image = data[match.end():]
    if len(image) != WIDTH * HEIGHT * 3:
        raise RuntimeError(f'unexpected screenshot length: {len(image)}')
    offset = (y * WIDTH + x) * 3
    return tuple(image[offset:offset + 3])


def synthetic_fdt(root, ram_mb):
    dtc = shutil.which('dtc')
    if not dtc:
        raise RuntimeError('dtc is required for the synthetic FDT')
    dts = root / f'{ram_mb}.dts'
    fdt = root / f'{ram_mb}.dtb'
    dts.write_text(f'''/dts-v1/;
/ {{
    compatible = "pine64,pinephone-1.2", "pine64,pinephone";
    #address-cells = <2>;
    #size-cells = <2>;
    chosen {{}};
    memory@40000000 {{
        device_type = "memory";
        reg = <0 0x40000000 0 0x{ram_mb * 1024 * 1024:08x}>;
    }};
}};
''')
    subprocess.run([dtc, '-I', 'dts', '-O', 'dtb', '-o', fdt, dts],
                   check=True, capture_output=True)
    return fdt


def argv(qemu, fdt, ram_mb, framebuffer):
    machine = 'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2'
    if framebuffer is not None:
        machine += f',framebuffer={"on" if framebuffer else "off"}'
    return [str(qemu), '-M', machine, '-cpu', 'cortex-a53', '-accel', 'qtest',
            '-smp', '1', '-m', f'{ram_mb}M', '-display', 'none',
            '-serial', 'null', '-serial', 'null', '-monitor', 'none', '-nic', 'none',
            '-dtb', str(fdt)]


def run_qmp_case(qemu, root, label, ram_mb, framebuffer, exercise):
    fdt = synthetic_fdt(root, ram_mb)
    bus_path = root / f'{label}-bus'
    qmp_path = root / f'{label}-qmp'
    command = argv(qemu, fdt, ram_mb, framebuffer) + [
        '-qtest', f'unix:{bus_path},server=on,wait=off', '-qtest-log', '/dev/null',
        '-qmp', f'unix:{qmp_path},server=on,wait=off']
    with (root / f'{label}.stderr').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL,
                                   stderr=stderr)
        try:
            deadline = time.monotonic() + 10
            while not bus_path.exists() or not qmp_path.exists():
                if process.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(f'{label}: QEMU failed: '
                                       f'{(root / f"{label}.stderr").read_text()}')
                time.sleep(.02)
            with socket.socket(socket.AF_UNIX) as bus, \
                    socket.socket(socket.AF_UNIX) as monitor:
                bus.settimeout(5)
                monitor.settimeout(5)
                bus.connect(str(bus_path))
                monitor.connect(str(qmp_path))
                with bus.makefile('rb') as replies, monitor.makefile('rb') as messages:
                    json.loads(messages.readline())

                    def qmp(name, arguments=None):
                        request = {'execute': name}
                        if arguments is not None:
                            request['arguments'] = arguments
                        monitor.sendall((json.dumps(request) + '\n').encode())
                        while True:
                            result = json.loads(messages.readline())
                            if 'return' in result or 'error' in result:
                                return result

                    def qtest(line):
                        bus.sendall((line + '\n').encode())
                        response = replies.readline().decode().strip()
                        if not response.startswith('OK'):
                            raise RuntimeError(f'{label}: {line}: {response}')

                    if 'error' in qmp('qmp_capabilities'):
                        raise RuntimeError(f'{label}: QMP negotiation failed')
                    observation = exercise(root, qmp, qtest)
                    if 'error' in qmp('quit'):
                        raise RuntimeError(f'{label}: QMP quit failed')
                    process.wait(timeout=5)
                    if process.returncode:
                        raise RuntimeError(f'{label}: QEMU exited {process.returncode}')
                    return observation
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


def enabled_case(root, qmp, qtest):
    def require_return(result, label):
        if 'error' in result:
            raise RuntimeError(f'{label}: {result["error"]}')
        return result['return']

    enabled = require_return(qmp('qom-get', {'path': '/machine',
                                            'property': 'framebuffer'}), 'property')
    if enabled is not True:
        raise RuntimeError('enabled framebuffer property is false')
    rejected = qmp('qom-set', {'path': '/machine', 'property': 'framebuffer',
                               'value': False})
    if 'error' not in rejected or 'machine creation' not in str(rejected['error']):
        raise RuntimeError(f'late framebuffer change was accepted: {rejected}')
    if require_return(qmp('qom-get', {'path': '/machine',
                                     'property': 'framebuffer'}), 'property') is not True:
        raise RuntimeError('late property rejection changed framebuffer state')

    def screenshot(name):
        path = root / name
        require_return(qmp('screendump', {'filename': str(path)}), 'screendump')
        return path

    initial = screenshot('initial.ppm')
    if ppm_pixel(initial, 0, 0) != (0, 0, 0):
        raise RuntimeError('initial guest RAM pixel is not black')
    samples = {
        (0, 0): (0x00ff0000, (255, 0, 0)),
        (WIDTH - 1, 0): (0x0000ff00, (0, 255, 0)),
        (0, HEIGHT - 1): (0x000000ff, (0, 0, 255)),
        (WIDTH - 1, HEIGHT - 1): (0x00ffffff, (255, 255, 255)),
    }
    for (x, y), (word, _) in samples.items():
        qtest(f'writel {FB_BASE + y * PITCH + x * 4:#x} {word:#x}')
    colored = screenshot('colored.ppm')
    for (x, y), (_, expected) in samples.items():
        actual = ppm_pixel(colored, x, y)
        if actual != expected:
            raise RuntimeError(f'pixel {(x, y)}: {actual} != {expected}')
    if ppm_pixel(colored, WIDTH // 2, HEIGHT // 2) != (0, 0, 0):
        raise RuntimeError('unwritten guest RAM pixel is not black')
    qtest(f'writel {FB_BASE:#x} 0x000000ff')
    dirty = screenshot('dirty.ppm')
    if (ppm_pixel(dirty, 0, 0) != (0, 0, 255) or
            ppm_pixel(dirty, WIDTH - 1, 0) != (0, 255, 0)):
        raise RuntimeError('dirty refresh lost changed or unchanged pixel')
    return {'phase': 'guest-ram-pixels', 'resolution': [WIDTH, HEIGHT],
            'colors': ['red', 'green', 'blue', 'white', 'black'],
            'dirty_refresh': True, 'late_property_change_rejected': True}


def default_case(root, qmp, qtest):
    result = qmp('qom-get', {'path': '/machine', 'property': 'framebuffer'})
    if result.get('return') is not False:
        raise RuntimeError(f'default framebuffer property: {result}')
    return {'phase': 'default-off', 'ram_mb': 128}


def check(qemu):
    with tempfile.TemporaryDirectory(prefix='ahv-pinephone-framebuffer-') as temp:
        root = Path(temp)
        observations = [
            run_qmp_case(qemu, root, 'enabled', 512, True, enabled_case),
            run_qmp_case(qemu, root, 'default', 128, None, default_case),
        ]
        rejected = subprocess.run(argv(qemu, synthetic_fdt(root, 128), 128, True),
                                  capture_output=True, text=True, timeout=10)
        if rejected.returncode == 0 or 'framebuffer requires RAM through 0x57e96000' not in rejected.stderr:
            raise RuntimeError(f'insufficient-RAM machine was accepted: {rejected}')
        observations.append({'phase': 'insufficient-ram-rejected', 'ram_mb': 128})
        return {'passed': True, 'synthetic_inputs': True, 'cpu_executed': False,
                'observations': observations}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True)), indent=2))
