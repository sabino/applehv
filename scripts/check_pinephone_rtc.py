#!/usr/bin/env python3
"""QTest the read-only A64 RTC calendar on the partial PinePhone machine."""

import argparse
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time


RTC = 0x01F00000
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


def calendar_words(now):
    year = now.year
    if not 1970 <= year <= 2033:
        raise ValueError('A64 RTC calendar year is outside 1970..2033')
    leap = year % 4 == 0 and (year % 100 != 0 or year % 400 == 0)
    ymd = (int(leap) << 22) | ((year - 1970) << 16) | (now.month << 8) | now.day
    hms = (now.weekday() << 29) | (now.hour << 16) | (now.minute << 8) | now.second
    return ymd, hms


def run_case(qemu, fdt, root, label, start, steps, check_unsupported=False):
    bus_path = root / f'{label}-bus'
    log_path = root / f'{label}-qemu.log'
    argv = [str(qemu), '-M',
            'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
            '-cpu', 'cortex-a53', '-accel', 'qtest', '-smp', '1', '-m', '128M',
            '-display', 'none', '-serial', 'null', '-serial', 'null',
            '-monitor', 'none', '-nic', 'none', '-dtb', str(fdt),
            '-rtc', f'base={start:%Y-%m-%dT%H:%M:%S},clock=vm',
            '-d', 'unimp', '-D', str(log_path),
            '-qtest', f'unix:{bus_path},server=on,wait=off',
            '-qtest-log', '/dev/null']
    process = subprocess.Popen(argv, stdout=subprocess.DEVNULL,
                               stderr=subprocess.PIPE, text=True)
    observations = []
    try:
        deadline = time.monotonic() + 10
        while not bus_path.exists():
            if process.poll() is not None:
                raise RuntimeError(f'{label}: QEMU did not start: {process.stderr.read()}')
            if time.monotonic() > deadline:
                raise RuntimeError(f'{label}: timed out waiting for QTest socket')
            time.sleep(0.02)
        with socket.socket(socket.AF_UNIX) as bus:
            bus.settimeout(5)
            bus.connect(str(bus_path))
            with bus.makefile('rb') as replies:
                def command(value):
                    bus.sendall((value + '\n').encode())
                    response = replies.readline().decode().strip()
                    if not response.startswith('OK'):
                        raise RuntimeError(f'{label}: {value}: {response}')
                    return response.split()[1:]

                def read(offset):
                    return int(command(f'readl {RTC + offset:#x}')[0], 16)

                def expect(phase, expected):
                    actual = (read(0x10), read(0x14))
                    wanted = calendar_words(expected)
                    if actual != wanted:
                        raise RuntimeError(f'{label}/{phase}: {actual!r} != {wanted!r}')
                    observations.append({'phase': phase, 'ymd': actual[0],
                                         'hms': actual[1]})

                now = start
                expect('initial', now)
                for seconds in steps:
                    command(f'clock_step {seconds * 1000000000}')
                    now += timedelta(seconds=seconds)
                    expect(f'after-{seconds}-seconds', now)
                if check_unsupported:
                    before = (read(0x10), read(0x14))
                    if read(0x20) != 0:
                        raise RuntimeError('unsupported alarm read returned a value')
                    command(f'writel {RTC + 0x10:#x} 0x0')
                    command(f'writel {RTC + 0x20:#x} 0x1')
                    if (read(0x10), read(0x14)) != before:
                        raise RuntimeError('unsupported writes changed the calendar')
                    observations.append({'phase': 'writes-rejected'})
        process.terminate()
        process.wait(timeout=5)
        if check_unsupported:
            log = log_path.read_text()
            if ('unsupported read +0x20' not in log or
                    'unsupported write +0x10' not in log or
                    'unsupported write +0x20' not in log):
                raise RuntimeError('unsupported calendar/alarm accesses were not logged')
        return observations
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


def check(qemu):
    dtc = shutil.which('dtc')
    if not dtc:
        raise RuntimeError('dtc is required for the synthetic FDT')
    with tempfile.TemporaryDirectory(prefix='ahv-pinephone-rtc-') as tmp:
        root = Path(tmp)
        dts = root / 'synthetic.dts'
        fdt = root / 'synthetic.dtb'
        dts.write_text(SYNTHETIC_DTS)
        subprocess.run([dtc, '-I', 'dts', '-O', 'dtb', '-o', fdt, dts],
                       check=True, capture_output=True)
        cases = [
            ('leap-day', datetime(2024, 2, 28, 23, 59, 58, tzinfo=timezone.utc),
             [1, 1, 86400], True),
            ('year-rollover', datetime(2023, 12, 31, 23, 59, 59, tzinfo=timezone.utc),
             [1, 1], False),
        ]
        return {'passed': True, 'synthetic_inputs': True, 'cpu_executed': False,
                'observations': [
                    {'case': label, 'reads': run_case(qemu, fdt, root, label, start,
                                                     steps, rejected)}
                    for label, start, steps, rejected in cases]}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True)), indent=2))
