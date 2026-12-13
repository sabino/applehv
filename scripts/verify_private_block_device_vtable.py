#!/usr/bin/env python3
"""Check an exact private Mach-O against its source-tracked storage ABI map.

This reads a user-provided kernel under ignored work/ and reports addresses,
never kernel bytes. Vtable agreement is an ABI fact, not a loadable driver.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.firmware import inspect_macho  # noqa: E402

WORK = ROOT / 'work'
SPEC = ROOT / 'specs/guest/4a102-block-device-vtable.json'
BUILD_SPECS = {'4A102': SPEC,
               '7E18': ROOT / 'specs/guest/7e18-block-device-vtable.json'}


def select_spec(binary_sha256, build=None):
    if build is not None and build not in BUILD_SPECS:
        raise ValueError('Unknown storage ABI build')
    matches = [(path, json.loads(path.read_text()))
               for key, path in BUILD_SPECS.items() if build is None or key == build]
    matches = [(path, spec) for path, spec in matches
               if spec['binary_sha256'] == binary_sha256]
    if len(matches) != 1:
        raise ValueError('Kernel hash does not match a reviewed storage ABI')
    return matches[0]


def mapped_bytes(binary, commands, address, size):
    if size <= 0 or address < 0 or address + size > 1 << 32:
        raise ValueError('Invalid virtual address span')
    segments = [command for command in commands
                if command['command'] == 1 and command['filesize'] and
                command['vmaddr'] <= address and
                address + size <= command['vmaddr'] + command['filesize']]
    if len(segments) != 1:
        raise ValueError('Virtual span must map to exactly one file-backed segment')
    segment = segments[0]
    start = segment['fileoff'] + address - segment['vmaddr']
    data = binary[start:start + size]
    if len(data) != size:
        raise ValueError('File-backed virtual span is truncated')
    return data


def validate(binary, commands, spec):
    base = int(spec['vtable_address'], 16)
    slots = spec['slots']
    offsets = [int(slot['offset'], 16) for slot in slots]
    end = int(spec.get('slot_end_exclusive', '0x3ac'), 16)
    if not 0x34c < end <= 0x400 or end % 4 or offsets != list(range(0x34c, end, 4)):
        raise ValueError('Unexpected block-device slot range')
    pure = [slot for slot in slots if slot['kind'] == 'pure_virtual']
    pure_offsets = [int(offset, 16) for offset in spec.get(
        'pure_virtual_offsets', [hex(offset) for offset in range(0x354, 0x3a0, 4)])]
    if (not pure_offsets or pure_offsets != sorted(set(pure_offsets)) or
            [int(slot['offset'], 16) for slot in pure] != pure_offsets or
            any(slot['target_thumb'] != spec['pure_virtual_handler_thumb']
                for slot in pure)):
        raise ValueError('Unexpected pure-virtual slot map')
    observed = []
    for slot, offset in zip(slots, offsets):
        target = struct.unpack('<I', mapped_bytes(binary, commands, base + offset, 4))[0]
        expected = int(slot['target_thumb'], 16)
        if target != expected or not target & 1:
            raise ValueError(f'Vtable target mismatch at {slot["offset"]}')
        observed.append({'offset': slot['offset'], 'method': slot['method'],
                         'kind': slot['kind'], 'target_thumb': f'0x{target:08x}'})
    for slot in spec.get('common_slots', []):
        if slot['table'] not in ('object', 'meta'):
            raise ValueError('Unknown common-slot table')
        address = base if slot['table'] == 'object' else int(spec['meta_table_address'], 16)
        offset = int(slot['offset'], 16)
        limit = spec['object_table_bytes'] if slot['table'] == 'object' else spec['meta_table_bytes']
        if offset < 0 or offset % 4 or offset + 4 > limit:
            raise ValueError('Common slot exceeds its table')
        target = struct.unpack('<I', mapped_bytes(binary, commands, address + offset, 4))[0]
        if target != int(slot['target_thumb'], 16) or not target & 1:
            raise ValueError(f'Common {slot["table"]} target mismatch at {slot["offset"]}')
    return observed


def run(source, expected_sha256, out, build=None):
    source = source.resolve(strict=True)
    out = out.resolve()
    if WORK.resolve() not in source.parents or WORK.resolve() not in out.parents:
        raise ValueError('Private input and evidence output must be under ignored work/')
    binary = source.read_bytes()
    digest = hashlib.sha256(binary).hexdigest()
    if digest != expected_sha256:
        raise ValueError('Kernel hash differs from the expected input')
    spec_path, spec = select_spec(digest, build)
    metadata = inspect_macho(source)
    if metadata['cpu_type'] != 12 or metadata['filetype'] != 2:
        raise ValueError('Expected the selected ARM executable Mach-O')
    slots = validate(binary, metadata['commands'], spec)
    out.mkdir(parents=True, exist_ok=False)
    result = {'schema_version': 1, 'matched': True, 'driver_built': False,
              'kernel_sha256': digest, 'build': spec['build'],
              'spec_sha256': hashlib.sha256(spec_path.read_bytes()).hexdigest(),
              'pure_virtual_slot_count': sum(s['kind'] == 'pure_virtual' for s in slots),
              'slot_count': len(slots),
              'common_slot_count': len(spec.get('common_slots', [])),
              'slots': slots, 'source_preserved': hashlib.sha256(
                  source.read_bytes()).hexdigest() == digest}
    (out / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--expect-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--build', choices=tuple(BUILD_SPECS),
                        help='require this build in addition to its exact hash')
    args = parser.parse_args()
    result = run(args.source, args.expect_sha256, args.out, args.build)
    print(json.dumps({key: value for key, value in result.items() if key != 'slots'},
                     indent=2))
