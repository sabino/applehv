#!/usr/bin/env python3
"""Prepare an isolated Apple-tree clock correction from a measured frequency.

This changes only cpu0's timebase-frequency. It does not measure the hardware,
stage boot files, or execute the phone. Firmware-derived output stays in work/.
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

WORK = ROOT / 'work'


def correct_timebase(data, expected_hz, measured_hz):
    for frequency in (expected_hz, measured_hz):
        if not isinstance(frequency, int) or not 0 < frequency <= 0xffffffff:
            raise ValueError('Frequency must be a positive 32-bit integer')
    before = cpu_frequencies(parse_apple_tree(data))
    if before.get('timebase-frequency') != expected_hz:
        raise ValueError('Source timebase differs from the expected frequency')
    derived = replace_apple_property_bytes(
        data, ('device-tree', 'cpus', 'cpu0'), 'timebase-frequency',
        struct.pack('<I', measured_hz))
    expected = {**before, 'timebase-frequency': measured_hz}
    if cpu_frequencies(parse_apple_tree(derived)) != expected:
        raise ValueError('Clock correction changed another frequency')
    return derived


def run(source, expected_sha256, expected_hz, measured_hz, evidence, out):
    source = source.resolve(strict=True)
    evidence = evidence.resolve(strict=True)
    out = out.resolve()
    if WORK.resolve() not in out.parents:
        raise ValueError('Derived output must stay under ignored work/')
    original = source.read_bytes()
    digest = hashlib.sha256(original).hexdigest()
    if digest != expected_sha256:
        raise ValueError('Source tree hash mismatch')
    measured_evidence = evidence.read_bytes()
    if not measured_evidence:
        raise ValueError('Frequency measurement evidence is empty')
    derived = correct_timebase(original, expected_hz, measured_hz)
    out.mkdir(parents=True, exist_ok=False)
    with (out / 'device-tree.bin').open('xb') as stream:
        stream.write(derived)
    report = {
        'source_tree_sha256': digest,
        'derived_tree_sha256': hashlib.sha256(derived).hexdigest(),
        'measurement_evidence': str(evidence),
        'measurement_evidence_sha256': hashlib.sha256(measured_evidence).hexdigest(),
        'expected_frequency_hz': expected_hz,
        'measured_frequency_hz': measured_hz,
        'frequency_is_caller_supplied': True,
        'bytes': len(derived),
        'changed_byte_offsets': [i for i, (a, b) in
                                 enumerate(zip(original, derived)) if a != b],
        'physical_executed': False,
        'device_written': False,
    }
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-tree', type=Path, required=True)
    parser.add_argument('--expect-sha256', required=True)
    parser.add_argument('--expected-hz', type=int, required=True)
    parser.add_argument('--measured-hz', type=int, required=True)
    parser.add_argument('--measurement-evidence', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(run(args.source_tree, args.expect_sha256, args.expected_hz,
                         args.measured_hz, args.measurement_evidence, args.out),
                     indent=2))
