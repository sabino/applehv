#!/usr/bin/env python3
"""Prepare a private N45AP/A64 mapping diagnostic, not a native board tree.

The unchanged source tree is required as input. The derived binary must remain
in ignored work/. Samsung platform nodes and drivers remain in this diagnostic.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.device_tree import (cpu_frequencies, parse_apple_tree,
                                  replace_apple_property_bytes)  # noqa: E402
from scripts.run_pinephone_a32_irq_probe import serial_valid  # noqa: E402

WORK = ROOT / 'work'
ARM_IO_PARENT_PHYS = 0x01c00000
UART0_OFFSET = 0x00028000


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def frequency_from_report(report):
    serial = report.get('serial', '')
    if not report.get('passed') or not serial_valid(serial):
        raise ValueError('A passing AArch32 QEMU counter run is required')
    lines = [line for line in serial.splitlines() if line.startswith('CNTFRQ=')]
    if len(lines) != 1:
        raise ValueError('Counter frequency is missing or ambiguous')
    frequency = int(lines[0].partition('=')[2], 16)
    if frequency <= 0 or frequency > 0xffffffff:
        raise ValueError('Counter frequency is outside a 32-bit field')
    return frequency


def prepare_tree(data, frequency):
    """Change exactly three equal-width fields in the live iPod work copy."""
    root = parse_apple_tree(data)
    if root.property('model') != b'iPod1,1\0' or not root.property(
            'compatible').startswith(b'N45AP\0'):
        raise ValueError('Expected a live N45AP Apple tree')
    if cpu_frequencies(root).get('timebase-frequency') != 6000000:
        raise ValueError('Unexpected source timebase')
    arm_io = [child for child in root.children
              if child.property('name') == b'arm-io\0']
    if len(arm_io) != 1 or arm_io[0].property('device_type') != b's5l8900x-io\0':
        raise ValueError('Unexpected source arm-io node')
    ranges = bytearray(arm_io[0].property('ranges'))
    if len(ranges) != 24 or struct.unpack_from('<I', ranges, 4)[0] != 0x38000000:
        raise ValueError('Unexpected source arm-io range')
    uart = [child for child in arm_io[0].children
            if child.property('name') == b'uart0\0']
    if len(uart) != 1 or uart[0].property('device_type') != b'uart\0':
        raise ValueError('Unexpected source uart0 node')
    reg = bytearray(uart[0].property('reg'))
    if len(reg) != 8 or struct.unpack_from('<I', reg)[0] != 0x04c00000:
        raise ValueError('Unexpected source uart0 offset')
    struct.pack_into('<I', ranges, 4, ARM_IO_PARENT_PHYS)
    struct.pack_into('<I', reg, 0, UART0_OFFSET)
    result = replace_apple_property_bytes(
        data, ('device-tree', 'cpus', 'cpu0'), 'timebase-frequency',
        struct.pack('<I', frequency))
    result = replace_apple_property_bytes(
        result, ('device-tree', 'arm-io'), 'ranges', bytes(ranges))
    result = replace_apple_property_bytes(
        result, ('device-tree', 'arm-io', 'uart0'), 'reg', bytes(reg))
    if len(result) != len(data) or cpu_frequencies(
            parse_apple_tree(result))['timebase-frequency'] != frequency:
        raise ValueError('Derived tree failed structural or clock validation')
    return result


def run(source_tree, expected_sha256, timer_report, out):
    source_tree, timer_report = source_tree.resolve(strict=True), timer_report.resolve(strict=True)
    out = out.resolve()
    if WORK.resolve() not in out.parents:
        raise ValueError('Diagnostic output must be under ignored work/')
    original = source_tree.read_bytes()
    if sha256(original) != expected_sha256:
        raise ValueError('Source tree hash differs from the selected input')
    report_input = timer_report.read_bytes()
    frequency = frequency_from_report(json.loads(report_input))
    derived = prepare_tree(original, frequency)
    differences = [index for index, (a, b) in enumerate(zip(original, derived))
                   if a != b]
    if not differences or len(differences) > 12:
        raise ValueError('Derived tree changed more bytes than three scalar fields')
    out.mkdir(parents=True, exist_ok=False)
    with (out / 'device-tree-diagnostic.bin').open('xb') as handle:
        handle.write(derived)
    result = {'schema_version': 1, 'diagnostic_only': True,
              'complete_pinephone_tree': False, 'native_xnu_port': False,
              'source_tree_sha256': sha256(original),
              'derived_tree_sha256': sha256(derived),
              'timer_report_sha256': sha256(report_input),
              'bytes': len(derived), 'changed_byte_offsets': differences,
              'counter_frequency_hz_in_qemu': frequency,
              'arm_io_parent_phys': f'{ARM_IO_PARENT_PHYS:#010x}',
              'uart0_reg_offset': f'{UART0_OFFSET:#010x}',
              'samsung_nodes_and_drivers_retained': True,
              'source_input_preserved': sha256(source_tree.read_bytes()) == sha256(original)}
    (out / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-tree', type=Path, required=True)
    parser.add_argument('--expect-sha256', required=True)
    parser.add_argument('--timer-report', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(run(args.source_tree, args.expect_sha256,
                         args.timer_report, args.out), indent=2))
