#!/usr/bin/env python3
"""Exercise S5L8900 power gate transitions with synthetic MMIO writes."""
import argparse
import json
from pathlib import Path

from check_qemu_lcd import check


def power_checks(command, read, write, qmp):
    base = 0x39a00000
    state = base + 0x14
    mirror = base + 0x08
    observations = []

    def expect(phase, expected):
        actual = (read(state), read(mirror))
        if actual != (expected, expected):
            raise RuntimeError(f'{phase}: STATE/SETSTATE {actual} != {expected:#x}')
        observations.append({'phase': phase, 'state': actual[0]})

    expect('initial', 0)
    write(base + 0x10, 0x210)
    expect('gate-two-domains', 0x210)
    write(base + 0x0c, 0x200)
    expect('ungate-one-domain', 0x10)
    write(base + 0x0c, 0x20)
    expect('unrelated-ungate-preserves', 0x10)
    write(base + 0x10, 0x10000)
    expect('outside-domain-mask-ignored', 0x10)
    write(state, 0)
    expect('status-read-only', 0x10)
    write(base + 0x0c, 0x10)
    expect('ungate-last-domain', 0)
    return observations


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    result = check(args.qemu.resolve(strict=True), power_checks)
    print(json.dumps(result, indent=2))
