#!/usr/bin/env python3
"""Inventory explicit phandle dependencies in a legacy Apple flat tree.

Only AAPL,phandle, interrupt-parent, and function-* have defined handling
here. Other properties remain uninterpreted. This checker never edits a tree.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
from collections import Counter
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.device_tree import (MAX_TREE_BYTES, AppleTreeNode, parse_apple_tree,
                                 serialize_apple_tree)  # noqa: E402


def _node_name(node):
    matches = [value for key, value in node.properties if key == 'name']
    if len(matches) != 1:
        return None
    value = matches[0].split(b'\0', 1)[0]
    if not value:
        return None
    try:
        return value.decode('ascii')
    except UnicodeDecodeError:
        return None


def _paths(root):
    """Return each occurrence with a path that remains unambiguous."""
    result = []

    def visit(node, path):
        result.append((node, path))
        names = [_node_name(child) for child in node.children]
        counts = Counter(names)
        for index, (child, name) in enumerate(zip(node.children, names)):
            component = quote(name, safe='-._~') if name is not None else ''
            if name is None:
                component = f'!unnamed-{index}'
            elif counts[name] > 1:
                component += f'!{index}'
            visit(child, f'{path}/{component}')

    name = _node_name(root)
    visit(root, f'/{quote(name, safe="-._~") if name is not None else "!root"}')
    return result


def inventory(root):
    """Return a JSON-safe dependency inventory and validation diagnostics.

    Legacy Apple tree scalar words use the little-endian convention already
    used by :mod:`applehv.device_tree`. Function arguments after the operation
    word are retained as opaque hex bytes.
    """
    if not isinstance(root, AppleTreeNode):
        raise TypeError('root must be an AppleTreeNode')
    serialize_apple_tree(root)  # Enforce the parser's size, count, depth and cycle bounds.
    handles = []
    references = []
    malformed = []

    for node, path in _paths(root):
        for name, value in node.properties:
            if name == 'AAPL,phandle':
                if len(value) != 4:
                    malformed.append({
                        'node': path, 'property': name, 'reason': 'expected_exactly_4_bytes',
                        'length': len(value),
                    })
                    continue
                handle = struct.unpack('<I', value)[0]
                if handle == 0:
                    malformed.append({
                        'node': path, 'property': name, 'reason': 'zero_handle',
                        'value': 0,
                    })
                    continue
                handles.append({'phandle': handle, 'node': path})
            elif name == 'interrupt-parent':
                if len(value) != 4:
                    malformed.append({
                        'node': path, 'property': name, 'reason': 'expected_exactly_4_bytes',
                        'length': len(value),
                    })
                    continue
                handle = struct.unpack('<I', value)[0]
                references.append({
                    'node': path, 'property': name, 'phandle': handle,
                    'operation': None, 'arguments_hex': '',
                })
            elif name.startswith('function-'):
                if len(value) < 8:
                    malformed.append({
                        'node': path, 'property': name, 'reason': 'function_ref_shorter_than_8_bytes',
                        'length': len(value),
                    })
                    continue
                handle, operation = struct.unpack_from('<II', value)
                references.append({
                    'node': path, 'property': name, 'phandle': handle,
                    'operation': operation, 'arguments_hex': value[8:].hex(),
                })

    handle_nodes = {}
    for entry in handles:
        handle_nodes.setdefault(entry['phandle'], []).append(entry['node'])
    duplicates = [
        {'phandle': handle, 'nodes': nodes}
        for handle, nodes in sorted(handle_nodes.items()) if len(nodes) > 1
    ]

    for reference in references:
        if reference['phandle'] == 0:
            malformed.append({
                'node': reference['node'], 'property': reference['property'],
                'reason': 'zero_reference_handle', 'value': 0,
            })

    known_handles = set(handle_nodes)
    missing = [reference.copy() for reference in references
               if reference['phandle'] != 0 and
               reference['phandle'] not in known_handles]
    return {
        'schema_version': 1,
        'byte_order': 'little',
        'path_encoding': ('slash-separated; reserved path characters are percent-encoded; '
                          'duplicate or unnamed child segments use !<index>'),
        'handles': handles,
        'references': references,
        'missing_targets': missing,
        'malformed': malformed,
        'duplicate_handles': duplicates,
        'structurally_valid': not (missing or malformed or duplicates),
        'hardware_support': 'not_assessed',
    }


def check_file(tree_path):
    """Parse a bounded tree and return its content hash and inventory."""
    path = Path(tree_path).resolve(strict=True)
    size = path.stat().st_size
    if size > MAX_TREE_BYTES:
        raise ValueError('Apple device-tree exceeds the parser size bound')
    with path.open('rb') as handle:
        data = handle.read(MAX_TREE_BYTES + 1)
    if len(data) > MAX_TREE_BYTES:
        raise ValueError('Apple device-tree exceeds the parser size bound')
    if len(data) != size:
        raise ValueError('Apple device-tree changed while being read')
    tree = parse_apple_tree(data)
    result = inventory(tree)
    result['tree_bytes'] = size
    result['tree_sha256'] = hashlib.sha256(data).hexdigest()
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', type=Path, required=True,
                        help='legacy Apple flat device-tree path')
    args = parser.parse_args(argv)
    try:
        report = check_file(args.tree)
    except (OSError, ValueError) as error:
        report = {'schema_version': 1, 'structurally_valid': False,
                  'hardware_support': 'not_assessed', 'error': str(error)}
        print(json.dumps(report, indent=2, sort_keys=True))
        return 1
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0 if report.get('structurally_valid', False) else 1


if __name__ == '__main__':
    raise SystemExit(main())
