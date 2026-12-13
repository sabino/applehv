#!/usr/bin/env python3
"""Synthetic SPI idle-byte regression; no guest CPU or Apple code executes."""
import argparse
import json
from pathlib import Path

from check_qemu_lcd import check


def multitouch_checks(command, read, write, qmp):
    base = 0x3d200000
    observed = []

    def transfer(byte, expected):
        write(base + 0x34, 1)   # receive exactly one byte
        write(base + 0x10, byte)
        write(base + 0x00, 1)   # run
        status = read(base + 0x08)
        response = read(base + 0x20) & 0xff
        if response != expected or not (status & (1 << 22)):
            raise RuntimeError(f'SPI byte {byte:#x}: {response:#x}, status {status:#x}')
        write(base + 0x08, 1 << 22)
        observed.append({'tx': byte, 'rx': response})

    transfer(0x00, 0x00)
    transfer(0x18, 0x18)
    transfer(0x00, 0xe1)  # second byte of the existing two-byte response
    transfer(0x00, 0x00)  # idle again after the command completes
    return observed


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True), multitouch_checks), indent=2))
