#!/usr/bin/env python3
"""Check opt-in PMU USB presence over the emulated I2C bus with no guest CPU."""
import argparse
import json
from pathlib import Path

from check_qemu_lcd import check


def cable_checks(present):
    def run(command, read, write, qmp):
        base = 0x3c900000
        state = qmp('qom-get', {'path': '/machine', 'property': 'usb-cable'})
        if state.get('return') is not present:
            raise RuntimeError(f'Wrong machine cable selection: {state}')
        otg = 0x38400000
        session_valid = 1 << 19
        expected_otg = session_valid if present else 0
        if read(otg) != expected_otg:
            raise RuntimeError('OTG B-session signal disagrees with PMU cable signal')
        write(otg, session_valid)
        if read(otg) != expected_otg:
            raise RuntimeError('Guest software changed hardware-owned B-session bit')
        # The board's existing I2C model, PMU address 0x73, and register 0x4b.
        write(base + 0x0c, 0xe6)  # 7-bit address, write direction
        write(base + 0x04, 0xf0)  # MT start
        write(base + 0x0c, 0x4b)  # MBCS1 register pointer
        write(base + 0x04, 0xd0)  # MT stop
        write(base + 0x0c, 0xe7)  # 7-bit address, read direction
        write(base + 0x04, 0xb0)  # MR start
        values = [read(base + 0x0c) for _ in range(3)]
        write(base + 0x04, 0x90)  # MR stop
        expected = [int(present), 0, 0]
        if values != expected:
            raise RuntimeError(f'MBCS1-3 {values} != {expected}')
        mutation = qmp('qom-set', {'path': '/machine', 'property': 'usb-cable',
                                   'value': not present})
        if 'error' not in mutation or 'before machine initialization' not in mutation['error']['desc']:
            raise RuntimeError(f'Runtime cable mutation was accepted: {mutation}')
        return [{'phase': 'pmu-cable-present' if present else 'pmu-cable-absent',
                 'mbcs1_3': values, 'otg_status': read(otg),
                 'runtime_change_rejected': True}]
    return run


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    qemu = args.qemu.resolve(strict=True)
    results = [check(qemu, cable_checks(False)),
               check(qemu, cable_checks(True), machine_options=',usb-cable=on')]
    print(json.dumps({'passed': all(result['passed'] for result in results),
                      'synthetic_inputs': True, 'cpu_executed': False,
                      'observations': [row for result in results
                                       for row in result['observations']]}, indent=2))
