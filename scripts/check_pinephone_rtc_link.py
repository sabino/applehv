#!/usr/bin/env python3
"""Reject an RTC shim whose linked Thumb entry misses the pinned XNU hook.

Use this after the private link and kernel patch, before QEMU or phone staging.
The ELF, raw shim, and patched kernel are private inputs; this script contains
no firmware bytes or derived binary patch.
"""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess

KERNEL_VA = 0xc0000000
RTC_LOAD_VA = 0xc0663800
GETTIME_LITERAL_VA = 0xc014b954


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def linked_symbols(nm_output):
    symbols = {}
    for line in nm_output.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1].upper() != 'U':
            symbols[parts[2]] = int(parts[0], 16)
    return symbols


def check_binding(symbols, shim, kernel, pinned_sha256):
    if sha256(kernel) != pinned_sha256.lower():
        raise ValueError('pinned kernel SHA-256 mismatch')
    if not shim or RTC_LOAD_VA - KERNEL_VA + len(shim) > len(kernel):
        raise ValueError('RTC shim is empty or outside pinned kernel')
    start = RTC_LOAD_VA - KERNEL_VA
    if kernel[start:start + len(shim)] != shim:
        raise ValueError('pinned kernel does not contain the linked RTC shim')
    calendar = symbols.get('diagnostic_calendar_entry')
    gettime = symbols.get('diagnostic_gettime_entry')
    if calendar != RTC_LOAD_VA or gettime is None or not RTC_LOAD_VA <= gettime < RTC_LOAD_VA + len(shim):
        raise ValueError('RTC entry symbols are missing or outside the linked shim')
    callsite = struct.unpack_from('<I', kernel, GETTIME_LITERAL_VA - KERNEL_VA)[0]
    if callsite != (gettime | 1):
        raise ValueError(f'gettime callsite {callsite:#x} does not match linked Thumb entry {gettime | 1:#x}')
    return {'pinned_kernel_sha256': pinned_sha256.lower(),
            'rtc_shim_sha256': sha256(shim), 'calendar_entry': hex(calendar | 1),
            'gettime_entry': hex(gettime | 1), 'gettime_callsite': hex(callsite)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--linked-elf', type=Path, required=True)
    parser.add_argument('--linked-bin', type=Path, required=True)
    parser.add_argument('--pinned-kernel', type=Path, required=True)
    parser.add_argument('--pinned-sha256', required=True)
    args = parser.parse_args()
    symbols = linked_symbols(subprocess.check_output(['llvm-nm', str(args.linked_elf)], text=True))
    result = check_binding(symbols, args.linked_bin.read_bytes(),
                           args.pinned_kernel.read_bytes(), args.pinned_sha256)
    for name, value in result.items():
        print(f'{name}={value}')


if __name__ == '__main__':
    main()
