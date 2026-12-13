#!/usr/bin/env python3
"""Disable only the legacy Samsung uart0 node in a pinned phone Apple tree."""

import argparse
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from applehv.device_tree import parse_apple_tree, replace_apple_property_bytes


PATH = ('device-tree', 'arm-io', 'uart0')
OLD = b'uart,s5l8900x\0'
NEW = b'uart,disabled\0'
REG = bytes.fromhex('0080020000100000')


def disable_uart0(data: bytes) -> bytes:
    root = parse_apple_tree(data)
    if root.property('name') != b'device-tree\0':
        raise ValueError('unexpected Apple device-tree root')
    node = root
    for name in PATH[1:]:
        matches = [child for child in node.children
                   if child.property('name') == name.encode() + b'\0']
        if len(matches) != 1:
            raise ValueError(f'expected one {name} node')
        node = matches[0]
    if node.property('compatible') != OLD or node.property('reg') != REG:
        raise ValueError('uart0 is not the pinned legacy A64 UART0 node')
    result = replace_apple_property_bytes(data, PATH, 'compatible', NEW)
    if len(result) != len(data):
        raise AssertionError('device-tree size changed')
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--expected-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    source = args.source.read_bytes()
    digest = hashlib.sha256(source).hexdigest()
    if digest != args.expected_sha256.lower():
        parser.error(f'source hash mismatch: {digest}')
    result = disable_uart0(source)
    with args.out.open('xb') as output:
        output.write(result)
    print(json.dumps({
        'source_sha256': digest,
        'output_sha256': hashlib.sha256(result).hexdigest(),
        'changed_byte_offsets': [i for i, (before, after) in
                                 enumerate(zip(source, result)) if before != after],
        'uart0_compatible': NEW.decode().rstrip('\0'),
        'phone_media_written': False,
    }, indent=2))


if __name__ == '__main__':
    main()
